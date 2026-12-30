"""Tests for recomplauncher.json (written by qwen4-35b-a3b)."""
import json
import re
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]


def load_manifest():
    with (REPO / "recomplauncher.json").open(encoding="utf-8") as fh:
        return json.load(fh)


def test_manifest_shape():
    manifest = load_manifest()

    assert manifest["format"] == 1
    assert manifest["repo"] == "gomualbe/restyle-3d"

    inputs = manifest["inputs"]
    assert [item["id"] for item in inputs] == ["game"]
    assert inputs[0]["formats"][0]["extensions"] == ["3ds", "cci"]

    prepare = manifest["prepare"]
    start = manifest["start"]
    assert start["program"] == ["FabStyle.exe", "FabStyle.app", "FabStyle"]
    assert prepare["program"] == start["program"]

    assert prepare["args"] == ["--prepare", "--rom", "{input:game}", "--data", "{data}"]
    assert prepare["done"] == ["{data}/prepared-0.4.5"]

    assert start["args"] == ["--rom", "{input:game}", "--data", "{data}", "--play"]
    assert start["opens"] == "game"

    assert manifest["saves"] == ["{data}/user/savedata"]


def test_manifest_done_marker_matches_build():
    from fabstyle_tools import build

    manifest = load_manifest()
    done = manifest["prepare"]["done"]

    assert done[0] == "{data}/" + build.PREPARED


def test_language_options():
    manifest = load_manifest()
    options = manifest["prepare"]["options"]

    *languages, movies = options
    assert [(o["id"], o["args"]) for o in languages] == [("english", ["--language", "en"]),
                                                         ("german", ["--language", "de"]),
                                                         ("spanish", ["--language", "es"]),
                                                         ("french", ["--language", "fr"]),
                                                         ("italian", ["--language", "it"]),
                                                         ("portuguese", ["--language", "pt"])]
    assert all(o["license"]["url"].startswith("https://") for o in languages)
    # an option without a license starts ticked
    assert (movies["id"], movies["args"]) == ("movies", ["--movies"]) and "license" not in movies


def test_placeholders_known():
    manifest = load_manifest()
    allowed = {"data", "install", "input:game"}

    def walk(node):
        if isinstance(node, str):
            for name in re.findall(r"\{([^}]*)\}", node):
                assert name in allowed, f"unknown placeholder {{{name}}}"
        elif isinstance(node, dict):
            for value in node.values():
                walk(value)
        elif isinstance(node, list):
            for value in node:
                walk(value)

    walk(manifest)


def test_settings_file_is_the_programs():
    config, = load_manifest()["config"]
    mac, other = config["file"]
    data_rs = (REPO / "app" / "src" / "data.rs").read_text(encoding="utf-8")

    assert config["format"] == "toml"
    assert mac["if"] == "{install}/FabStyle.app" and "if" not in other
    for entry, base in ((mac, "zakuro-home/Library/Application Support"), (other, "zakuro-appdata")):
        assert entry["path"] == "{data}/" + base + "/zakuro/settings.toml"
        assert f'"{base}"' in data_rs


def test_settings_defaults_are_choices():
    for setting in load_manifest()["settings"]:
        (key, default), = setting["defaults"].items()
        if "slider" in setting:
            slider = setting["slider"]
            assert slider["key"] == key and slider["min"] <= float(default) <= slider["max"]
        else:
            assert default in [choice["set"][key] for choice in setting["choices"]], setting["id"]
