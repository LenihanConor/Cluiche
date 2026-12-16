"""FakeBackend + DIA_CHAT_BACKEND=fake selection (EditorAutomation F7): offline, deterministic, nothing persisted."""
import os
import sys

import pytest

sys.path.insert(0, os.path.join(os.path.dirname(__file__), "..", "scripts"))
import dia_chat  # noqa: E402
import dia_chat_backends  # noqa: E402


@pytest.fixture
def fake_env(monkeypatch):
    monkeypatch.setenv("DIA_CHAT_BACKEND", "fake")


@pytest.fixture
def no_env(monkeypatch):
    monkeypatch.delenv("DIA_CHAT_BACKEND", raising=False)


def _init(tokens, events, project_path="proj"):
    dia_chat.initialize(lambda t, d: tokens.append((t, d)), lambda: None, lambda n, p: {}, lambda *a: None,
                        notify_bridge=lambda topic, payload: events.append((topic, payload)),
                        project_path=project_path)


def test_fake_backend_streams_echo_of_last_user_message():
    b = dia_chat_backends.create_backend("fake")
    events = list(b.stream_chat([{"role": "user", "content": "a"}, {"role": "assistant", "content": "x"},
                                 {"role": "user", "content": "hello"}], []))
    assert isinstance(events[0], dia_chat.TokenChunk) and events[0].text == "echo: hello"
    assert isinstance(events[-1], dia_chat.Done)


def test_fake_backend_is_available_and_lists_a_model():
    b = dia_chat_backends.create_backend("fake")
    assert b.is_available() is True
    assert b.list_models() == ["fake-model"]


def test_unknown_backend_error_names_fake():
    with pytest.raises(ValueError, match="fake"):
        dia_chat_backends.create_backend("nope")


def test_selection_flag_off_by_default(no_env):
    assert dia_chat._fake_backend_requested() is False


def test_startup_probe_uses_fake_and_persists_nothing(fake_env, monkeypatch):
    saved = []
    monkeypatch.setattr(dia_chat, "_save_backend_settings", lambda *a: saved.append(a))
    monkeypatch.setattr(dia_chat, "_load_backend_settings", lambda: pytest.fail("settings must not be read"))
    tokens, events = [], []
    _init(tokens, events)
    dia_chat.startup_probe()
    assert saved == []
    topic, payload = events[-1]
    assert topic == "chat.backend_status"
    assert payload["status"] == "ok" and payload["backend"] == "fake" and payload["available"] is True


def test_send_message_round_trip_with_fake_and_no_history_file(fake_env, tmp_path, monkeypatch):
    monkeypatch.setattr(dia_chat, "_save_history", lambda *a: pytest.fail("history must not be written"))
    tokens, events = [], []
    _init(tokens, events, project_path=str(tmp_path / "proj"))
    dia_chat.startup_probe()
    dia_chat.send_message("hi there")
    assert tokens == [("echo: hi there", False), ("", True)]


def test_query_model_list_under_fake_never_builds_a_real_backend(fake_env, monkeypatch):
    def boom(*a, **k):
        raise AssertionError("real backend probed")
    monkeypatch.setattr(dia_chat_backends, "create_backend", boom)
    tokens, events = [], []
    _init(tokens, events)
    dia_chat.query_model_list("ollama")
    assert events[-1][1]["backend"] == "fake" and events[-1][1]["models"] == ["fake-model"]
