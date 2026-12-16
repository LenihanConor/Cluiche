"""Entity Template Editor journey (EditorAutomation F7 task 4): load the plug-in through the Plugin Browser UI
(load_and_register), reload it, then click the fixture's one entity template in the list and assert the selection in
the UI (aria-selected) and in native state (entity_template_editor.get_state.loaded_path, set when the panel loads the
blueprint through entity_template_editor.load).

The list comes from the Asset Catalogue plug-in (diaentitytemplate.small_hero in the fixture), which is pinned but not
auto-loaded: the journey loads it first with a real pb-load click. Wiring proof only.
"""
import pytest

import editor_checks
from editor_native import wait_native

PLUGIN = "DiaEntityTemplateEditor"
PANEL_DIR = "EntityTemplateEditor"                # dia://plugins/<dir>/index.html (GetUIPath)
CATALOGUE = "DiaAssetCatalogueEditor"
GET_STATE = "entity_template_editor.get_state"
ITEM = "et-item-diaentitytemplate.small_hero"
SOURCE_PATH = "content/small_hero.diaentitytemplate"

pytestmark = pytest.mark.journey(plugin="entitytemplate", checks=["load_and_register", "selection"],
                                 fixture="small_project")


def test_load_then_select_a_template(editor_client, editor_ui):
    pb = editor_ui.plugin("pluginbrowser")
    with editor_checks.step("load the Asset Catalogue (the list's data source) from the plugin browser UI"):
        pb.wait_for("pb-list", timeout=30)
        pb.wait_for(f"pb-load-{CATALOGUE}", timeout=30)
        pb.click(f"pb-load-{CATALOGUE}")
        wait_native(editor_client, "asset_catalogue.get_state", lambda r: len(r["records"]) > 0, timeout=60)

    added = editor_checks.load_and_register(ui=editor_ui, client=editor_client, plugin_type=PLUGIN,
                                            panel_dir=PANEL_DIR, ready_testid="et-root", get_state_cmd=GET_STATE)
    assert GET_STATE in added, f"loading registered {sorted(added)}, not {GET_STATE}"

    with editor_checks.step("load the plug-in again from the plugin browser UI"):
        pb.wait_for(f"pb-load-{PLUGIN}")
        pb.click(f"pb-load-{PLUGIN}")
        pb.wait_for(f"pb-unload-{PLUGIN}")

    et = editor_ui.plugin(PANEL_DIR)
    with editor_checks.step("panel lists the fixture template and nothing is loaded natively yet"):
        et.wait_for("et-root", timeout=30)
        et.wait_for(ITEM, timeout=30)
        state = wait_native(editor_client, GET_STATE, lambda r: r["project_valid"], timeout=30)
        assert state["loaded_path"] == ""

    editor_checks.selection(plugin=et, client=editor_client, item_testid=ITEM, get_state_cmd=GET_STATE,
                            native_selected=lambda r: r["loaded_path"] == SOURCE_PATH)
