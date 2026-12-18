"""ApplicationFlow inspector against a live game (live-game-inspector-fixture AC4/AC5).

The `live_game` fixture starts CluicheTest on DummyStage (short, stable module set) and connects the editor to it.
The journey loads the inspector through the Plugin Browser UI (load_and_register unloads again, so its steps are
repeated here without the unload) and asserts the inspector's native get_state holds the game's live data.
"""
import pytest

import editor_checks
from editor_native import wait_native

PLUGIN = "DiaApplicationFlowInspector"
PREFIX = "app_flow_inspector"
STAGE_MODULE = "DummyLevelModule"                  # declared by DummyStage's .diaapp (SimPU)

pytestmark = pytest.mark.journey(plugin="applicationflowinspector", checks=["load_and_register"],
                                 game="cluichetest/DummyStage")


def _topic_count(state, name):
    return state.get("topics", {}).get(name, {}).get("count", 0)


def test_inspector_receives_live_application_state(editor_client, editor_ui, live_game):
    with editor_checks.check("live_applicationflow"):
        pb = editor_ui.plugin("pluginbrowser")
        with editor_checks.step("load the inspector from the plugin browser UI"):
            pb.wait_for("pb-list", timeout=30)
            pb.wait_for(f"pb-load-{PLUGIN}")
            pb.click(f"pb-load-{PLUGIN}")
            pb.wait_for(f"pb-unload-{PLUGIN}")
            wait_native(editor_client, "plugin_browser.get_available",
                        lambda r: any(p["typeId"] == PLUGIN and p["loaded"] for p in r["plugins"]), timeout=30)

        with editor_checks.step("inspector connected with app.modules, app.streams and app.state"):
            state = wait_native(
                editor_client, f"{PREFIX}.get_state",
                lambda r: r.get("connected") is True and _topic_count(r, "app.modules") >= 1
                and _topic_count(r, "app.streams") >= 1 and _topic_count(r, "app.state") >= 1, timeout=30)

        with editor_checks.step("app.state carries the current stage"):
            payload = state["topics"]["app.state"]["payload"]
            editor_checks.fail(f"app.state payload has no stage: {payload}") \
                if not (isinstance(payload, dict) and payload.get("stage")) else None

        with editor_checks.step("app.modules names a module of the declared stage"):
            payload = state["topics"]["app.modules"]["payload"]
            modules = payload.get("modules", payload) if isinstance(payload, dict) else payload
            names = {m.get("moduleId") for m in modules}
            editor_checks.fail(f"{STAGE_MODULE} not in app.modules {sorted(n for n in names if n)}") \
                if STAGE_MODULE not in names else None
