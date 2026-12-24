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
    assert prepare["program"] == ["python/python.exe", "FabStyle.app/Contents/Resources/python/bin/python3.13",
                                  "python/bin/python3.13"]

    args = prepare["args"]
    assert args[args.index("--rom") + 1] == "{input:game}"
    assert args[args.index("--data") + 1] == "{data}"

    assert prepare["done"] == ["{data}/prepared-0.4.5"]

    start = manifest["start"]
    assert start["program"] == ["zakuro/zakuro.exe", "FabStyle.app/Contents/Resources/zakuro/Zakuro.app",
                                "zakuro/zakuro"]
    assert start["args"] == ["{input:game}", "--data", "{data}"]

    assert manifest["saves"] == ["{data}/user/savedata"]


def test_manifest_done_marker_matches_build():
    from fabstyle_tools import build

    manifest = load_manifest()
    done = manifest["prepare"]["done"]

    assert done[0] == "{data}/" + build.PREPARED


def test_language_options():
    manifest = load_manifest()
    options = manifest["prepare"]["options"]

    assert [(o["id"], o["args"]) for o in options] == [("english", ["--english"]),
                                                       ("german", ["--language", "de"]),
                                                       ("spanish", ["--language", "es"]),
                                                       ("french", ["--language", "fr"]),
                                                       ("italian", ["--language", "it"]),
                                                       ("portuguese", ["--language", "pt"])]
    assert all(o["license"]["url"].startswith("https://") for o in options)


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
