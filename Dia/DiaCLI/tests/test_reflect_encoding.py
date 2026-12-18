"""Encoding and serialisation behaviour of `dia reflect` (registeredtypes.diaschema).

Regression: the binary's UTF-8 stdout was decoded with the locale code page (cp1252),
so an em dash in a description became mojibake in the committed schema.
"""
from __future__ import annotations

import json
import subprocess
from pathlib import Path
from types import SimpleNamespace

from dia_cli.commands.reflect import reflect_handler
from dia_cli.commands.reflect.reflect_handler import (
    handle_reflect,
    parse_schema_output,
    serialize_schema,
)

EM_DASH = chr(0x2014)
MOJIBAKE = EM_DASH.encode("utf-8").decode("cp1252")  # what the old code produced

SCHEMA = {
    "game": "g",
    "version": {"major": 1, "minor": 0},
    "components": [
        {
            "type_id": "AttributeSetComponent",
            "description": f"Wraps one AttributeSet {EM_DASH} resolved values.",
            "default_values": {"schema_name": {"value": ""}, "position": None},
            "fields": [{"name": "position", "kind": "nested", "default": None}],
        }
    ],
    "modules": [],
    "processing_units": [],
}


def _binary_stdout(schema: dict) -> bytes:
    """What the C++ --dump-schema writes: raw UTF-8 (jsoncpp, emitUTF8)."""
    return json.dumps(schema, indent=2, ensure_ascii=False).encode("utf-8")


def test_parse_decodes_utf8_not_locale_codepage():
    parsed = parse_schema_output(_binary_stdout(SCHEMA))
    desc = parsed["components"][0]["description"]
    assert desc == f"Wraps one AttributeSet {EM_DASH} resolved values."
    assert MOJIBAKE not in desc


def test_parse_accepts_bom():
    raw = b"\xef\xbb\xbf" + _binary_stdout(SCHEMA)
    assert parse_schema_output(raw)["game"] == "g"


def test_serialize_escapes_em_dash_as_ascii_and_round_trips():
    out = serialize_schema(SCHEMA)
    assert all(b < 128 for b in out)
    assert b"\\u2014" in out
    assert b"\\u00e2" not in out  # no mojibake escape
    assert json.loads(out.decode("ascii")) == SCHEMA


def test_serialize_keeps_null_and_object_defaults_distinct():
    back = json.loads(serialize_schema(SCHEMA))
    comp = back["components"][0]
    assert comp["default_values"]["position"] is None
    assert comp["fields"][0]["default"] is None
    assert comp["default_values"]["schema_name"] == {"value": ""}


def test_serialize_is_deterministic_lf_and_no_trailing_newline():
    first = serialize_schema(SCHEMA)
    assert serialize_schema(json.loads(first)) == first
    assert b"\r" not in first
    assert not first.endswith(b"\n")
    assert first.startswith(b'{\n  "game"')  # 2-space indent, key order preserved


def _run_reflect(tmp_path: Path, monkeypatch, stdout: bytes) -> bytes:
    """Run handle_reflect against a fake binary whose stdout is ``stdout``. The fake
    ``subprocess.run`` decodes with cp1252 when text=True, as Python does on Windows."""
    binary_dir = tmp_path / "bin"
    binary_dir.mkdir(exist_ok=True)
    (binary_dir / "App.exe").write_bytes(b"")
    cfg = SimpleNamespace(targets={"app": SimpleNamespace(app_name="App")})
    monkeypatch.setattr(reflect_handler, "load_pipeline_config", lambda root: cfg)
    monkeypatch.setattr(reflect_handler, "resolve_out_dir", lambda *a, **k: binary_dir)

    def fake_run(cmd, capture_output=False, text=False, cwd=None, **kw):
        out = stdout.decode("cp1252", errors="replace") if text else stdout
        err = "" if text else b""
        return subprocess.CompletedProcess(cmd, 0, out, err)

    monkeypatch.setattr(reflect_handler.subprocess, "run", fake_run)
    assert handle_reflect(tmp_path, "app", "Debug", False) == 0
    return (tmp_path / "Cluiche" / "Assets" / "App" / "registeredtypes.diaschema").read_bytes()


def test_handle_reflect_writes_correct_em_dash_and_is_stable(tmp_path, monkeypatch):
    first = _run_reflect(tmp_path, monkeypatch, _binary_stdout(SCHEMA))
    written = json.loads(first)
    assert written["components"][0]["description"] == f"Wraps one AttributeSet {EM_DASH} resolved values."
    assert b"\\u00e2" not in first
    # Second run over identical binary output: nothing to write, file bytes identical.
    second = _run_reflect(tmp_path, monkeypatch, _binary_stdout(SCHEMA))
    assert second == first
