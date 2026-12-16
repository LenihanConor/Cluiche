"""Asset Catalogue journey (EditorAutomation F7 task 4): the pinned catalogue panel lists the fixture's records; a real
click selects one, a click on Delete plus the confirm button removes it, and native asset_catalogue.get_state shows the
record gone (and the count down by one).

The plug-in is pinned but not auto-loaded (no Unload in the Plugin Browser once loaded), so load_and_register does not
apply; the journey loads it with a real pb-load click instead. The panel
has no undo control, so this is not an edit_undo_redo journey; the delete only touches the run-folder copy of the
fixture. Selection itself is page-only (the plug-in keeps no selection), so it is asserted on DOM state. Wiring proof
only.
"""
import pytest

import editor_checks
from editor_native import wait_native

PLUGIN = "DiaAssetCatalogueEditor"
GET_STATE = "asset_catalogue.get_state"
TARGET = "json.small_settings"
ROW = f"ac-row-{TARGET}"
FIXTURE_RECORDS = 10

pytestmark = pytest.mark.journey(plugin="assetcatalogue", checks=["delete_record"], fixture="small_project")


def _ids(reply):
    return {r["id"] for r in reply["records"]}


def test_select_and_delete_a_record(editor_client, editor_ui):
    pb = editor_ui.plugin("pluginbrowser")
    ac = editor_ui.plugin("assetcatalogue")
    with editor_checks.check("delete_record"):
        with editor_checks.step("load the pinned plug-in from the plugin browser UI"):
            pb.wait_for("pb-list", timeout=30)
            pb.wait_for(f"pb-load-{PLUGIN}", timeout=30)
            pb.click(f"pb-load-{PLUGIN}")
            pb.wait_until(lambda: pb.count(f"pb-load-{PLUGIN}") == 0, timeout=30)
        with editor_checks.step("native catalogue holds the fixture's records and the panel lists them"):
            state = wait_native(editor_client, GET_STATE, lambda r: len(r["records"]) == FIXTURE_RECORDS, timeout=60)
            assert TARGET in _ids(state)
            ac.wait_for("ac-root", timeout=30)
            ac.wait_for(ROW, timeout=30)
        with editor_checks.step("click the row selects it and enables Delete"):
            ac.click(ROW)
            ac.wait_until(lambda: "selected" in (ac.attr(ROW, "class") or "").split(), timeout=10)
            ac.wait_until(lambda: ac.attr("ac-delete", "disabled") is None, timeout=10)
        with editor_checks.step("click Delete then confirm"):
            ac.click("ac-delete")
            ac.wait_for("ac-delete-confirm")
            ac.click("ac-delete-confirm")
        with editor_checks.step("native catalogue no longer has the record"):
            after = wait_native(editor_client, GET_STATE, lambda r: TARGET not in _ids(r), timeout=10)
            assert len(after["records"]) == FIXTURE_RECORDS - 1
        with editor_checks.step("row gone from the panel"):
            ac.wait_until(lambda: ac.count(ROW) == 0, timeout=10)
