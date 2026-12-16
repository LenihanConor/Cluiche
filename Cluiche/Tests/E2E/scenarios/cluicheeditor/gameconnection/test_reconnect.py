"""Game connection disconnect and reconnect through the toolbar (EditorAutomation F7 task 6).

GameConnectionEditorPlugin has no panel of its own: its UI is the connection control in the editor's toolbar
(ConnectionButton). The `live_game` fixture connects the editor to a CluicheTest on DummyStage (any stage works: the
journey exercises the connection, not stage data). The `reconnect` check then drives both legs with real clicks on
the toolbar control (gc-toggle -> gc-disconnect, gc-toggle -> gc-connect) and asserts every leg on native
`game_connection.get_state`. No backend action is called to change the connection.
"""
import pytest

import editor_checks

pytestmark = pytest.mark.journey(plugin="gameconnection", checks=["reconnect"], game="cluichetest/DummyStage")

CONNECTION_CMD = "game_connection.get_state"


def _click_through_toolbar(shell, leaf_testid):
    shell.wait_for("gc-root", timeout=30)
    shell.click("gc-toggle")                       # open the dropdown
    shell.click(leaf_testid)                       # its own wait_for covers the dropdown render


def _disconnect(shell):
    _click_through_toolbar(shell, "gc-disconnect")


def _connect(shell):
    _click_through_toolbar(shell, "gc-connect")


def test_toolbar_disconnect_then_reconnect(editor_client, editor_ui, live_game):
    editor_checks.reconnect(plugin=editor_ui.shell(), client=editor_client, connect=_connect, disconnect=_disconnect,
                            connection_cmd=CONNECTION_CMD, is_connected=lambda r: r.get("state") == "connected")
