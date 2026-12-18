"""Editor command gateway smoke (editor-command-gateway.md): AC1, AC2, AC3, AC4, AC5, AC6, AC8, AC9, AC10 (disconnect).

Launches the real editor through `dia launch cluicheeditor --automation ...` and drives it with the unchanged DiaClient.
Build and deploy first: `dia pipeline --target cluicheeditor`. Config: EDITOR_E2E_CONFIG (default Debug).
The 2 s heartbeat timeout of AC10 is covered by the EditorAutomation GoogleTests (no way to set it from the command line).
"""
import json
import os
import socket
import subprocess
import time

import pytest

from client import AutomationError, DiaClient
from editor_process import EditorProcess

CONFIG = os.environ.get("EDITOR_E2E_CONFIG", "Debug")
PLUGIN = "DiaEntityTemplateEditor"          # registers its own actions; loads and unloads cleanly


@pytest.fixture
def gateway(editors):
    ed = editors(config=CONFIG).start()
    ed.wait_ready()
    client = DiaClient(port=ed.gateway_port)
    client.connect(timeout=3.0)
    yield ed, client
    client.disconnect()
    ed.quit()


def _commands(client):
    return set(client.send_command("list_commands", {}, timeout=10)["api_commands"])


def test_no_gateway_socket_without_automation(editors):
    """AC1: without --automation nothing listens on the default gateway port."""
    with socket.socket() as probe:
        if probe.connect_ex(("127.0.0.1", 9003)) == 0:
            pytest.skip("port 9003 is in use by something else")
    ed = editors(config=CONFIG, automation=False).start()
    time.sleep(10.0)                          # let the editor finish starting
    assert ed.proc.poll() is None, "editor exited"
    with socket.socket() as probe:
        probe.settimeout(2.0)
        assert probe.connect_ex(("127.0.0.1", 9003)) != 0


def test_handshake_reports_cluiche_editor(editors):
    """AC2: handshake completes and GAME_INFO names CluicheEditor."""
    from websockets.sync.client import connect
    ed = editors(config=CONFIG).start()
    ed.wait_ready()
    seen = []
    with connect(f"ws://127.0.0.1:{ed.gateway_port}") as ws:
        for _ in range(6):
            try:
                seen.append(ws.recv(timeout=3.0))
            except TimeoutError:
                break
    assert any("GAME_INFO" in m and "CluicheEditor" in m for m in seen), seen
    ed.quit()


def test_state_queries_return_data(gateway):
    """AC3: project.get_state and plugin_browser.get_available answer through send_command."""
    _, client = gateway
    state = client.send_command("project.get_state", {})
    assert {"name", "diagamePath", "source"} <= set(state)
    plugins = client.send_command("plugin_browser.get_available", {})["plugins"]
    assert any(p["typeId"] == PLUGIN for p in plugins)


def test_plugin_load_unload_reload_over_the_gateway(gateway):
    """AC4, AC5: load adds callable actions at once; unload removes them; reload works."""
    _, client = gateway
    before = _commands(client)
    client.send_command("plugin_browser.load", {"typeId": PLUGIN})
    added = _commands(client) - before
    assert added, "loading the plug-in announced no actions"
    action = sorted(added)[0]
    with pytest.raises(AutomationError) as ei:                 # reaches the handler (it fails without a project)
        client.send_command(action, {}, timeout=10)
    assert "Unknown command" not in str(ei.value)

    client.send_command("plugin_browser.unload", {"typeId": PLUGIN})
    assert not (added & _commands(client))
    with pytest.raises(AutomationError, match="Unknown command"):
        client.send_command(action, {}, timeout=10)

    client.send_command("plugin_browser.load", {"typeId": PLUGIN})   # no "already registered"
    assert added <= _commands(client)


def test_list_commands_has_category_and_effect(gateway):
    """AC6 (category and effect)."""
    _, client = gateway
    details = {d["name"]: d for d in client.send_command("list_commands", {}, timeout=10)["command_details"]}
    assert details["plugin_browser.load"]["category"] == "plugin_browser"
    assert details["plugin_browser.load"]["effect"] == "control"
    assert details["project.get_state"]["effect"] == "observe"
    editor_actions = [d for n, d in details.items() if n.startswith(("project.", "plugin_browser.", "game_switch."))]
    assert editor_actions and all(d.get("category") and d.get("effect") for d in editor_actions)


def test_list_commands_has_params(gateway):
    _, client = gateway
    details = {d["name"]: d for d in client.send_command("list_commands", {}, timeout=10)["command_details"]}
    assert [p["name"] for p in details["plugin_browser.load"]["params"]] == ["typeId"]


def test_unknown_and_failing_actions_answer_with_an_error_not_a_hang(gateway):
    """AC8."""
    _, client = gateway
    t0 = time.time()
    with pytest.raises(AutomationError, match="Unknown command"):
        client.send_command("no.such_action", {}, timeout=10)
    with pytest.raises(AutomationError) as ei:
        client.send_command("plugin_browser.load", {"typeId": "NoSuchPlugin"}, timeout=10)
    assert str(ei.value) != "handler failed" and str(ei.value)       # the action's own reason reaches the client
    assert time.time() - t0 < 10


def test_quit_command_shuts_the_editor_down_cleanly(editors):
    """AC9."""
    ed = editors(config=CONFIG).start()
    ed.wait_ready()
    client = DiaClient(port=ed.gateway_port)
    client.connect(timeout=3.0)
    client.quit()
    assert ed.proc.wait(timeout=30) == 0


def test_client_disconnect_shuts_the_editor_down(editors):
    """AC10 (connection loss)."""
    ed = editors(config=CONFIG).start()
    ed.wait_ready()
    client = DiaClient(port=ed.gateway_port)
    client.connect(timeout=3.0)
    client.disconnect()
    assert ed.proc.wait(timeout=25) == 0
