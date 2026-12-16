"""Blackboard inspector against a live game (DiaInspectorDataContract F3 AC5/AC6).

The `live_game` fixture starts CluicheTest on ArenaTestStage and connects the editor to it. Arena registers its
global board with the SimPU BlackboardInspectorModule, which publishes `blackboard.state` over the InspectorPublish
stream. The journey loads the inspector through the Plugin Browser UI and asserts its native get_state holds the board.

Arena resolves after a 900-frame budget and then returns to Boot (45 frames later in automation), so the assertions
run as soon as the inspector is connected and do not wait on anything else.
"""
import pytest

import editor_checks
from editor_native import wait_native

PLUGIN = "DiaBlackboardInspector"
PREFIX = "blackboard_inspector"
BOARD_LABEL = "Arena global"
ARENA_KEYS = {"wave_num", "total_kills", "wave1_cleared", "wave2_cleared", "powerup_collected"}

pytestmark = pytest.mark.journey(plugin="blackboardinspector", checks=["load_and_register"],
                                 game="cluichetest/ArenaTestStage")


def _topic_count(state, name):
    return state.get("topics", {}).get(name, {}).get("count", 0)


def test_inspector_shows_the_arena_board(editor_client, editor_ui, live_game):
    with editor_checks.check("live_blackboard"):
        pb = editor_ui.plugin("pluginbrowser")
        with editor_checks.step("load the inspector from the plugin browser UI"):
            pb.wait_for("pb-list", timeout=30)
            pb.wait_for(f"pb-load-{PLUGIN}")
            pb.click(f"pb-load-{PLUGIN}")
            pb.wait_for(f"pb-unload-{PLUGIN}")
            wait_native(editor_client, "plugin_browser.get_available",
                        lambda r: any(p["typeId"] == PLUGIN and p["loaded"] for p in r["plugins"]), timeout=30)

        with editor_checks.step("inspector connected with a blackboard.state payload"):
            state = wait_native(
                editor_client, f"{PREFIX}.get_state",
                lambda r: r.get("connected") is True and _topic_count(r, "blackboard.state") >= 1, timeout=30)

        with editor_checks.step("blackboard.state lists the Arena board with its keys"):
            payload = state["topics"]["blackboard.state"]["payload"]
            boards = payload.get("boards", []) if isinstance(payload, dict) else []
            arena = [b for b in boards if b.get("label") == BOARD_LABEL]
            if not arena:
                editor_checks.fail(f"no board labelled {BOARD_LABEL!r}; boards: {[b.get('label') for b in boards]}")
            keys = {s.get("key") for s in arena[0].get("slots", [])}
            missing = ARENA_KEYS - keys
            if missing:
                editor_checks.fail(f"Arena board is missing keys {sorted(missing)}; has {sorted(k for k in keys if k)}")
