"""Confirmation gate of DiaChat: driven by the effect tag and per-call risk check."""
import importlib.util
import os
from types import SimpleNamespace

_SCRIPT = os.path.join(os.path.dirname(__file__), "..", "scripts", "dia_chat.py")
_spec = importlib.util.spec_from_file_location("dia_chat_under_test", _SCRIPT)
dia_chat = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(dia_chat)


def _entry(name, effect, has_risk=False):
    return {"name": name, "description": name + " desc", "effect": effect,
            "hasRiskCheck": has_risk, "params": []}


class Harness:
    def __init__(self, manifest, risk=None, risk_raises=False, confirm=True):
        self.manifest = manifest
        self.risk = risk
        self.risk_raises = risk_raises
        self.confirm = confirm
        self.executed = []
        self.risk_calls = []
        self.confirms = []
        self.orch = dia_chat.ChatOrchestrator(
            token_callback=lambda t, d: None,
            manifest_getter=lambda: self.manifest,
            execute_action=self._execute,
            confirm_callback=self._confirm,
        )

    def _execute(self, name, params):
        if name == "actions.check_risk":
            self.risk_calls.append(params)
            if self.risk_raises:
                raise RuntimeError("boom")
            return self.risk
        self.executed.append(name)
        return {"ok": True}

    def _confirm(self, call_id, fn, params, description):
        self.confirms.append((fn, description))
        self.orch.on_confirm_response(call_id, self.confirm)

    def call(self, fn, params=None):
        tc = SimpleNamespace(fn=fn, params=params or {}, call_id="c1")
        return self.orch._handle_tool_call(tc, 1, [], [])


def test_destructive_always_confirms_and_runs_after_confirm():
    h = Harness([_entry("a.del", "destructive")])
    assert h.call("a.del") == {"ok": True}
    assert len(h.confirms) == 1
    assert h.risk_calls == []


def test_destructive_cancelled_does_not_execute():
    h = Harness([_entry("a.del", "destructive")], confirm=False)
    assert "error" in h.call("a.del")
    assert h.executed == []


def test_risky_apply_command_confirms_with_description():
    h = Harness([_entry("manifest.apply_command", "control", True)],
                risk={"risky": True, "description": "removes 3 nodes"})
    h.call("manifest.apply_command", {"x": 1})
    assert h.confirms == [("manifest.apply_command", "removes 3 nodes")]
    assert h.risk_calls == [{"action": "manifest.apply_command", "params": {"x": 1}}]
    assert h.executed == ["manifest.apply_command"]


def test_non_risky_apply_command_executes_without_confirmation():
    h = Harness([_entry("manifest.apply_command", "control", True)],
                risk={"risky": False, "description": ""})
    h.call("manifest.apply_command")
    assert h.confirms == []
    assert h.executed == ["manifest.apply_command"]


def test_observe_never_confirms_and_skips_risk_check():
    h = Harness([_entry("a.get", "observe", True)], risk={"risky": True, "description": "x"})
    h.call("a.get")
    assert h.confirms == []
    assert h.risk_calls == []
    assert h.executed == ["a.get"]


def test_control_without_risk_check_does_not_confirm():
    h = Harness([_entry("a.set", "control", False)])
    h.call("a.set")
    assert h.confirms == []
    assert h.risk_calls == []
    assert h.executed == ["a.set"]


def test_unspecified_risky_confirms():
    h = Harness([_entry("a.misc", "unspecified", True)],
                risk={"risky": True, "description": "danger"})
    h.call("a.misc")
    assert h.confirms == [("a.misc", "danger")]


def test_risk_check_error_treated_as_risky():
    h = Harness([_entry("a.misc", "control", True)], risk_raises=True)
    h.call("a.misc")
    assert h.confirms == [("a.misc", "risk check failed")]


def test_legacy_destructive_key_is_ignored():
    entry = _entry("a.old", "control")
    entry["destructive"] = True
    h = Harness([entry])
    h.call("a.old")
    assert h.confirms == []
