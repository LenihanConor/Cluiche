"""Asset Runtime inspector against a live game (EditorAutomation F7 task 6). WEAKER than the data-driven inspectors.

The `live_game` fixture starts CluicheTest on DummyStage and connects the editor to it. The inspector gets its data
by polling the game command `asset-runtime-get-all-states` (it subscribes to no state topics, so native `get_state`
only reports `connected`). No game code registers the AssetRuntime debug commands (only unit tests call
RegisterAssetRuntimeDebugCommands), so the table is always empty against a real game and no asset row can be asserted;
AssetRuntimeTestStage also returns to Boot within seconds. The journey therefore proves wiring only: load through the
Plugin Browser UI (or find it restored), native `connected`, the connected panel (overlay gone, table shown), and one
real click on the Transition Log tab asserted on the DOM (`aria-selected` and the `tab-log` content; tab state is
UI-only).
"""
import pytest

import editor_checks
from editor_native import wait_native

PLUGIN = "DiaAssetRuntimeInspector"
PANEL_DIR = "assetruntimeinspector"               # dia://plugins/assetruntimeinspector/dist/index.html
GET_STATE = "asset_runtime_inspector.get_state"

pytestmark = pytest.mark.journey(plugin="assetruntimeinspector", checks=["load_and_register"],
                                 game="cluichetest/DummyStage")


def test_inspector_connects_and_switches_tab(editor_client, editor_ui, live_game):
    with editor_checks.check("live_assetruntime"):
        pb = editor_ui.plugin("pluginbrowser")

        def loaded():
            r = wait_native(editor_client, "plugin_browser.get_available", lambda r: True, timeout=30)
            return any(p["typeId"] == PLUGIN and p["loaded"] for p in r["plugins"])

        with editor_checks.step("load the inspector from the plugin browser UI (or find it already loaded)"):
            pb.wait_for("pb-list", timeout=30)
            pb.wait_for(f"pb-row-{PLUGIN}")
            # The editor restores the previous session's plug-ins, so the row shows Load or neither button.
            if not loaded():
                pb.click(f"pb-load-{PLUGIN}")      # once loaded the row shows no Unload (the plug-in is pinned)
            wait_native(editor_client, "plugin_browser.get_available",
                        lambda r: any(p["typeId"] == PLUGIN and p["loaded"] for p in r["plugins"]), timeout=30)

        with editor_checks.step("native state reports connected"):
            wait_native(editor_client, GET_STATE, lambda r: r.get("connected") is True, timeout=30)

        ar = editor_ui.plugin(PANEL_DIR, index="dist/index.html")
        with editor_checks.step("panel connected (overlay gone) and the asset table is showing"):
            ar.wait_for("ar-root", timeout=30)
            ar.wait_for("ar-tab-log", timeout=30)
            ar.wait_until(lambda: ar.count("disconnect-overlay") == 0, timeout=30)   # overlay is gone once connected
            ar.wait_for("asset-state-table", timeout=30)
            ar.wait_for("asset-count", timeout=30)

        with editor_checks.step("click the Transition Log tab: it becomes selected and shows its content"):
            if ar.attr("ar-tab-table", "aria-selected") != "true":
                editor_checks.fail("Asset State Table tab not selected before the click")
            ar.click("ar-tab-log")
            ar.wait_until(lambda: ar.attr("ar-tab-log", "aria-selected") == "true", timeout=10)
            ar.wait_for("tab-log", timeout=10)
            if ar.attr("ar-tab-table", "aria-selected") != "false":
                editor_checks.fail("table tab still selected after switching to the log")
