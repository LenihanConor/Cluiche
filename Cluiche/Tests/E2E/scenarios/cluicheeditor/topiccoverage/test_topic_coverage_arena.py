"""Inspector topic coverage on ArenaTestStage (DiaInspectorDataContract Feature 5).

Loads every live inspector, then compares the topics they subscribe to with the game's `debug.topics`. Known gaps
live in inspector_topic_gaps.json (reason + owner each); anything else fails.
"""
import pytest

import editor_checks

pytestmark = [
    pytest.mark.journey(plugin="topiccoverage", checks=["topic_coverage"], game="cluichetest/ArenaTestStage"),
    pytest.mark.allow_log_errors,
]


def test_every_inspector_topic_has_a_publisher(request, editor_client, editor_ui, live_game):
    editor_checks.topic_coverage(
        stage="ArenaTestStage", ui=editor_ui, client=editor_client, game_client=live_game.game_client,
        log_errors=editor_checks.editor_log_errors(request.config, request.config._dia_plan))
