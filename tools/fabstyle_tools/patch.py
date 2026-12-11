"""English patch acquisition: the No-Check9467 FabStyle-English v0.9.5-beta release.

The patch is user-fetched or user-supplied local data. It is never committed.
Installs mods/<TITLE_ID>/ (exefs/code.ips, romfs/) under the data directory.
"""
import hashlib
import http.client
import os
import shutil
import urllib.request
import zipfile
from pathlib import Path, PurePosixPath

from .variants import IPS_SHA256

RELEASE_URL = ("https://github.com/No-Check9467/FabStyle-English/releases/download/"
               "v0.9.5-beta/FabStyle-English-v0.9.5-beta-Emulator-Citra-Azahar-ManicEMU.zip")
EXPECTED_ZIP_SIZE = 337809216
TITLE_ID = "0004000000071D00"
TIMEOUT_S = 30
CHUNK = 1 << 16


class PatchError(Exception):
    pass


def safe_member(name: str) -> PurePosixPath:
    if (
        not name
        or "\\" in name
        or name.startswith("/")
        or len(name) > 1 and name[1] == ":"
        or any(part == ".." for part in name.split("/"))
    ):
        raise PatchError(f"unsafe zip member: {name!r}")
    return PurePosixPath(name)


def extract_title_subtree(zip_path: Path, staging: Path) -> None:
    with zipfile.ZipFile(zip_path) as zf:
        infos = zf.infolist()
        for info in infos:
            safe_member(info.filename)

        for info in infos:
            name = info.filename
            if name.endswith("/"):
                continue
            parts = name.split("/")
            idx = None
            for i, part in enumerate(parts):
                if part == "Citra" and i + 1 < len(parts) and parts[i + 1] == TITLE_ID:
                    idx = i
                    break
            if idx is None:
                continue
            rel = parts[idx + 2:]
            if not rel:
                continue
            target = staging / Path(*rel)
            target.parent.mkdir(parents=True, exist_ok=True)
            target.write_bytes(zf.read(info))

    if not (staging / "exefs" / "code.ips").is_file():
        raise PatchError("release has no exefs/code.ips")


def download_zip(url: str, dest: Path, expected_size: int, on_progress=None) -> None:
    dest.parent.mkdir(parents=True, exist_ok=True)
    try:
        with urllib.request.urlopen(url, timeout=TIMEOUT_S) as resp, open(dest, "wb") as fh:
            done = 0
            while True:
                chunk = resp.read(CHUNK)
                if not chunk:
                    break
                fh.write(chunk)
                done += len(chunk)
                if on_progress is not None:
                    on_progress(done, expected_size)
    except (OSError, http.client.HTTPException) as e:
        raise PatchError(f"unreachable or interrupted download: {e}") from e
    if done != expected_size:
        raise PatchError(f"download size {done} != expected {expected_size}")


def verify_ips(title_dir: Path) -> None:
    data = (title_dir / "exefs" / "code.ips").read_bytes()
    found = hashlib.sha256(data).hexdigest()
    if found != IPS_SHA256:
        raise PatchError(f"code.ips sha256 mismatch: found {found}, expected {IPS_SHA256}")


def install_title(staged: Path, mods: Path) -> Path:
    target = mods / TITLE_ID
    old = mods / (".old-" + TITLE_ID)

    mods.mkdir(parents=True, exist_ok=True)

    if target.exists():
        shutil.rmtree(old, ignore_errors=True)
        os.rename(target, old)

    try:
        os.rename(staged, target)
    except OSError as e:
        if old.exists():
            os.rename(old, target)
        raise PatchError(f"install failed: {e}") from e

    if old.exists():
        shutil.rmtree(old, ignore_errors=True)

    return target


def stage_source(src: Path, staging: Path) -> None:
    staging.mkdir(parents=True, exist_ok=True)

    if src.is_file():
        extract_title_subtree(src, staging)
        return

    if src.is_dir():
        title_root = src / "Citra" / TITLE_ID
        if title_root.is_dir():
            shutil.copytree(title_root, staging, dirs_exist_ok=True)
            return

        if (src / "exefs" / "code.ips").is_file():
            shutil.copytree(src, staging, dirs_exist_ok=True)
            return

    raise PatchError(f"not a release zip, release folder or {TITLE_ID} folder: {src}")


def run_patch(data: Path, *, download: bool, src: Path | None = None, emit=None) -> Path:
    if not download and src is None:
        raise PatchError("need download or a source")

    mods = data / "mods"
    mods.mkdir(parents=True, exist_ok=True)
    part = mods / ".download.part"
    staging = mods / ".staging"

    shutil.rmtree(staging, ignore_errors=True)
    part.unlink(missing_ok=True)

    try:
        if download:
            def progress(done, total):
                if emit is not None:
                    emit(done / total if total else 0.0, "downloading", done, total)

            download_zip(RELEASE_URL, part, EXPECTED_ZIP_SIZE, progress)
            source = part
        else:
            source = src

        stage_source(source, staging)
        verify_ips(staging)
        return install_title(staging, mods)
    finally:
        part.unlink(missing_ok=True)
        shutil.rmtree(staging, ignore_errors=True)
