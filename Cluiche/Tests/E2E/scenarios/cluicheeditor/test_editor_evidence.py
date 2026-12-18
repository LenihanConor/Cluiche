"""journey-checks-and-evidence Task 1 (AC3, AC4, AC5, AC7): evidence reports, run.json, retry rule, stale judgement.
Uses a stub EditorProcess; no real editor needed."""
import json
import sys
from pathlib import Path

import pytest

pytest_plugins = ["pytester"]
E2E_DIR = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(E2E_DIR))

import editor_evidence  # noqa: E402

CONFTEST = '''
import sys, types
sys.path.insert(0, {e2e!r})
import plugin
from plugin import *
from plugin import editor_app, editor_client, editor_ui, pytest_runtest_makereport, pytest_configure, pytest_addoption

class FakeEditor:
    launches = 0
    def __init__(self, workdir=None, output_path=None, **kw):
        self.workdir, self.output_path = workdir, output_path
        self.gateway_port = 1; self.devtools_port = 1
        self.proc = types.SimpleNamespace(returncode=None, poll=lambda: None, pid=0)
    def start(self):
        FakeEditor.launches += 1
        open(self.output_path, "w").write("EDITOR-OUTPUT-MARKER\\n")
    def wait_line(self, timeout=0):
        if {fail_launches} >= FakeEditor.launches:
            raise AssertionError("no readiness line")
        return 'DIA_READY {{}}'
    def quit(self, timeout=0): pass
    def cleanup(self): pass

plugin.EditorProcess = FakeEditor
plugin._editor_run_dir = lambda config: __import__("pathlib").Path({out!r})
'''

PASS_TEST = '''
import pytest
@pytest.mark.journey(plugin="pluginbrowser", checks=["load_and_register", "no_mutation"], fixture="small_project")
def test_journey(editor_app):
    pass
'''

FAIL_TEST = '''
import pytest
@pytest.mark.journey(plugin="pluginbrowser", checks=["selection"], fixture="empty_project")
def test_journey(editor_app):
    assert False, "real product failure"
'''

UNMARKED = '''
def test_plain(editor_app):
    pass
'''


def _run(pytester, test_src, fail_launches=0, *args):
    out = pytester.path / "run"
    out.mkdir(exist_ok=True)
    ev = pytester.path / "evidence"
    pytester.makeconftest(CONFTEST.format(e2e=str(E2E_DIR), out=str(out), fail_launches=fail_launches))
    pytester.makepyfile(test_x=test_src)
    result = pytester.runpytest_subprocess("-p", "no:cacheprovider", "--evidence-dir", str(ev), *args)
    return result, ev


def _only_report(ev):
    reports = [p for p in ev.glob("*.json") if p.name != "run.json"]
    assert len(reports) == 1, reports
    return json.loads(reports[0].read_text(encoding="utf-8"))


def test_pass_report_has_every_field_and_run_json_matches(pytester):
    result, ev = _run(pytester, PASS_TEST)
    result.assert_outcomes(passed=1)
    rep = _only_report(ev)
    for key in ("journey", "plugin", "checks", "fixture", "revision", "config", "environment",
                "status", "attempts", "editor"):
        assert key in rep, key
    assert rep["plugin"] == "pluginbrowser"
    assert rep["checks"] == ["load_and_register", "no_mutation"]
    assert rep["fixture"] == "small_project"
    assert rep["status"] == "passed"
    assert {"commit", "dirty", "diff_hash"} <= set(rep["revision"])
    assert {"build_config", "windows_build", "display_scale", "cef_version"} <= set(rep["environment"])
    assert len(rep["attempts"]) == 1
    att = rep["attempts"][0]
    assert {"status", "duration_s", "failure_message", "failing_step", "artifacts"} <= set(att)
    assert {"screenshot", "dom_dump", "native_responses"} <= set(att["artifacts"])
    assert rep["editor"]["stdout_log"].endswith("editor_output.log")
    assert rep["editor"]["session_folder"]

    run = json.loads((ev / "run.json").read_text(encoding="utf-8"))
    assert run["counts"]["passed"] == 1
    assert run["total"] == 1
    assert sum(run["counts"].values()) == run["total"]
    assert [j["journey"] for j in run["journeys"]] == [rep["journey"]]


def test_unmarked_tests_produce_no_report(pytester):
    result, ev = _run(pytester, UNMARKED)
    result.assert_outcomes(passed=1)
    assert not list(ev.glob("*.json")) if ev.exists() else True


def test_product_failure_is_failed_and_never_retried(pytester):
    result, ev = _run(pytester, FAIL_TEST, 0, "--retries", "1")
    result.assert_outcomes(failed=1)
    rep = _only_report(ev)
    assert rep["status"] == "failed"
    assert len(rep["attempts"]) == 1
    assert "real product failure" in rep["attempts"][0]["failure_message"]
    run = json.loads((ev / "run.json").read_text(encoding="utf-8"))
    assert run["counts"]["failed"] == 1


def test_inconclusive_without_retries(pytester):
    result, ev = _run(pytester, PASS_TEST, 1)
    result.assert_outcomes(skipped=1)
    rep = _only_report(ev)
    assert rep["status"] == "inconclusive"
    assert len(rep["attempts"]) == 1
    assert "no readiness line" in rep["attempts"][0]["failure_message"]
    assert rep["editor"]["stdout_log"]


def test_inconclusive_then_passing_retry_is_flaky_with_both_attempts(pytester):
    result, ev = _run(pytester, PASS_TEST, 1, "--retries", "1")
    rep = _only_report(ev)
    assert rep["status"] == "flaky"
    assert [a["status"] for a in rep["attempts"]] == ["inconclusive", "passed"]
    assert "no readiness line" in rep["attempts"][0]["failure_message"]
    run = json.loads((ev / "run.json").read_text(encoding="utf-8"))
    assert run["counts"]["flaky"] == 1
    assert run["counts"]["passed"] == 0


def test_inconclusive_twice_stays_inconclusive(pytester):
    result, ev = _run(pytester, PASS_TEST, 2, "--retries", "1")
    rep = _only_report(ev)
    assert rep["status"] == "inconclusive"
    assert len(rep["attempts"]) == 2


def test_judge_stale_vs_head():
    rep = {"status": "passed", "revision": {"commit": "aaa", "dirty": False, "diff_hash": "x"}}
    assert editor_evidence.judge(rep, "bbb") == editor_evidence.STALE
    assert editor_evidence.judge(rep, "aaa") == "passed"


def test_judge_reads_report_path(tmp_path):
    p = tmp_path / "r.json"
    p.write_text(json.dumps({"status": "failed", "revision": {"commit": "aaa"}}), encoding="utf-8")
    assert editor_evidence.judge(p, "zzz") == "stale"
    assert editor_evidence.judge(str(p), "aaa") == "failed"


def test_resolve_status():
    r = editor_evidence.resolve_status
    assert r(["passed"]) == "passed"
    assert r(["failed"]) == "failed"
    assert r(["inconclusive", "passed"]) == "flaky"
    assert r(["inconclusive", "inconclusive"]) == "inconclusive"


# ---------------------------------------------------------------------------
# Task 5: screenshot / DOM / native-response artifacts (evidence only, AC8)
# ---------------------------------------------------------------------------

ART_CONFTEST_EXTRA = '''
import collections, pytest

class StubPlugin:
    def dom_dump(self): return "<html>stub</html>"

class StubUi:
    boom = {boom}
    def __init__(self): self._p = {{}}
    def plugin(self, pid): return self._p.setdefault(pid, StubPlugin())
    def plugins_in_use(self): return list(self._p)
    def screenshot(self, path):
        if StubUi.boom: raise RuntimeError("capture exploded")
        open(path, "wb").write(b"PNG")

class StubClient:
    def __init__(self): self.recent_commands = collections.deque([{{"command": "dia.x", "result": {{"ok": 1}}}}], maxlen=20)

@pytest.fixture(scope="module")
def editor_ui(editor_app):
    return StubUi()

@pytest.fixture(scope="module")
def editor_client(editor_app):
    return StubClient()
'''

ART_PASS = '''
import pytest
@pytest.mark.journey(plugin="pluginbrowser", checks=["selection"], fixture="small_project")
def test_journey(editor_app, editor_ui):
    editor_ui.plugin("PluginBrowser")
'''

ART_FAIL = '''
import pytest
@pytest.mark.journey(plugin="pluginbrowser", checks=["selection"], fixture="small_project")
def test_journey(editor_app, editor_ui, editor_client):
    editor_ui.plugin("PluginBrowser")
    assert False, "product failure"
'''


def _art_run(pytester, src, boom=False):
    out = pytester.path / "run"
    out.mkdir(exist_ok=True)
    ev = pytester.path / "evidence"
    pytester.makeconftest(CONFTEST.format(e2e=str(E2E_DIR), out=str(out), fail_launches=0)
                          + ART_CONFTEST_EXTRA.format(boom=boom))
    pytester.makepyfile(test_x=src)
    result = pytester.runpytest_subprocess("-p", "no:cacheprovider", "--evidence-dir", str(ev))
    return result, ev


def test_failed_attempt_has_screenshot_dom_and_native_artifacts(pytester):
    result, ev = _art_run(pytester, ART_FAIL)
    result.assert_outcomes(failed=1)
    arts = _only_report(ev)["attempts"][0]["artifacts"]
    for kind in ("screenshot", "dom_dump", "native_responses"):
        assert arts[kind] and not Path(arts[kind]).is_absolute()
        assert (ev / arts[kind]).is_file()
    assert arts["screenshot"].endswith("attempt1.png")
    assert "PluginBrowser" in json.loads((ev / arts["dom_dump"]).read_text())
    assert json.loads((ev / arts["native_responses"]).read_text())[0]["command"] == "dia.x"


def test_passing_journey_gets_last_step_screenshot_only(pytester):
    result, ev = _art_run(pytester, ART_PASS)
    result.assert_outcomes(passed=1)
    arts = _only_report(ev)["attempts"][0]["artifacts"]
    assert (ev / arts["screenshot"]).is_file()
    assert arts["dom_dump"] is None and arts["native_responses"] is None


def test_screenshot_exception_never_changes_status(pytester):
    result, ev = _art_run(pytester, ART_PASS, boom=True)
    result.assert_outcomes(passed=1)
    rep = _only_report(ev)
    assert rep["status"] == "passed"
    arts = rep["attempts"][0]["artifacts"]
    assert arts["screenshot"] is None and "capture exploded" in arts["screenshot_error"]


def test_no_live_editor_leaves_artifacts_null(pytester):
    result, ev = _run(pytester, PASS_TEST)
    arts = _only_report(ev)["attempts"][0]["artifacts"]
    assert arts == {"screenshot": None, "dom_dump": None, "native_responses": None}


def test_harness_never_compares_images():
    import re
    pat = re.compile(r"PIL|pixelmatch|imagehash|ssim|image_diff|compare_images|ImageChops|cv2", re.I)
    for f in ("editor_evidence.py", "editor_checks.py", "editor_ui.py", "editor_native.py", "plugin.py"):
        assert not pat.search((E2E_DIR / f).read_text(encoding="utf-8")), f
