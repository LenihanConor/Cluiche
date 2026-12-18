# DiaChatPlugin

Dockable AI assistant for CluicheEditor. C++ plug-in (`DiaChatPlugin`, `ChatPanelBridge`) hosting a React panel
(`UI/src/ChatPanel.tsx`); the LLM conversation runs in Python (`Cluiche/CluicheEditor/scripts/dia_chat.py`,
`dia_chat_backends.py`). Spec: `docs/specs/applications/cluicheeditor/systems/diachatplugin/diachatplugin.md`.

## UI contract (EditorAutomation F7)

Stable `data-testid`s used by `Cluiche/Tests/E2E/scenarios/cluicheeditor/chatplugin/test_send_message.py`:
`chat-root`, `chat-input`, `chat-send`, `chat-backend-status` (carries `data-backend`, `data-model`, `data-available`),
`chat-message-user`, `chat-message-assistant`, `chat-message-system` (one per message, the bubble text).
Native state: `chat.get_state` returns `{loaded, backend, model, available, message_count, last_role}`.
Vitest in `UI/src/ChatPanel.test.tsx` enforces the ids render.

## Automation-only fake provider

`DIA_CHAT_BACKEND=fake` in the editor's environment makes `dia_chat.startup_probe()` select `FakeBackend`
(`dia_chat_backends.py`, also `create_backend("fake")`): offline, instant, reply `echo: <last user message>`. While the
variable is set chat reads and writes no saved settings or history, and never probes a real backend. Unset (every real
run) nothing changes. Python tests: `Cluiche/CluicheEditor/tests/test_dia_chat_fake_backend.py`.
