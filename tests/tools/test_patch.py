import hashlib
import json
import socket
import threading
import zipfile
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path

import pytest

from fabstyle_tools import build, patch

REPO = Path(__file__).resolve().parents[2]


def make_release_zip(path: Path, ips: bytes, extra: dict[str, bytes] | None = None) -> Path:
    with zipfile.ZipFile(path, "w", compression=zipfile.ZIP_DEFLATED) as zf:
        zf.writestr(
            "FabStyle-English-v0.9.5-beta/Citra/0004000000071D00/exefs/code.ips",
            ips,
        )
        zf.writestr(
            "FabStyle-English-v0.9.5-beta/Citra/0004000000071D00/romfs/Title/dummy.bin",
            b"romfs",
        )
        if extra:
            for name, data in extra.items():
                zf.writestr(name, data)
    return path


@pytest.fixture
def release_server():
    state = {"body": b"", "mode": "ok"}

    class Handler(BaseHTTPRequestHandler):
        def log_message(self, *args, **kwargs):
            pass

        def do_GET(self):
            body = state["body"]
            self.send_response(200)
            self.send_header("Content-Length", str(len(body)))
            self.end_headers()
            if state["mode"] == "truncate":
                half = len(body) // 2
                try:
                    self.wfile.write(body[:half])
                    self.wfile.flush()
                except OSError:
                    pass
                self.close_connection = True
                return
            self.wfile.write(body)

    srv = ThreadingHTTPServer(("127.0.0.1", 0), Handler)
    port = srv.server_address[1]
    thread = threading.Thread(target=srv.serve_forever, daemon=True)
    thread.start()

    url = f"http://127.0.0.1:{port}/release.zip"
    try:
        yield state, url
    finally:
        srv.shutdown()
        srv.server_close()


def test_download_ok_installs_and_verifies(tmp_path, monkeypatch, release_server):
    state, url = release_server
    ips = b"FAKE-IPS"
    zip_path = make_release_zip(tmp_path / "release.zip", ips)
    state["body"] = zip_path.read_bytes()

    monkeypatch.setattr(patch, "RELEASE_URL", url)
    monkeypatch.setattr(patch, "EXPECTED_ZIP_SIZE", len(state["body"]))
    monkeypatch.setattr(patch, "IPS_SHA256", hashlib.sha256(ips).hexdigest())

    data = tmp_path / "data"
    patch.run_patch(data, download=True)

    mods = data / "mods"
    assert (mods / patch.TITLE_ID / "exefs" / "code.ips").read_bytes() == ips
    assert (mods / patch.TITLE_ID / "romfs" / "Title" / "dummy.bin").read_bytes() == b"romfs"
    assert not (mods / ".download.part").exists()
    assert not (mods / ".staging").exists()


def test_download_interrupted_cleans_up(tmp_path, monkeypatch, release_server):
    state, url = release_server
    ips = b"FAKE-IPS"
    zip_path = make_release_zip(tmp_path / "release.zip", ips)
    state["body"] = zip_path.read_bytes()
    state["mode"] = "truncate"

    monkeypatch.setattr(patch, "RELEASE_URL", url)
    monkeypatch.setattr(patch, "EXPECTED_ZIP_SIZE", len(state["body"]))
    monkeypatch.setattr(patch, "IPS_SHA256", hashlib.sha256(ips).hexdigest())

    data = tmp_path / "data"
    with pytest.raises(patch.PatchError):
        patch.run_patch(data, download=True)

    mods = data / "mods"
    assert not (mods / ".download.part").exists()
    assert not (mods / ".staging").exists()
    assert not (mods / patch.TITLE_ID).exists()


def test_download_wrong_size_rejected(tmp_path, monkeypatch, release_server):
    state, url = release_server
    ips = b"FAKE-IPS"
    zip_path = make_release_zip(tmp_path / "release.zip", ips)
    state["body"] = zip_path.read_bytes()

    monkeypatch.setattr(patch, "RELEASE_URL", url)
    monkeypatch.setattr(patch, "EXPECTED_ZIP_SIZE", len(state["body"]) + 1)
    monkeypatch.setattr(patch, "IPS_SHA256", hashlib.sha256(ips).hexdigest())

    data = tmp_path / "data"
    with pytest.raises(patch.PatchError):
        patch.run_patch(data, download=True)

    assert not (data / "mods" / ".download.part").exists()
    assert not (data / "mods" / patch.TITLE_ID).exists()


def test_download_unreachable_reports_error(tmp_path, monkeypatch):
    s = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    s.bind(("127.0.0.1", 0))
    port = s.getsockname()[1]
    s.close()

    monkeypatch.setattr(patch, "RELEASE_URL", f"http://127.0.0.1:{port}/release.zip")
    monkeypatch.setattr(patch, "EXPECTED_ZIP_SIZE", 10)
    monkeypatch.setattr(patch, "IPS_SHA256", hashlib.sha256(b"x").hexdigest())

    data = tmp_path / "data"
    with pytest.raises(patch.PatchError) as exc:
        patch.run_patch(data, download=True)

    assert "unreachable" in str(exc.value).lower()
    assert not (data / "mods" / ".download.part").exists()


@pytest.mark.parametrize("kind", ["zip", "release_folder", "title_folder"])
def test_from_zip_folder_and_titleid_folder(tmp_path, monkeypatch, kind):
    ips = b"FAKE-IPS"
    monkeypatch.setattr(patch, "IPS_SHA256", hashlib.sha256(ips).hexdigest())

    if kind == "zip":
        src = make_release_zip(tmp_path / "release.zip", ips)
    elif kind == "release_folder":
        zip_path = make_release_zip(tmp_path / "src.zip", ips)
        with zipfile.ZipFile(zip_path) as zf:
            zf.extractall(tmp_path / "src")
        src = tmp_path / "src" / "FabStyle-English-v0.9.5-beta"
    else:
        src = tmp_path / "src" / patch.TITLE_ID
        (src / "exefs").mkdir(parents=True)
        (src / "romfs" / "Title").mkdir(parents=True)
        (src / "exefs" / "code.ips").write_bytes(ips)
        (src / "romfs" / "Title" / "dummy.bin").write_bytes(b"romfs")

    data = tmp_path / "data"
    patch.run_patch(data, download=False, src=src)

    assert (data / "mods" / patch.TITLE_ID / "exefs" / "code.ips").read_bytes() == ips


def test_rejects_wrong_ips_hash(tmp_path, monkeypatch):
    monkeypatch.setattr(patch, "IPS_SHA256", hashlib.sha256(b"expected").hexdigest())
    src = make_release_zip(tmp_path / "release.zip", b"tampered")
    data = tmp_path / "data"

    with pytest.raises(patch.PatchError):
        patch.run_patch(data, download=False, src=src)

    assert not (data / "mods" / patch.TITLE_ID).exists()
    assert not (data / "mods" / ".staging").exists()


def test_rejects_zip_slip(tmp_path, monkeypatch):
    ips = b"FAKE-IPS"
    monkeypatch.setattr(patch, "IPS_SHA256", hashlib.sha256(ips).hexdigest())

    evil_names = [
        "FabStyle-English-v0.9.5-beta/Citra/0004000000071D00/../../../escape.txt",
        "FabStyle-English-v0.9.5-beta/Citra/0004000000071D00/../../escape.txt",
        "/abs/escape.txt",
    ]

    for i, name in enumerate(evil_names):
        src = make_release_zip(tmp_path / f"evil{i}.zip", ips, extra={name: b"x"})
        data = tmp_path / f"data{i}"
        with pytest.raises(patch.PatchError):
            patch.run_patch(data, download=False, src=src)

    assert not (tmp_path / "escape.txt").exists()
    for i in range(len(evil_names)):
        data = tmp_path / f"data{i}"
        assert not (data / "mods" / patch.TITLE_ID).exists()


def test_existing_install_kept_on_failure(tmp_path, monkeypatch):
    good = b"GOOD-IPS"
    monkeypatch.setattr(patch, "IPS_SHA256", hashlib.sha256(good).hexdigest())

    data = tmp_path / "data"
    install_dir = data / "mods" / patch.TITLE_ID / "exefs"
    install_dir.mkdir(parents=True)
    installed = install_dir / "code.ips"
    installed.write_bytes(good)

    src = make_release_zip(tmp_path / "bad.zip", b"tampered-IPS")

    with pytest.raises(patch.PatchError):
        patch.run_patch(data, download=False, src=src)

    assert installed.read_bytes() == good
    assert not (data / "mods" / ".staging").exists()


def test_from_local_release_folder_real(tmp_path):
    src = REPO / "patch" / "FabStyle-English-v0.9.5-beta"
    if not src.exists():
        pytest.skip(f"no local release folder at {src}")

    data = tmp_path / "data"
    patch.run_patch(data, download=False, src=src)

    installed = data / "mods" / patch.TITLE_ID / "exefs" / "code.ips"
    assert installed.exists()
    assert hashlib.sha256(installed.read_bytes()).hexdigest() == patch.IPS_SHA256
    assert not (data / "mods" / ".staging").exists()


def _run(capsys, *args):
    rc = build.main(list(args))
    lines = [json.loads(l) for l in capsys.readouterr().out.splitlines() if l.strip()]
    return rc, lines


def test_patch_cli_from_folder_emits_done(tmp_path, monkeypatch, capsys):
    ips = b"FAKE-IPS"
    monkeypatch.setattr(patch, "IPS_SHA256", hashlib.sha256(ips).hexdigest())

    src = tmp_path / "src" / patch.TITLE_ID
    (src / "exefs").mkdir(parents=True)
    (src / "exefs" / "code.ips").write_bytes(ips)

    data = tmp_path / "data"

    rc, lines = _run(capsys, "patch", "--data", str(data), "--from", str(src))

    assert rc == 0
    assert lines[-1]["phase"] == "done"
    assert (data / "mods" / patch.TITLE_ID / "exefs" / "code.ips").read_bytes() == ips


def test_patch_cli_missing_source_error_line(tmp_path, capsys):
    data = tmp_path / "data"
    missing = tmp_path / "does-not-exist"

    rc, lines = _run(capsys, "patch", "--data", str(data), "--from", str(missing))

    assert rc == 1
    last = lines[-1]
    assert last["phase"] == "error"
    assert last["failed_phase"] == "patch"
    assert "message" in last
    assert not (data / "mods" / patch.TITLE_ID).exists()


def test_patch_cli_download_progress_in_bytes(tmp_path, monkeypatch, capsys, release_server):
    state, url = release_server
    ips = b"FAKE-IPS"
    zip_path = make_release_zip(tmp_path / "release.zip", ips)
    state["body"] = zip_path.read_bytes()

    monkeypatch.setattr(patch, "RELEASE_URL", url)
    monkeypatch.setattr(patch, "EXPECTED_ZIP_SIZE", len(state["body"]))
    monkeypatch.setattr(patch, "IPS_SHA256", hashlib.sha256(ips).hexdigest())

    data = tmp_path / "data"
    rc, lines = _run(capsys, "patch", "--data", str(data), "--download")

    assert rc == 0

    progress = [l for l in lines if l["phase"] == "patch" and "bytes" in l]
    assert progress, f"no byte-level patch progress lines in {lines}"
    assert progress[-1]["bytes"] == len(state["body"])
    assert progress[-1]["total"] == len(state["body"])
    assert all(0.0 <= l["progress"] <= 1.0 for l in progress)

    assert lines[-1]["phase"] == "done"
