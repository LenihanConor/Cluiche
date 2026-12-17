"""Python Console journey (EditorAutomation F7 task 3): load the plug-in through the Plugin Browser UI
(load_and_register), reload it, type the fixed statement `print(1+1)` into the input, click Run, and assert the output `2`
in the console (pc-line-stdout) and that native python_console.get_state counted exactly one execution that exited 0.

Only the fixed statement is ever run, never arbitrary code. Wiring proof only.
"""
import pytest

import editor_checks
from editor_native import wait_native

PLUGIN = "DiaPythonConsole"
PANEL_DIR = "pythonconsole"                          # dia://plugins/pythonconsole/index.html
GET_STATE = "python_console.get_state"
EXPRESSION = "print(1+1)"

pytestmark = pytest.mark.journey(plugin="pythonconsole", checks=["load_and_register"], fixture="small_project")


def test_load_then_run_one_plus_one(editor_client, editor_ui):
    added = editor_checks.load_and_register(ui=editor_ui, client=editor_client, plugin_type=PLUGIN,
                                            panel_dir=PANEL_DIR, ready_testid="pc-root", get_state_cmd=GET_STATE)
    assert GET_STATE in added, f"loading registered {sorted(added)}, not {GET_STATE}"

    pb = editor_ui.plugin("pluginbrowser")
    with editor_checks.check("python_console_run"):
        with editor_checks.step("load the plug-in again from the plugin browser UI"):
            pb.wait_for(f"pb-load-{PLUGIN}")
            pb.click(f"pb-load-{PLUGIN}")
            pb.wait_for(f"pb-unload-{PLUGIN}")

        pc = editor_ui.plugin(PANEL_DIR)
        with editor_checks.step("interpreter is initialised and nothing has run yet"):
            pc.wait_for("pc-root", timeout=30)
            before = wait_native(editor_client, GET_STATE, lambda r: r["python_initialized"] is True, timeout=60)
        with editor_checks.step("type the expression and click Run"):
            pc.fill("pc-input", EXPRESSION)
            pc.wait_for("pc-run")
            pc.wait_until(lambda: pc.attr("pc-run", "disabled") is None, timeout=10)
            pc.click("pc-run")
        with editor_checks.step("console shows the echo and the output 2"):
            pc.wait_for("pc-line-echo", timeout=30)
            pc.wait_for("pc-line-stdout", timeout=30)
            assert (pc.text("pc-line-echo") or "").strip() == f">>> {EXPRESSION}"
            assert (pc.text("pc-line-stdout") or "").strip() == "2"
        with editor_checks.step("native state counted one successful execution"):
            after = wait_native(editor_client, GET_STATE,
                                lambda r: r["execute_count"] == before["execute_count"] + 1, timeout=10)
            assert after["last_exit_code"] == 0
