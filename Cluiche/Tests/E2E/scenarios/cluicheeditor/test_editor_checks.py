"""Unit tests for editor_checks against a fake UI handle and a fake native client (no editor)."""
import pytest

import editor_checks as ec

PT = "FooEditor"


class FakePlugin:
    def __init__(self, ui, pid):
        self.ui, self.pid = ui, pid
        self.clicks = []

    def wait_for(self, testid, timeout=10):
        pass

    def wait_until(self, fn, timeout=10):
        if not fn():
            raise AssertionError("wait_until timed out")

    def wait_panel(self, timeout=10):
        if not self.ui.panels.get(self.pid):
            raise AssertionError("panel never appeared")

    def wait_panel_gone(self, timeout=10):
        if self.ui.panels.get(self.pid):
            raise AssertionError("panel still present")

    def click(self, testid):
        self.clicks.append(testid)
        self.ui.on_click(self.pid, testid)

    def attr(self, testid, name):
        return self.ui.attrs.get((testid, name))


class FakeUi:
    """Plugin browser + one plug-in; behaviours can be broken per test."""
    def __init__(self, client):
        self.client, self.panels, self.attrs = client, {}, {}
        self.handles = {}
        self.panel_fails_to_open = False
        self.keep_panel_on_unload = False
        self.keep_commands_on_unload = False
        self.selected_in_ui = True
        self.item_effect = None

    def plugin(self, pid):
        return self.handles.setdefault(pid, FakePlugin(self, pid))

    def on_click(self, pid, testid):
        c = self.client
        if testid == f"pb-load-{PT}":
            c.loaded = True
            c.extra_cmds = {"foo.do"}
            self.panels["FooPanel"] = not self.panel_fails_to_open
        elif testid == f"pb-unload-{PT}":
            c.loaded = False
            if not self.keep_commands_on_unload:
                c.extra_cmds = set()
            self.panels["FooPanel"] = self.keep_panel_on_unload
        elif self.item_effect:
            self.item_effect(testid)


class FakeClient:
    def __init__(self):
        self.loaded = False
        self.extra_cmds = set()
        self.state = {"sel": None, "v": 1}
        self.calls = []

    def send_command(self, command, params=None, timeout=None):
        self.calls.append(command)
        if command == "plugin_browser.get_available":
            return {"plugins": [{"typeId": PT, "loaded": self.loaded}]}
        if command == "list_commands":
            return {"api_commands": sorted({"a", "b"} | self.extra_cmds)}
        if command == "foo.get_state":
            if not self.loaded and getattr(self, "needs_loaded", False):
                raise RuntimeError("Unknown command")
            return dict(self.state)
        if command == "foo.undo":
            self.state["v"] = self.undo_to
            return {}
        if command == "foo.redo":
            self.state["v"] = self.redo_to
            return {}
        raise RuntimeError(f"Unknown command {command}")


@pytest.fixture(autouse=True)
def fast(monkeypatch):
    monkeypatch.setattr("editor_native.time.sleep", lambda s: None)
    ec.reset_step()


@pytest.fixture
def env():
    c = FakeClient()
    return FakeUi(c), c


def run_load(ui, c, **kw):
    return ec.load_and_register(ui=ui, client=c, plugin_type=PT, panel_dir="FooPanel",
                                get_state_cmd="foo.get_state", timeout=0.05, **kw)


# --- load_and_register ------------------------------------------------------

def test_load_and_register_passes(env):
    ui, c = env
    assert run_load(ui, c) == {"foo.do"}
    assert not c.loaded and ui.panels["FooPanel"] is False


def test_load_and_register_fails_when_panel_missing(env):
    ui, c = env
    ui.panel_fails_to_open = True
    with pytest.raises(AssertionError, match=r"load_and_register.*panel appears.*never appeared"):
        run_load(ui, c)
    assert ec.current_step() == "load_and_register:panel appears"


def test_load_and_register_fails_when_commands_linger(env):
    ui, c = env
    ui.keep_commands_on_unload = True
    with pytest.raises(AssertionError, match=r"commands still registered after unload: \['foo.do'\]"):
        run_load(ui, c)


def test_load_and_register_fails_when_panel_lingers(env):
    ui, c = env
    ui.keep_panel_on_unload = True
    with pytest.raises(AssertionError, match=r"step 'panel gone'"):
        run_load(ui, c)


def test_load_and_register_get_state_not_answering(env):
    ui, c = env
    c.needs_loaded = True
    c.send_command_orig = c.send_command

    def broken(command, params=None, timeout=None):
        if command == "foo.get_state":
            raise RuntimeError("no answer")
        return c.send_command_orig(command, params, timeout)
    c.send_command = broken
    with pytest.raises(Exception, match="foo.get_state"):
        run_load(ui, c)
    assert ec.current_step() == "load_and_register:get_state answers natively"


# --- selection --------------------------------------------------------------

def sel_args(ui, c):
    return dict(plugin=ui.plugin("FooPanel"), client=c, item_testid="item-1", get_state_cmd="foo.get_state",
                native_selected=lambda s: s["sel"] == "item-1", timeout=0.05)


def test_selection_passes(env):
    ui, c = env
    ui.item_effect = lambda t: (c.state.update(sel=t), ui.attrs.update({(t, "aria-selected"): "true"}))
    ec.selection(**sel_args(ui, c))


def test_selection_fails_when_native_not_selected(env):
    ui, c = env
    ui.item_effect = lambda t: ui.attrs.update({(t, "aria-selected"): "true"})  # UI only
    with pytest.raises(AssertionError, match=r"selection.*native state shows the item selected.*native state does not"):
        ec.selection(**sel_args(ui, c))


def test_selection_fails_when_ui_not_selected(env):
    ui, c = env
    ui.item_effect = lambda t: c.state.update(sel=t)  # native only
    with pytest.raises(AssertionError, match=r"UI shows the item selected"):
        ec.selection(**sel_args(ui, c))


def test_selection_fails_if_preselected(env):
    ui, c = env
    c.state["sel"] = "item-1"
    with pytest.raises(AssertionError, match=r"already selected"):
        ec.selection(**sel_args(ui, c))


# --- edit_undo_redo ---------------------------------------------------------

def eur_args(ui, c, edit=None):
    c.undo_to, c.redo_to = 1, 2
    return dict(plugin=ui.plugin("FooPanel"), client=c, get_state_cmd="foo.get_state",
                edit=edit or (lambda p: c.state.update(v=2)), undo="foo.undo", redo="foo.redo",
                project=lambda s: s["v"], timeout=0.05)


def test_edit_undo_redo_passes(env):
    ui, c = env
    ec.edit_undo_redo(**eur_args(ui, c))
    assert c.state["v"] == 2


def test_edit_undo_redo_accepts_callable_actions(env):
    ui, c = env
    a = eur_args(ui, c)
    a["undo"] = lambda p: c.state.update(v=1)
    a["redo"] = lambda p: c.state.update(v=2)
    ec.edit_undo_redo(**a)


def test_edit_undo_redo_fails_when_edit_does_nothing(env):
    ui, c = env
    with pytest.raises(AssertionError, match=r"edit_undo_redo.*edit changed native state.*edit did not change"):
        ec.edit_undo_redo(**eur_args(ui, c, edit=lambda p: None))


def test_edit_undo_redo_fails_when_undo_does_not_restore(env):
    ui, c = env
    a = eur_args(ui, c)
    c.undo_to = 2
    with pytest.raises(AssertionError, match=r"undo restored the original state.*undo did not restore"):
        ec.edit_undo_redo(**a)


def test_edit_undo_redo_fails_when_redo_does_not_reapply(env):
    ui, c = env
    a = eur_args(ui, c)
    c.redo_to = 1
    with pytest.raises(AssertionError, match=r"redo reapplied the edit.*redo did not reapply"):
        ec.edit_undo_redo(**a)


# --- no_mutation ------------------------------------------------------------

def test_no_mutation_passes(env, tmp_path):
    ui, c = env
    (tmp_path / "a.txt").write_text("x")
    with ec.no_mutation(c, "foo.get_state", tmp_path):
        pass


def test_no_mutation_detects_state_change(env, tmp_path):
    ui, c = env
    with pytest.raises(AssertionError, match=r"no_mutation.*native state unchanged.*native state changed"):
        with ec.no_mutation(c, "foo.get_state", tmp_path):
            c.state["v"] = 99


def test_no_mutation_detects_file_change_add_remove(env, tmp_path):
    ui, c = env
    (tmp_path / "a.txt").write_text("x")
    (tmp_path / "b.txt").write_text("y")
    with pytest.raises(AssertionError, match=r"fixture files unchanged.*modified \['a.txt'\].*added \['c.txt'\].*removed \['b.txt'\]"):
        with ec.no_mutation(c, "foo.get_state", tmp_path):
            (tmp_path / "a.txt").write_text("changed")
            (tmp_path / "b.txt").unlink()
            (tmp_path / "c.txt").write_text("new")


def test_no_mutation_does_not_mask_body_exception(env, tmp_path):
    ui, c = env
    with pytest.raises(KeyError):
        with ec.no_mutation(c, "foo.get_state", tmp_path):
            raise KeyError("boom")
