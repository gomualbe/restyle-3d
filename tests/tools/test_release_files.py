"""Tests for the release files: packaging README, README.md, release workflow, acceptance script, presets."""
import json
import re
import shutil
import subprocess
import sys
from pathlib import Path

import pytest
import yaml

REPO = Path(__file__).resolve().parents[2]


def test_packaging_readme_has_credits_and_requirements():
    text = (REPO / "packaging" / "README.txt").read_text(encoding="utf-8")

    required = (
        "Translations by the restyle-3d project, MIT license — https://github.com/gomualbe/restyle-3d",
        "decrypted",
        "No game data is included",
        "CTR-P-AFVJ",
        "portable.txt",
        r"%APPDATA%\FabStyle",
        "Zakuro",
        "recomplauncher.json",
        "M PLUS Rounded",
        "German, Spanish, French, Italian and Brazilian Portuguese",
    )

    for s in required:
        assert s in text, f"missing: {s!r}"


def test_controls_circle_pad_is_left_stick_only():
    lines = (REPO / "packaging" / "README.txt").read_text(encoding="utf-8").splitlines()

    row = next((line for line in lines if line.strip().startswith("Circle Pad")), None)
    assert row is not None, "Circle Pad row missing"

    # The table row may wrap onto following indented continuation lines.
    wrapped = [row]
    for line in lines[lines.index(row) + 1:]:
        if line.strip() and line[:1].isspace():
            wrapped.append(line)
        else:
            break
    full_row = " ".join(part.strip() for part in wrapped)

    assert "left stick" in row.lower(), "Circle Pad must be mapped to the left stick"
    assert "d-pad" not in full_row.lower(), "D-pad must not drive the Circle Pad"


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


def test_readme_names_v0_3_0_and_zakuro():
    text = (REPO / "README.md").read_text(encoding="utf-8")

    assert "v0.3.0" in text, "README does not mention the v0.3.0 release"
    assert "https://github.com/fearkov/zakuro" in text, "README does not credit Zakuro"
    assert "recomplauncher.json" in text, "README does not mention the RecompLauncher manifest"
    assert "Not playable yet" not in text, "README still calls the game not playable"


def test_workflow_yaml_valid():
    wf = yaml.safe_load((REPO / ".github" / "workflows" / "release.yml").read_text(encoding="utf-8"))
    triggers = wf.get(True, wf.get("on"))

    assert "workflow_dispatch" in triggers, "missing workflow_dispatch trigger"
    assert triggers["push"]["tags"] == ["v*"], "push trigger must fire on v* tags only"

    jobs = wf["jobs"]
    for name in ("windows", "linux", "macos"):
        assert name in jobs, f"missing job: {name}"

    windows = jobs["windows"]
    assert windows["runs-on"] == "windows-latest", "windows job must run on windows-latest"
    assert windows["permissions"]["contents"] == "write", "windows job needs contents: write"
    assert windows["defaults"]["run"]["shell"] == "bash", "windows job should default to bash shell"

    # The Windows job creates the release; the others upload to it, only for a tag.
    for name, runner, zip_end in (("macos", "macos-latest", "macOS-arm64.zip"),
                                  ("linux", "ubuntu-22.04", "Linux-x64.zip")):
        job = jobs[name]
        assert job["runs-on"] == runner and "if" not in job
        assert job["needs"] == "windows" and job["permissions"]["contents"] == "write"
        upload = [s for s in job["steps"] if "gh release upload" in s.get("run", "")]
        assert len(upload) == 1 and "refs/tags/v" in upload[0]["if"]
        assert zip_end in upload[0]["run"]

    runs = [s.get("run", "") for s in windows["steps"]]

    venv_idx = [i for i, r in enumerate(runs) if "-m venv .venv" in r][0]
    configure_idx = [i for i, r in enumerate(runs) if "cmake --preset win-mingw" in r][0]
    assert venv_idx < configure_idx, "virtualenv must be created before cmake configure"

    assert any("fetch_deps.py" in r for r in runs), "missing fetch_deps.py step"
    assert any("ctest --preset win-mingw" in r for r in runs), "missing ctest run step"
    assert any("-m pytest" in r for r in runs), "missing pytest run step"
    assert any("scripts/package.py" in r for r in runs), "missing scripts/package.py step"
    assert sum(r.count("check_package.py") for r in runs) == 2, (
        "check_package.py must run twice (directory and zip)"
    )

    release_steps = [s for s in windows["steps"] if "gh release create" in s.get("run", "")]
    assert len(release_steps) == 1, "expected exactly one gh release create step"
    release_step = release_steps[0]
    assert "--prerelease" not in release_step["run"], "releases are stable from v0.3.1"
    assert release_step["if"] == "startsWith(github.ref, 'refs/tags/v')", (
        "release step must be gated on refs/tags/v"
    )

    assert any("GITHUB_REF_NAME" in r for r in runs), "missing GITHUB_REF_NAME usage"


def test_acceptance_dry_run_lists_steps(tmp_path):
    proc = subprocess.run(
        [sys.executable, "-I", str(REPO / "scripts" / "acceptance.py"),
         "--zip", str(tmp_path / "pkg.zip"),
         "--rom", str(tmp_path / "game.3ds"),
         "--dry-run"],
        capture_output=True, text=True, encoding="utf-8", timeout=60,
    )

    assert proc.returncode == 0, f"dry run failed (rc={proc.returncode}):\n{proc.stderr}"

    for needle in ("prepare jp", "prepare en --english", "zakuro --headless", "--mute"):
        assert needle in proc.stdout, f"missing step {needle!r} in dry-run output:\n{proc.stdout}"

    assert str(tmp_path / "pkg.zip") in proc.stdout, (
        f"dry run did not echo zip path:\n{proc.stdout}"
    )

    assert not (tmp_path / "pkg.zip").exists(), "dry run must not create pkg.zip"


def test_acceptance_missing_zip_is_clean_error(tmp_path, capsys):
    import importlib.util

    path = REPO / "scripts" / "acceptance.py"
    spec = importlib.util.spec_from_file_location("_fab_scripts_acceptance", path)
    mod = importlib.util.module_from_spec(spec)
    sys.modules["_fab_scripts_acceptance"] = mod
    try:
        spec.loader.exec_module(mod)

        rc = mod.main(
            ["--zip", str(tmp_path / "missing.zip"), "--rom", str(tmp_path / "game.3ds")]
        )
    finally:
        sys.modules.pop("_fab_scripts_acceptance", None)

    assert rc == 1

    captured = capsys.readouterr()
    assert "error:" in captured.err, f"expected 'error:' in stderr, got: {captured.err!r}"
    assert "Traceback" not in captured.err, f"unexpected traceback in stderr: {captured.err!r}"


def test_placeholder_presets_are_hidden_and_windows_presets_list():
    data = json.loads((REPO / "CMakePresets.json").read_text(encoding="utf-8"))
    by_name = {p["name"]: p for p in data["configurePresets"]}

    for name in ("macos-x64",):
        assert name in by_name, f"missing preset {name}"
        assert by_name[name].get("hidden") is True, f"{name} should be hidden"
        desc = str(by_name[name].get("description", "")).lower()
        assert "not yet supported" in desc, f"{name} description missing note"

    for name in ("win-clang", "win-mingw"):
        assert name in by_name, f"missing preset {name}"
        assert by_name[name].get("hidden", False) is False, f"{name} should be visible"

    mac = by_name["macos-arm64"]  # real preset, only offered on a Mac host
    assert mac.get("hidden", False) is False
    assert mac["condition"]["rhs"] == "Darwin"
    assert mac["cacheVariables"]["CMAKE_OSX_ARCHITECTURES"] == "arm64"
    assert mac["cacheVariables"]["FAB_LAUNCHER_ONLY"] == "ON"

    linux = by_name["linux-x64"]  # real preset, only offered on a Linux host
    assert linux.get("hidden", False) is False
    assert linux["condition"]["rhs"] == "Linux"
    assert linux["cacheVariables"]["FAB_LAUNCHER_ONLY"] == "ON"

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
    assert "macos-x64" not in proc.stdout, "hidden macos-x64 was listed"


def _acceptance():
    import importlib.util
    spec = importlib.util.spec_from_file_location("_fab_acc2", REPO / "scripts" / "acceptance.py")
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


def test_acceptance_checks_english_text(tmp_path):
    acc = _acceptance()
    tr = REPO / "translations" / "en"
    name, text = acc.english_sample(tr)
    msg_dir = tmp_path / "mods" / "0004000000071D00" / "romfs" / "Msg"
    msg_dir.mkdir(parents=True)
    (msg_dir / name).write_bytes(b"\0" + text + b"\0")
    acc.check_english(tmp_path, tr)
    (msg_dir / name).write_bytes(b"\0japanese\0")
    with pytest.raises(RuntimeError):
        acc.check_english(tmp_path, tr)


def test_readmes_no_longer_mention_the_patch():
    for name in ("README.txt", "README-macOS.txt", "README-Linux.txt"):
        text = (REPO / "packaging" / name).read_text(encoding="utf-8")
        assert "No-Check9467" not in text and "338 MB" not in text, name
