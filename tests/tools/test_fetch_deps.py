"""Tests for scripts/fetch_deps.py and deps/versions.json (pinned third-party artifacts)."""
import functools
import hashlib
import importlib.util
import json
import re
import threading
import zipfile
from http.server import SimpleHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path

import pytest

REPO = Path(__file__).resolve().parents[2]
ALLOWED = {"MIT", "BSD-2-Clause", "BSD-3-Clause", "Zlib", "BSL-1.0", "Apache-2.0",
           "Apache-2.0 WITH LLVM-exception", "PSF-2.0", "ZPL-2.1", "OFL-1.1", "LicenseRef-public-domain"}
REQUIRED = {"name", "version", "url", "sha256", "license", "license_file"}


def load_fetch_module():
    spec = importlib.util.spec_from_file_location("fetch_deps", REPO / "scripts" / "fetch_deps.py")
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


@pytest.fixture
def served(tmp_path):
    """Serve tmp_path/www on 127.0.0.1 and yield (base_url, www_dir)."""
    www = tmp_path / "www"
    www.mkdir()

    class Quiet(SimpleHTTPRequestHandler):
        def log_message(self, *args):
            pass

    handler = functools.partial(Quiet, directory=str(www))
    server = ThreadingHTTPServer(("127.0.0.1", 0), handler)
    thread = threading.Thread(target=server.serve_forever, daemon=True)
    thread.start()
    try:
        yield f"http://127.0.0.1:{server.server_address[1]}", www
    finally:
        server.shutdown()
        server.server_close()


def make_zip(path: Path) -> str:
    with zipfile.ZipFile(path, "w") as z:
        z.writestr("pkg-1.0/hello.txt", "hi\n")
        z.writestr("pkg-1.0/LICENSE.txt", "MIT\n")
    return hashlib.sha256(path.read_bytes()).hexdigest()


def entry_for(base, name, sha, fname):
    return {"name": name, "version": "1.0", "url": f"{base}/{fname}", "sha256": sha,
            "license": "MIT", "license_file": "LICENSE.txt"}


def test_fetch_rejects_hash_mismatch(served, tmp_path):
    base, www = served
    make_zip(www / "pkg.zip")
    fd = load_fetch_module()
    dest = tmp_path / "third_party" / "pkg"
    entry = entry_for(base, "pkg", "0" * 64, "pkg.zip")
    with pytest.raises(fd.FetchError):
        fd.fetch(entry, dest)
    assert not dest.exists()
    assert not list(dest.parent.glob("*.part"))


def test_fetch_extracts_zip_atomically(served, tmp_path):
    base, www = served
    sha = make_zip(www / "pkg.zip")
    fd = load_fetch_module()
    parent = tmp_path / "third_party"
    dest = parent / "pkg"
    result = fd.fetch(entry_for(base, "pkg", sha, "pkg.zip"), dest)
    assert Path(result) == dest
    assert (dest / "hello.txt").read_text() == "hi\n"  # single common root stripped
    assert (dest / "LICENSE.txt").exists()
    assert not list(parent.glob("*.part"))


def test_versions_json_complete():
    data = json.loads((REPO / "deps" / "versions.json").read_text(encoding="utf-8"))
    entries = data["artifacts"] if isinstance(data, dict) else data
    names = {e["name"] for e in entries}
    assert {"llvm-mingw", "sdl3", "imgui", "cpython-embed", "capstone", "mplus-rounded", "3dsrecomp"} <= names
    for e in entries:
        if e.get("kind") == "cargo":  # built from a pinned git commit, not downloaded
            assert REQUIRED - {"sha256"} | {"rev", "crate"} <= set(e), e["name"]
            assert re.fullmatch(r"[0-9a-f]{40}", e["rev"]), e["name"]
        else:
            assert REQUIRED <= set(e), e["name"]
            assert re.fullmatch(r"[0-9a-f]{64}", e["sha256"]), e["name"]
        assert e["license"] in ALLOWED, e["name"]
        assert e["url"].startswith("https://"), e["name"]


def test_fetch_plain_file_with_repo_license(served, tmp_path, monkeypatch):
    base_url, www_dir = served
    fd = load_fetch_module()

    (www_dir / "font.ttf").write_bytes(b"TTF")
    sha = hashlib.sha256(b"TTF").hexdigest()

    repo = tmp_path / "repo"
    (repo / "lic").mkdir(parents=True)
    (repo / "lic" / "OFL.txt").write_text("OFL\n")
    monkeypatch.setattr(fd, "REPO", repo)

    entry = entry_for(base_url, "font", sha, "font.ttf")
    entry["kind"] = "file"
    entry["license_file"] = "OFL.txt"
    entry["license_src"] = "lic/OFL.txt"

    dest = tmp_path / "tp" / "font"
    fd.fetch(entry, dest)

    assert (dest / "font.ttf").read_bytes() == b"TTF"
    assert (dest / "OFL.txt").read_text() == "OFL\n"


def test_for_platform_picks_own_and_any():
    fd = load_fetch_module()
    es = [{"name": "w"}, {"name": "m", "platform": "macos-arm64"}, {"name": "a", "platform": "any"}]
    assert [e["name"] for e in fd.for_platform(es, "windows")] == ["w", "a"]
    assert [e["name"] for e in fd.for_platform(es, "macos-arm64")] == ["m", "a"]


def test_fetch_extracts_tar_gz_strips_root(served, tmp_path):
    import io
    import tarfile
    fd = load_fetch_module()
    base, www = served
    with tarfile.open(www / "py.tar.gz", "w:gz") as tf:
        for name, data in (("python/bin/python3.13", b"exe"), ("python/LICENSE.txt", b"PSF")):
            info = tarfile.TarInfo(name)
            info.size, info.mode = len(data), 0o755
            tf.addfile(info, io.BytesIO(data))
    sha = hashlib.sha256((www / "py.tar.gz").read_bytes()).hexdigest()
    dest = fd.fetch(entry_for(base, "py", sha, "py.tar.gz"), tmp_path / "tp" / "py")
    assert (dest / "bin" / "python3.13").read_bytes() == b"exe"
    assert (dest / "LICENSE.txt").exists()


def test_download_tries_again_when_busy(tmp_path, monkeypatch):
    import urllib.error
    fd = load_fetch_module()
    codes, waits = [429, 503], []

    def once(url, part):
        if codes:
            raise urllib.error.HTTPError(url, codes.pop(0), "busy", None, None)
        part.write_bytes(b"ok")

    monkeypatch.setattr(fd, "download_once", once)
    monkeypatch.setattr(fd.time, "sleep", waits.append)
    fd.download("https://example.invalid/x", tmp_path / "x")
    assert (tmp_path / "x").read_bytes() == b"ok" and waits == [10, 30]

    codes[:] = [404]
    with pytest.raises(urllib.error.HTTPError):
        fd.download("https://example.invalid/x", tmp_path / "y")
    assert waits == [10, 30]


def test_mac_artifacts_are_pinned():
    data = json.loads((REPO / "deps" / "versions.json").read_text(encoding="utf-8"))
    mac = {e["name"] for e in data["artifacts"] if e.get("platform") == "macos-arm64"}
    assert mac == {"moltenvk", "cpython-macos", "capstone-macos"}
    linux = {e["name"] for e in data["artifacts"] if e.get("platform") == "linux-x64"}
    assert linux == {"zig-linux", "cpython-linux", "capstone-linux", "appimagetool", "appimage-runtime"}
