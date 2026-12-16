"""OutputConsole journey (EditorAutomation F7 task 2): the pinned Output Console shows editor log lines, and a real
click on the Info filter hides them, a second click shows them again.

Native proof is output_console.get_state {loaded, pinned}: the console's entries and filters live only in the page,
so the behavioural result is asserted on data-testid DOM state (aria-pressed, oc-entry-info count), bounded waits only.
The native state does not reflect the click, so this journey is weaker than a native-asserted click. Wiring proof only.
"""
import pytest

import editor_checks
from editor_native import wait_native

pytestmark = pytest.mark.journey(plugin="outputconsole", checks=["load_and_register"], fixture="small_project")


def test_console_shows_log_lines_and_filter_toggles(editor_client, editor_ui):
    oc = editor_ui.plugin("outputconsole")
    with editor_checks.check("outputconsole_filter"):
        with editor_checks.step("native side reports the console loaded and pinned"):
            state = wait_native(editor_client, "output_console.get_state", lambda r: r.get("loaded") is True,
                                timeout=30)
            assert state["pinned"] is True
        with editor_checks.step("panel root visible and a log line is shown"):
            oc.wait_for("oc-root", timeout=30)
            oc.wait_for("oc-log", timeout=30)
            oc.wait_until(lambda: oc.count("oc-entry-info") > 0, timeout=30)
            assert oc.attr("oc-filter-info", "aria-pressed") == "true"
        with editor_checks.step("click Info filter hides info lines"):
            oc.click("oc-filter-info")
            oc.wait_until(lambda: oc.attr("oc-filter-info", "aria-pressed") == "false", timeout=10)
            oc.wait_until(lambda: oc.count("oc-entry-info") == 0, timeout=10)
        with editor_checks.step("click Info filter again shows info lines"):
            oc.click("oc-filter-info")
            oc.wait_until(lambda: oc.attr("oc-filter-info", "aria-pressed") == "true", timeout=10)
            oc.wait_until(lambda: oc.count("oc-entry-info") > 0, timeout=10)
