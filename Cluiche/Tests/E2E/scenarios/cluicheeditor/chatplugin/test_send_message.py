"""Chat journey (EditorAutomation F7 task 7): load the plug-in through the Plugin Browser UI (load_and_register),
load it again, type a message into the chat input, click Send, and assert the fake provider's reply in the DOM
(chat-message-assistant) and native chat.get_state (fake backend, available, two more messages, last role assistant).

The editor is started with DIA_CHAT_BACKEND=fake (journey marker env=): dia_chat selects the offline FakeBackend, which
streams `echo: <message>`, never probes a real backend and never reads or writes saved chat settings or history. No
network and no API key are needed. Wiring proof only.
"""
import pytest

import editor_checks
from editor_native import wait_native

PLUGIN = "DiaChatPlugin"
PANEL_DIR = "diachat"                                # dia://plugins/diachat/index.html
GET_STATE = "chat.get_state"
MESSAGE = "hello from the smoke journey"

pytestmark = pytest.mark.journey(plugin="chat", checks=["load_and_register"], fixture="small_project",
                                 env={"DIA_CHAT_BACKEND": "fake"})


def test_load_then_send_a_message(editor_client, editor_ui):
    added = editor_checks.load_and_register(ui=editor_ui, client=editor_client, plugin_type=PLUGIN,
                                            panel_dir=PANEL_DIR, ready_testid="chat-root", get_state_cmd=GET_STATE)
    assert GET_STATE in added, f"loading registered {sorted(added)}, not {GET_STATE}"

    pb = editor_ui.plugin("pluginbrowser")
    with editor_checks.check("chat_send_message"):
        with editor_checks.step("load the plug-in again from the plugin browser UI"):
            pb.wait_for(f"pb-load-{PLUGIN}")
            pb.click(f"pb-load-{PLUGIN}")
            pb.wait_for(f"pb-unload-{PLUGIN}")

        chat = editor_ui.plugin(PANEL_DIR)
        with editor_checks.step("fake backend is announced and available, no messages yet"):
            chat.wait_for("chat-root", timeout=30)
            before = wait_native(editor_client, GET_STATE,
                                 lambda r: r["backend"] == "fake" and r["available"] is True, timeout=60)
            assert before["loaded"] is True
            assert before["message_count"] == 0
            chat.wait_until(lambda: chat.attr("chat-backend-status", "data-available") == "true", timeout=30)
            assert chat.attr("chat-backend-status", "data-backend") == "fake"
        with editor_checks.step("type the message and click Send"):
            chat.fill("chat-input", MESSAGE)
            chat.wait_until(lambda: chat.attr("chat-send", "disabled") is None, timeout=10)
            chat.click("chat-send")
        with editor_checks.step("the fake provider's reply appears in the message list"):
            chat.wait_for("chat-message-user", timeout=30)
            assert (chat.text("chat-message-user") or "").strip() == MESSAGE
            chat.wait_for("chat-message-assistant", timeout=30)
            assert (chat.text("chat-message-assistant") or "").strip() == f"echo: {MESSAGE}"
        with editor_checks.step("native state counted the exchange"):
            after = wait_native(editor_client, GET_STATE,
                                lambda r: r["message_count"] == before["message_count"] + 2, timeout=10)
            assert after["last_role"] == "assistant"
            assert after["backend"] == "fake" and after["available"] is True
