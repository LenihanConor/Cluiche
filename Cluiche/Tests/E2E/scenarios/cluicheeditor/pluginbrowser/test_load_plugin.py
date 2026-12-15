"""Plugin Browser journey (editor-journey-runner AC2, journey-checks-and-evidence AC1): load then unload a plug-in
through the Plugin Browser UI using the standard load_and_register check.

Real mouse input drives the UI; the check confirms native state (get_available, the plug-in's registered actions).
Plug-in under test: DiaEntityTemplateEditor (loads and unloads cleanly, registers its own actions, not pinned).
"""
import pytest

import editor_checks

PLUGIN = "DiaEntityTemplateEditor"
PANEL_DIR = "EntityTemplateEditor"                 # dia://plugins/<dir>/index.html (GetUIPath)

pytestmark = pytest.mark.journey(plugin="pluginbrowser", checks=["load_and_register"])


def test_load_then_unload_plugin_from_the_browser(editor_client, editor_ui):
    added = editor_checks.load_and_register(ui=editor_ui, client=editor_client, plugin_type=PLUGIN,
                                            panel_dir=PANEL_DIR, ready_testid="app-root")
    assert added, "loading registered no actions"
