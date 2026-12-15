"""First editor journey (editor-journey-runner, AC2): load then unload a plug-in through the Plugin Browser UI.

Real mouse input drives the UI; wait_native confirms the native side (get_available, the plug-in's actions).
Plug-in under test: DiaEntityTemplateEditor (loads and unloads cleanly, registers its own actions, not pinned).
"""
import pytest

from client import AutomationError
from editor_native import wait_native

PLUGIN = "DiaEntityTemplateEditor"
PANEL_DIR = "EntityTemplateEditor"                 # dia://plugins/<dir>/index.html (GetUIPath)


def _entry(client):
    plugins = client.send_command("plugin_browser.get_available", {})["plugins"]
    return next((p for p in plugins if p["typeId"] == PLUGIN), None)


def _commands(client):
    return set(client.send_command("list_commands", {}, timeout=10)["api_commands"])


def _is_loaded(client):
    e = _entry(client)
    return bool(e and e["loaded"])


def test_load_then_unload_plugin_from_the_browser(editor_client, editor_ui):
    pb = editor_ui.plugin("pluginbrowser")
    pb.wait_for("pb-list", timeout=30)

    entry = _entry(editor_client)
    assert entry is not None, f"{PLUGIN} not offered by plugin_browser.get_available"
    assert not entry["loaded"] and not entry.get("pinned"), entry
    before = _commands(editor_client)

    # Load through the UI.
    pb.wait_for(f"pb-load-{PLUGIN}")
    pb.click(f"pb-load-{PLUGIN}")
    pb.wait_for(f"pb-unload-{PLUGIN}")                       # row flipped: Load gone, Unload present
    pb.wait_until(lambda: pb.count(f"pb-load-{PLUGIN}") == 0)
    pb.click(f"pb-row-{PLUGIN}")
    pb.wait_until(lambda: pb.text("pb-detail-badge") == "Loaded")

    # The plug-in's own panel appears in the dock and its UI actually loaded (dia://plugins/EntityTemplateEditor/).
    panel = editor_ui.plugin(PANEL_DIR)
    panel.wait_panel(timeout=30)
    panel.wait_for("app-root", timeout=30)

    wait_native(editor_client, "plugin_browser.get_available",
                lambda r: any(p["typeId"] == PLUGIN and p["loaded"] for p in r["plugins"]))
    added = wait_native(editor_client, "list_commands",
                        lambda r: set(r["api_commands"]) - before,
                        )["api_commands"]
    added = sorted(set(added) - before)
    action = added[0]
    with pytest.raises(AutomationError) as ei:               # reaches the handler (fails without a project)
        editor_client.send_command(action, {}, timeout=10)
    assert "Unknown command" not in str(ei.value)

    # Unload through the UI.
    pb.click(f"pb-unload-{PLUGIN}")
    pb.wait_for(f"pb-load-{PLUGIN}")
    wait_native(editor_client, "plugin_browser.get_available",
                lambda r: any(p["typeId"] == PLUGIN and not p["loaded"] for p in r["plugins"]))
    wait_native(editor_client, "list_commands", lambda r: action not in r["api_commands"])
    panel.wait_panel_gone(timeout=30)
    with pytest.raises(AutomationError, match="Unknown command"):
        editor_client.send_command(action, {}, timeout=10)
