"""AC7: editor fixtures report inconclusive (skipped, reason 'inconclusive: ...', editor output attached) when the
editor never becomes ready, reports DIA_FAILED, exits early, or dies mid-journey. Uses a stub EditorProcess."""
import os
import sys
from pathlib import Path

import pytest

pytest_plugins = ["pytester"]
E2E_DIR = Path(__file__).resolve().parents[2]

CONFTEST = '''
import sys, types
sys.path.insert(0, {e2e!r})
import plugin
from plugin import *
from plugin import editor_app, editor_client, editor_ui, pytest_runtest_makereport

MODE = {mode!r}

class _Proc:
    def __init__(self, rc): self.returncode = rc; self.pid = 0
    def poll(self): return self.returncode
    def wait(self, timeout=None): return self.returncode

class FakeEditor:
    def __init__(self, workdir=None, output_path=None, **kw):
        self.workdir, self.output_path = workdir, output_path
        self.gateway_port = 1; self.devtools_port = 1
        self.proc = types.SimpleNamespace(returncode=None, poll=lambda: None, pid=0)
    def start(self):
        open(self.output_path, "w").write("EDITOR-OUTPUT-MARKER boot log\\n")
    def wait_line(self, timeout=0):
        if MODE == "timeout": raise AssertionError("no readiness line within %ss" % timeout)
        if MODE == "failed": return 'DIA_FAILED {{"reason":"boom"}}'
        if MODE == "early":
            self.proc = _Proc(3)
            raise AssertionError("editor exited (code 3) without a readiness line")
        return 'DIA_READY {{}}'
    def quit(self, timeout=0): pass
    def cleanup(self): pass

def pytest_runtest_logreport(report):
    for name, text in report.sections:
        print("SECTION[%s] %s" % (name, text.replace("\\n", " | ")))

plugin.EditorProcess = FakeEditor
plugin._editor_run_dir = lambda config: __import__("pathlib").Path({out!r})
'''

TEST = '''
def test_journey(editor_app):
    raise AssertionError("must not run")
'''


@pytest.mark.parametrize("mode,needle", [
    ("timeout", "no readiness line"),
    ("failed", "DIA_FAILED"),
    ("early", "exited (code 3)"),
])
def test_not_ready_is_inconclusive(pytester, monkeypatch, mode, needle):
    out = pytester.path / "run"
    out.mkdir()
    pytester.makeconftest(CONFTEST.format(e2e=str(E2E_DIR), mode=mode, out=str(out)))
    pytester.makepyfile(test_x=TEST)
    result = pytester.runpytest_subprocess("-rs", "-s", "-p", "no:cacheprovider")
    result.assert_outcomes(skipped=1)
    result.stdout.fnmatch_lines([f"*inconclusive: editor not ready*{needle}*"])
    result.stdout.fnmatch_lines(["*SECTION[[]Editor output[]]*EDITOR-OUTPUT-MARKER*"])


def test_mid_journey_death_is_inconclusive(pytester):
    out = pytester.path / "run"
    out.mkdir()
    pytester.makeconftest(CONFTEST.format(e2e=str(E2E_DIR), mode="ready", out=str(out)))
    pytester.makepyfile(test_x='''
def test_journey(editor_app):
    class P:
        returncode = 0xC0000005
        def poll(self): return self.returncode
        def wait(self, timeout=None): return self.returncode
    editor_app.proc = P()
    raise RuntimeError("socket closed")
''')
    result = pytester.runpytest_subprocess("-rs", "-s", "-p", "no:cacheprovider")
    result.assert_outcomes(skipped=1)
    result.stdout.fnmatch_lines(["*SECTION[[]Editor output[]]*EDITOR-OUTPUT-MARKER*"])
    result.stdout.fnmatch_lines(["SKIPPED*inconclusive: editor process exited mid-journey*"])


def test_live_editor_real_failure_stays_failure(pytester):
    out = pytester.path / "run"
    out.mkdir()
    pytester.makeconftest(CONFTEST.format(e2e=str(E2E_DIR), mode="ready", out=str(out)))
    pytester.makepyfile(test_x='''
def test_journey(editor_app):
    assert False, "real product failure"
''')
    result = pytester.runpytest_subprocess("-rs", "-s", "-p", "no:cacheprovider")
    result.assert_outcomes(failed=1)
