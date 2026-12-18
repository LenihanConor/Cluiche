"""Pipeline Editor journey (EditorAutomation F7 task 3): the Pipeline Editor is pinned (the Plugin Browser offers Load
but never Unload), so the standard load_and_register check, which ends by unloading, does not apply. The journey loads
it with a real Plugin Browser click, checks it registered pipeline.get_state, then clicks the Force checkbox and
asserts it toggles (aria-checked) and back.

The click is deliberately safe: it never presses Build or Launch, and native pipeline.get_state must still report no
build running afterwards. The checkbox state lives only in the page, so this click is weaker than a
native-asserted click. Wiring proof only.
"""
import pytest

import editor_checks
from editor_native import wait_native

PLUGIN = "DiaPipelineEditor"
PANEL_DIR = "diapipelineeditor"                      # dia://plugins/diapipelineeditor/index.html
GET_STATE = "pipeline.get_state"

pytestmark = pytest.mark.journey(plugin="pipeline", checks=["load_and_register"], fixture="small_project")


def test_force_checkbox_toggles_without_starting_a_build(editor_client, editor_ui):
    pl = editor_ui.plugin(PANEL_DIR)
    with editor_checks.check("pipeline_force_toggle"):
        with editor_checks.step("load the pinned plug-in from the plugin browser UI"):
            pb = editor_ui.plugin("pluginbrowser")
            pb.wait_for("pb-list", timeout=30)
            pb.wait_for(f"pb-load-{PLUGIN}", timeout=30)
            pb.click(f"pb-load-{PLUGIN}")
        with editor_checks.step("plug-in is loaded and pinned and answers pipeline.get_state"):
            state = wait_native(editor_client, GET_STATE, lambda r: r.get("loaded") is True, timeout=30)
            assert state["build_running"] is False
            plugins = wait_native(editor_client, "plugin_browser.get_available",
                                  lambda r: any(p["typeId"] == PLUGIN and p["loaded"] and p["pinned"]
                                                for p in r["plugins"]), timeout=30)
            assert plugins
        with editor_checks.step("panel visible, Force unchecked"):
            pl.wait_for("pl-root", timeout=30)
            pl.wait_for("pl-force", timeout=30)
            assert pl.attr("pl-force", "aria-checked") == "false"
        with editor_checks.step("click Force checks it"):
            pl.click("pl-force")
            pl.wait_until(lambda: pl.attr("pl-force", "aria-checked") == "true", timeout=10)
        with editor_checks.step("click Force again unchecks it"):
            pl.click("pl-force")
            pl.wait_until(lambda: pl.attr("pl-force", "aria-checked") == "false", timeout=10)
        with editor_checks.step("no build was started"):
            assert wait_native(editor_client, GET_STATE, lambda r: True)["build_running"] is False
