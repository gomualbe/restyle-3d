"""Tests for scripts/text_translate.py and scripts/text_extract.py (fake local LLM endpoint)."""

import importlib.util
import json
import threading
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path

import pytest

repo_root = Path(__file__).parents[2]


def _load(name, filename):
    spec = importlib.util.spec_from_file_location(name, repo_root / "scripts" / filename)
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


tt = _load("text_translate", "text_translate.py")
te = _load("text_extract", "text_extract.py")

ENTRY = {"i": 3, "src": "abcd1234", "ja": "{1B4B}セ{1B48}ーブ{05}", "max_cols": 10, "max_lines": 1}


def write_ja(tmp_path, strings):
    ja_dir = tmp_path / "ja" / "msg"
    ja_dir.mkdir(parents=True, exist_ok=True)
    path = ja_dir / "a.json"
    path.write_text(json.dumps({"file": "a.dat", "strings": strings}, ensure_ascii=False), encoding="utf-8")
    return path


@pytest.fixture()
def fake_llm():
    """Local chat-completions server: returns (endpoint, replies, calls)."""
    replies: list[str] = []
    calls: list[bool] = []

    class Handler(BaseHTTPRequestHandler):
        def do_POST(self):
            self.rfile.read(int(self.headers.get("Content-Length", 0)))
            calls.append(True)
            reply = replies.pop(0) if replies else ""
            body = json.dumps({"choices": [{"message": {"content": reply}}]}).encode("utf-8")
            self.send_response(200)
            self.send_header("Content-Type", "application/json")
            self.send_header("Content-Length", str(len(body)))
            self.end_headers()
            self.wfile.write(body)

        def log_message(self, format, *args):
            pass

    server = ThreadingHTTPServer(("127.0.0.1", 0), Handler)
    threading.Thread(target=server.serve_forever, daemon=True).start()
    yield f"http://127.0.0.1:{server.server_address[1]}/v1", replies, calls
    server.shutdown()
    server.server_close()


def _run(tmp_path, endpoint, rejects):
    ja_path = write_ja(tmp_path, [ENTRY])
    return ja_path, tt.translate_file(ja_path, tmp_path / "en", {}, endpoint, "test-model", rejects)


def test_good_answer_written(fake_llm, tmp_path):
    endpoint, replies, calls = fake_llm
    replies.append('[{"id": 3, "en": "Save{05}"}]')
    rejects: list = []
    ja_path, n = _run(tmp_path, endpoint, rejects)
    assert n == 1 and len(calls) == 1
    data = json.loads((tmp_path / "en" / "msg" / ja_path.name).read_text(encoding="utf-8"))
    assert data == {"file": "a.dat", "strings": [{"i": 3, "src": "abcd1234", "en": "Save{05}"}]}
    assert rejects == []


def test_dropped_placeholder_retried_then_rejected(fake_llm, tmp_path):
    endpoint, replies, calls = fake_llm
    replies.extend(['[{"id": 3, "en": "Save"}]'] * 3)
    rejects: list = []
    _, n = _run(tmp_path, endpoint, rejects)
    assert n == 0 and len(calls) == 3
    assert rejects[0]["why"] == "placeholders"


def test_retry_succeeds(fake_llm, tmp_path):
    endpoint, replies, calls = fake_llm
    replies.extend(['[{"id": 3, "en": "Save"}]', '[{"id": 3, "en": "Save{05}"}]'])
    _, n = _run(tmp_path, endpoint, [])
    assert n == 1 and len(calls) == 2


def test_too_long_line_rejected(fake_llm, tmp_path):
    endpoint, replies, calls = fake_llm
    replies.extend(['[{"id": 3, "en": "Save your game now{05}"}]'] * 3)
    rejects: list = []
    _, n = _run(tmp_path, endpoint, rejects)
    assert n == 0
    assert rejects[0]["why"] == "line too long"


def test_rerun_skips_done(fake_llm, tmp_path):
    endpoint, replies, calls = fake_llm
    replies.append('[{"id": 3, "en": "Save{05}"}]')
    ja_path, n = _run(tmp_path, endpoint, [])
    assert n == 1
    before = len(calls)
    assert tt.translate_file(ja_path, tmp_path / "en", {}, endpoint, "test-model", []) == 0
    assert len(calls) == before


def test_garbage_answer_rejected(fake_llm, tmp_path):
    endpoint, replies, calls = fake_llm
    replies.extend(["sorry"] * 3)
    rejects: list = []
    _, n = _run(tmp_path, endpoint, rejects)
    assert n == 0
    assert rejects[0]["why"] == "not a string"


def test_cells():
    assert te.cells("ab{05}") == 2
    assert te.cells("セーブ") == 6


def test_relax_widens_only_dialog_lines():
    wide = {"ja": "abc", "max_cols": 28, "max_lines": 3}
    narrow = {"ja": "abc", "max_cols": 16, "max_lines": 2}
    assert tt.budget(wide, False) == 28
    assert tt.budget(wide, True) == tt.DIALOG_COLS
    assert tt.budget(narrow, True) == 16
    line = "x" * 33
    assert tt.check(wide, line) == "line too long"
    assert tt.check(wide, line, relax=True) is None
    assert tt.check(narrow, "x" * 20, relax=True) == "line too long"


def test_value_selector_after_02_must_match():
    entry = {"ja": "{02}-円の資金で{02}(種", "max_cols": 30, "max_lines": 1}
    assert tt.check(entry, "Spent {02}- on {02}( types", relax=True) is None
    assert tt.check(entry, "Spent {02} on {02} types", relax=True) == "placeholders"


def test_format_args_may_drop_trailing_but_never_add():
    entry = {"ja": "%sさんの店、%s位", "max_cols": 30, "max_lines": 1}
    assert tt.check(entry, "%s, rank %s", relax=True) is None
    assert tt.check(entry, "Hi %s", relax=True) is None
    assert tt.check(entry, "%s %s %s", relax=True) == "placeholders"
    assert tt.check({"ja": "やあ", "max_cols": 30, "max_lines": 1}, "Hi %s", relax=True) == "placeholders"
