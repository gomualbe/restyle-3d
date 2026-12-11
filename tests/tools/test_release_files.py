"""Tests for the release files: packaging README, README.md, release workflow, acceptance script, presets."""
import json
import re
import shutil
import subprocess
import sys
from pathlib import Path

import pytest

REPO = Path(__file__).resolve().parents[2]


def test_packaging_readme_has_credits_and_requirements():
    text = (REPO / "packaging" / "README.txt").read_text(encoding="utf-8")

    required = (
        "English translation by No-Check9467 — https://github.com/No-Check9467/FabStyle-English",
        "https://github.com/No-Check9467/FabStyle-English/releases/tag/v0.9.5-beta",
        "decrypted",
        "not included",
        "CTR-P-AFVJ",
        "portable.txt",
        r"%APPDATA%\FabStyle",
        "Not playable yet",
        "technical preview",
        "Italiano",
    )

    for s in required:
        assert s in text, f"missing: {s!r}"


def test_readme_releases_players_developers_and_linker_note():
    text = (REPO / "README.md").read_text(encoding="utf-8")

    assert "## Releases" in text, "README is missing a '## Releases' section"
    assert (
        "https://github.com/gomualbe/restyle-3d/releases" in text
    ), "README does not link to the GitHub releases page"
    assert "## Players" in text, "README is missing a '## Players' section"
    assert "## Developers" in text, "README is missing a '## Developers' section"
    assert "libc++" in text, "README does not mention libc++ as the required runtime"
    assert (
        "libgcc, libstdc++" not in text
    ), "README should not list libgcc/libstdc++ as supported runtimes"


def test_workflow_jobs_and_release_steps():
    text = (REPO / ".github" / "workflows" / "release.yml").read_text(encoding="utf-8")
    jobs = {}
    for block in re.split(r"(?m)^  (?=[A-Za-z_][\w-]*:\s*$)", text.split("jobs:", 1)[1]):
        m = re.match(r"([\w-]+):", block)
        if m:
            jobs[m.group(1)] = block

    assert {"windows", "linux", "macos"} <= set(jobs), f"missing jobs: {sorted({'windows', 'linux', 'macos'} - set(jobs))}"

    win = jobs["windows"]
    assert "runs-on: windows-latest" in win, "windows job must run on windows-latest"
    assert "if: false" not in win, "windows job must not be disabled with 'if: false'"

    for name in ("linux", "macos"):
        assert "if: false" in jobs[name], f"{name} job should be disabled with 'if: false'"

    for needle in (
        "contents: write",
        "fetch_deps.py",
        "cmake --preset win-mingw",
        "ctest --preset win-mingw",
        "pytest",
        "scripts/package.py",
        "check_package.py",
        "--prerelease",
    ):
        assert needle in win, f"windows job is missing {needle!r}"

    assert "GITHUB_REF_NAME" in win, "windows job must derive version from GITHUB_REF_NAME"


def test_acceptance_dry_run_lists_steps(tmp_path):
    proc = subprocess.run(
        [sys.executable, "-I", str(REPO / "scripts" / "acceptance.py"),
         "--zip", str(tmp_path / "pkg.zip"),
         "--rom", str(tmp_path / "game.3ds"),
         "--dry-run"],
        capture_output=True, text=True, encoding="utf-8", timeout=60,
    )

    assert proc.returncode == 0, f"dry run failed (rc={proc.returncode}):\n{proc.stderr}"

    for needle in ("import", "patch --from", "game --variant en", "--headless"):
        assert needle in proc.stdout, f"missing step {needle!r} in dry-run output:\n{proc.stdout}"

    patch_line = next(
        (line for line in proc.stdout.splitlines() if "patch --from" in line), ""
    )
    assert "0004000000071D00" in patch_line, (
        f"default patch source should be the repo mods folder, got: {patch_line!r}"
    )

    assert str(tmp_path / "pkg.zip") in proc.stdout, (
        f"dry run did not echo zip path:\n{proc.stdout}"
    )

    assert not (tmp_path / "pkg.zip").exists(), "dry run must not create pkg.zip"


def test_placeholder_presets_are_hidden_and_windows_presets_list():
    data = json.loads((REPO / "CMakePresets.json").read_text(encoding="utf-8"))
    by_name = {p["name"]: p for p in data["configurePresets"]}

    for name in ("linux-x64", "macos-arm64", "macos-x64"):
        assert name in by_name, f"missing preset {name}"
        assert by_name[name].get("hidden") is True, f"{name} should be hidden"
        desc = str(by_name[name].get("description", "")).lower()
        assert "not yet supported" in desc, f"{name} description missing note"

    for name in ("win-clang", "win-mingw"):
        assert name in by_name, f"missing preset {name}"
        assert by_name[name].get("hidden", False) is False, f"{name} should be visible"

    cmake = shutil.which("cmake")
    if cmake is None:
        pytest.skip("cmake not on PATH")

    proc = subprocess.run(
        [cmake, "--list-presets"],
        cwd=REPO,
        capture_output=True,
        text=True,
        encoding="utf-8",
        timeout=120,
    )
    assert proc.returncode == 0, f"cmake --list-presets failed: {proc.stderr}"
    assert "win-clang" in proc.stdout, "win-clang not listed"
    assert "win-mingw" in proc.stdout, "win-mingw not listed"
    assert "linux-x64" not in proc.stdout, "hidden linux-x64 was listed"
