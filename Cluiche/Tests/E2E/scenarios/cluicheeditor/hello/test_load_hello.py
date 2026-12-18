"""Hello journey (EditorAutomation F7 task 2): load the Hello plug-in through the Plugin Browser UI.

Hello's panel is a static greeting with no interactive control, so the smallest real input is the Plugin Browser's
Load / Unload click pair (load_and_register). The check confirms the panel root is visible and that the plug-in's
native hello.get_state answers {loaded: true}. Wiring proof only.
"""
import pytest

import editor_checks
from editor_native import wait_native

PLUGIN = "HelloEditorPlugin"
PANEL_DIR = "hello"                                  # dia://plugins/hello/index.html

pytestmark = pytest.mark.journey(plugin="hello", checks=["load_and_register"], fixture="small_project")


def test_load_hello_from_the_browser(editor_client, editor_ui):
    added = editor_checks.load_and_register(ui=editor_ui, client=editor_client, plugin_type=PLUGIN,
                                            panel_dir=PANEL_DIR, ready_testid="hello-root",
                                            get_state_cmd="hello.get_state")
    assert "hello.get_state" in added, f"loading registered {sorted(added)}, not hello.get_state"
