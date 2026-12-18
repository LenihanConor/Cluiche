"""Home journey (EditorAutomation F7 task 2): Home is loaded at startup, so the journey unloads it from the Plugin
Browser UI (real click), then runs load_and_register to load it back and check panel, native state and commands.

The Home panel has no recent-project list or other control yet (it is static text), so the smallest real input is the
Plugin Browser Unload / Load click pair. Native proof is home.get_state {loaded: true}. Wiring proof only.
"""
import pytest

import editor_checks
from editor_native import wait_native

PLUGIN = "HomeEditorPlugin"
PANEL_DIR = "home"                                   # dia://plugins/home/index.html

pytestmark = pytest.mark.journey(plugin="home", checks=["load_and_register"], fixture="small_project")


def _loaded(client):
    return lambda r: any(p["typeId"] == PLUGIN and p["loaded"] for p in r["plugins"])


def test_unload_then_reload_home(editor_client, editor_ui):
    pb = editor_ui.plugin("pluginbrowser")
    with editor_checks.check("home_startup_state"):
        with editor_checks.step("Home is loaded at startup and answers home.get_state"):
            pb.wait_for("pb-list", timeout=30)
            wait_native(editor_client, "plugin_browser.get_available", _loaded(editor_client), timeout=30)
            state = wait_native(editor_client, "home.get_state", lambda r: r.get("loaded") is True, timeout=30)
            assert state["loaded"] is True
        with editor_checks.step("unload Home from the plugin browser UI"):
            pb.wait_for(f"pb-unload-{PLUGIN}")
            pb.click(f"pb-unload-{PLUGIN}")
            pb.wait_for(f"pb-load-{PLUGIN}")
            editor_ui.plugin(PANEL_DIR).wait_panel_gone(timeout=30)

    added = editor_checks.load_and_register(ui=editor_ui, client=editor_client, plugin_type=PLUGIN,
                                            panel_dir=PANEL_DIR, ready_testid="home-root",
                                            get_state_cmd="home.get_state")
    assert "home.get_state" in added, f"loading registered {sorted(added)}, not home.get_state"
