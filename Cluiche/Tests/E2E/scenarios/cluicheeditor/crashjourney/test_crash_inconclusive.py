"""AC7 against a REAL editor crash. An inner pytest session launches a real CluicheEditor, the journey kills the
editor tree and then makes an editor_ui / editor_client call that fails. The fixtures must report that as skipped
'inconclusive: ...' with an 'Editor output' section, quickly (no hang). This outer test asserts that, so it passes
when the inner outcome is a skip.

Run with: dia test e2e --suite cluicheeditor/crash   (needs a built CluicheEditor; not in the default suite)
"""
import time
from pathlib import Path

import pytest

pytest_plugins = ["pytester"]
E2E_DIR = Path(__file__).resolve().parents[3]
MAX_SECONDS = 150          # editor start (<=60 s ready) + death detection; a hang would blow well past this

CONFTEST = '''
import sys
sys.path.insert(0, {e2e!r})
from plugin import editor_app, editor_client, editor_ui, pytest_runtest_makereport

def pytest_runtest_logreport(report):
    for name, text in report.sections:
        print("SECTION[%s] %s" % (name, text.replace("\\n", " | ")))
'''

KILL = '''
import subprocess

def _crash(ed):
    subprocess.run(["taskkill", "/PID", str(ed.proc.pid), "/T", "/F"],
                   stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    ed.proc.wait(timeout=30)
'''

JOURNEYS = {
    "ui": KILL + '''
def test_journey(editor_app, editor_ui):
    _crash(editor_app)
    editor_ui.plugin("pluginbrowser").wait_panel(timeout=5)
''',
    "client": KILL + '''
def test_journey(editor_app, editor_client):
    _crash(editor_app)
    editor_client.send_command("list_commands", {}, timeout=10)
''',
}


@pytest.mark.allow_log_errors        # the inner editors are killed on purpose; their session logs are not under test
@pytest.mark.parametrize("journey", ["ui", "client"])
def test_real_editor_crash_is_inconclusive(pytester, journey):
    pytester.makeconftest(CONFTEST.format(e2e=str(E2E_DIR)))
    pytester.makepyfile(test_crash=JOURNEYS[journey])
    t0 = time.monotonic()
    result = pytester.runpytest_subprocess("-rs", "-s", "-p", "no:cacheprovider")
    elapsed = time.monotonic() - t0
    result.assert_outcomes(skipped=1)
    result.stdout.fnmatch_lines(["SKIPPED*inconclusive: *"])
    result.stdout.fnmatch_lines(["*SECTION[[]Editor output[]]*"])
    assert elapsed < MAX_SECONDS, f"inner session took {elapsed:.0f}s"
