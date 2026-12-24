"""Fetch the pinned third-party artifacts listed in deps/versions.json into third_party/<name>/.

Usage: .venv/Scripts/python -I scripts/fetch_deps.py [--only name,...] [--platform P] [--dest DIR]

An artifact's "platform" is "windows" (the default), "macos-arm64", "linux-x64" or "any"; --platform (default:
this machine) fetches that platform's artifacts plus the "any" ones.

Each artifact is downloaded to a .part file, verified against its pinned SHA-256, extracted
into a staging directory (single common archive root stripped) and renamed into place, so a
failed fetch never leaves a partial target behind.
"""
import argparse
import hashlib
import json
import os
import shutil
import stat
import subprocess
import sys
import tarfile
import time
import urllib.error
import urllib.request
import zipfile
from pathlib import Path

REPO = Path(__file__).resolve().parents[1]
VERSIONS = REPO / "deps" / "versions.json"
MARKER = ".sha256"


class FetchError(RuntimeError):
    pass


def sha256_file(path: Path) -> str:
    digest = hashlib.sha256()
    with open(path, "rb") as handle:
        while chunk := handle.read(1024 * 1024):
            digest.update(chunk)
    return digest.hexdigest()


def extract_zip(archive: Path, dest: Path) -> None:
    with zipfile.ZipFile(archive) as zf:
        names = [n for n in zf.namelist() if n]

        root = None
        if names and all("/" in n for n in names):
            firsts = {n.split("/", 1)[0] + "/" for n in names}
            if len(firsts) == 1:
                root = next(iter(firsts))

        dest.mkdir(parents=True, exist_ok=True)
        dest_resolved = Path(os.path.realpath(dest))

        for info in zf.infolist():
            name = info.filename
            if not name or info.is_dir() or name.endswith("/"):
                continue

            stripped = name[len(root):] if root is not None else name
            if not stripped:
                continue

            target = Path(os.path.realpath(dest / stripped))
            if target != dest_resolved and dest_resolved not in target.parents:
                raise ValueError(f"Zip slip detected: {name!r}")

            target.parent.mkdir(parents=True, exist_ok=True)
            mode = info.external_attr >> 16
            if stat.S_ISLNK(mode):  # unix symlink: the member's data is the link text
                link = zf.read(info).decode("utf-8")
                if os.path.isabs(link) or ".." in Path(link).parts:
                    raise ValueError(f"Unsafe symlink: {name!r} -> {link!r}")
                os.symlink(link, dest / stripped)
                continue
            with zf.open(info) as src, open(target, "wb") as out:
                while True:
                    chunk = src.read(65536)
                    if not chunk:
                        break
                    out.write(chunk)
            if mode & 0o111:
                os.chmod(target, os.stat(target).st_mode | 0o755)


def extract_tar(archive: Path, dest: Path) -> None:
    """Extract a .tar.gz, keeping symlinks and modes, with a single common root stripped."""
    tmp = dest.parent / (dest.name + ".tar-tmp")
    shutil.rmtree(tmp, ignore_errors=True)
    try:
        with tarfile.open(archive, "r:*") as tf:
            if hasattr(tarfile, "data_filter"):  # Python 3.12+ and security backports
                tf.extractall(tmp, filter="data")
            else:  # older Python: the archive's hash is already pinned; still refuse escapes
                for m in tf.getmembers():
                    if m.name.startswith("/") or ".." in Path(m.name).parts or (
                            m.issym() and (m.linkname.startswith("/") or ".." in Path(m.linkname).parts)):
                        raise ValueError(f"Unsafe tar member: {m.name!r}")
                tf.extractall(tmp)
        roots = list(tmp.iterdir())
        src = roots[0] if len(roots) == 1 and roots[0].is_dir() else tmp
        src.rename(dest)
    finally:
        shutil.rmtree(tmp, ignore_errors=True)


RETRY_WAITS = (10, 30, 60)  # seconds; CI runners share addresses and get 429 now and then


def download(url: str, part: Path) -> None:
    """download_once, tried again when the server is busy (429 or 5xx) or the connection drops."""
    for wait in (*RETRY_WAITS, None):
        try:
            return download_once(url, part)
        except OSError as exc:
            busy = not isinstance(exc, urllib.error.HTTPError) or exc.code == 429 or exc.code >= 500
            if wait is None or not busy:
                raise
            print(f"{url}: {exc}; trying again in {wait} s", file=sys.stderr, flush=True)
            time.sleep(wait)


def download_once(url: str, part: Path) -> None:
    req = urllib.request.Request(url, headers={"User-Agent": "fabstyle-fetch-deps/1"})
    try:
        with urllib.request.urlopen(req, timeout=120) as resp, open(part, "wb") as fh:
            while True:
                chunk = resp.read(1024 * 1024)
                if not chunk:
                    break
                fh.write(chunk)
    except BaseException:
        try:
            part.unlink()
        except FileNotFoundError:
            pass
        raise


def fetch_cargo(entry: dict, dest: Path) -> Path:
    """Build a Rust tool with cargo install from a pinned git revision into dest/bin.

    Needs cargo (rustup) on PATH or in %USERPROFILE%\\.cargo\\bin. The marker holds the revision.
    """
    want = entry["rev"]
    marker = dest / MARKER
    if marker.exists() and marker.read_text(encoding="ascii").strip() == want:
        return dest
    cargo = shutil.which("cargo") or str(Path.home() / ".cargo" / "bin" /
                                         ("cargo.exe" if os.name == "nt" else "cargo"))
    staging = dest.parent / (dest.name + ".staging")
    shutil.rmtree(staging, ignore_errors=True)
    try:
        cmd = [cargo, "install", "--git", entry["url"], "--rev", want, "--locked",
               entry["crate"], "--root", str(staging)]
        if subprocess.run(cmd).returncode != 0:
            raise FetchError(f"{entry['name']}: cargo install failed")
        for extra in (".crates.toml", ".crates2.json"):
            (staging / extra).unlink(missing_ok=True)
        if "license_src" in entry:
            shutil.copy2(REPO / entry["license_src"], staging / entry["license_file"])
        (staging / MARKER).write_text(want + "\n", encoding="ascii")
        if dest.exists():
            shutil.rmtree(dest)
        staging.rename(dest)
    except BaseException:
        shutil.rmtree(staging, ignore_errors=True)
        raise
    return dest


def fetch(entry: dict, dest: Path) -> Path:
    """Download, verify and extract one artifact into dest; returns dest."""
    dest = Path(dest)
    if entry.get("kind") == "cargo":
        return fetch_cargo(entry, dest)
    parent = dest.parent
    parent.mkdir(parents=True, exist_ok=True)
    want = entry["sha256"].lower()

    marker = dest / MARKER
    if marker.exists() and marker.read_text(encoding="ascii").strip() == want:
        return dest

    url = entry["url"]
    kind = entry.get("kind", "archive")
    if kind != "file" and not url.endswith((".zip", ".whl", ".tar.gz", ".tar.xz", ".tar")):
        raise FetchError(f"{entry['name']}: unsupported archive type: {url}")

    part = parent / (dest.name + ".download.part")
    staging = parent / (dest.name + ".staging")
    try:
        download(url, part)
    except Exception as exc:
        raise FetchError(f"{entry['name']}: download failed: {exc}") from exc

    try:
        got = sha256_file(part)
        if got != want:
            raise FetchError(f"{entry['name']}: sha256 mismatch: got {got}, pinned {want}")
        if staging.exists():
            shutil.rmtree(staging)
        if kind == "file":
            staging.mkdir(parents=True)
            shutil.copy2(part, staging / url.rsplit("/", 1)[-1])
        elif url.endswith((".tar.gz", ".tar.xz", ".tar")):
            extract_tar(part, staging)
        else:
            extract_zip(part, staging)
        if "license_src" in entry:
            shutil.copy2(REPO / entry["license_src"], staging / entry["license_file"])
        (staging / MARKER).write_text(want + "\n", encoding="ascii")
        if dest.exists():
            shutil.rmtree(dest)
        staging.rename(dest)
    except BaseException:
        shutil.rmtree(staging, ignore_errors=True)
        raise
    finally:
        part.unlink(missing_ok=True)
    return dest


def load_entries() -> list:
    data = json.loads(VERSIONS.read_text(encoding="utf-8"))
    return data["artifacts"] if isinstance(data, dict) else data


def host_platform() -> str:
    return {"darwin": "macos-arm64", "linux": "linux-x64"}.get(sys.platform, "windows")


def for_platform(entries: list, platform: str) -> list:
    return [e for e in entries if e.get("platform", "windows") in (platform, "any")]


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--only", default="", help="comma-separated artifact names")
    ap.add_argument("--platform", default=host_platform(), choices=["windows", "macos-arm64", "linux-x64"])
    ap.add_argument("--dest", default=str(REPO / "third_party"))
    args = ap.parse_args(argv)

    entries = load_entries()
    wanted = {n for n in args.only.split(",") if n}
    known = {e["name"] for e in entries}
    if wanted - known:
        print(f"unknown artifact(s): {sorted(wanted - known)}", file=sys.stderr)
        return 2
    dest_root = Path(args.dest)
    for entry in for_platform(entries, args.platform):
        if wanted and entry["name"] not in wanted:
            continue
        try:
            target = fetch(entry, dest_root / entry["name"])
        except FetchError as exc:
            print(f"error: {exc}", file=sys.stderr)
            return 1
        print(f"{entry['name']} {entry['version']} -> {target}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
