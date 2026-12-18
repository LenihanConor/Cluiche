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


# --- new checks: shared stubs -----------------------------------------------

class RowPlugin(FakePlugin):
    def __init__(self, ui, pid):
        super().__init__(ui, pid)
        self.rows, self.present, self.fills = 5, set(), []

    def wait_for(self, testid, timeout=10):
        if self.present and testid not in self.present:
            raise AssertionError(f"{testid} never appeared")

    def fill(self, testid, text):
        self.fills.append((testid, text))
        if self.on_fill:
            self.on_fill(text)

    on_fill = None


def row_plugin(ui):
    return ui.handles.setdefault("FooPanel", RowPlugin(ui, "FooPanel"))


# --- filtering --------------------------------------------------------------

def filt_args(ui, c):
    p = row_plugin(ui)
    return p, dict(plugin=p, client=c, filter_testid="flt", filter_text="a", count_rows=lambda pl: pl.rows,
                   get_state_cmd="foo.get_state", timeout=0.05)


def test_filtering_passes(env):
    ui, c = env
    p, a = filt_args(ui, c)
    p.on_fill = lambda t: setattr(p, "rows", 2)
    ec.filtering(**a)
    assert p.fills == [("flt", "a")]


def test_filtering_fails_when_list_not_narrowed(env):
    ui, c = env
    p, a = filt_args(ui, c)
    with pytest.raises(AssertionError, match=r"filtering.*visible list narrowed.*left 5 of 5"):
        ec.filtering(**a)
    assert ec.current_step() == "filtering:visible list narrowed"


def test_filtering_fails_when_native_data_changes(env):
    ui, c = env
    p, a = filt_args(ui, c)
    p.on_fill = lambda t: (setattr(p, "rows", 2), c.state.update(v=9))
    with pytest.raises(AssertionError, match=r"filtering.*native data unchanged.*changed native data"):
        ec.filtering(**a)


# --- empty_data -------------------------------------------------------------

def test_empty_data_passes(env):
    ui, c = env
    p = row_plugin(ui)
    p.present = {"empty"}
    ec.empty_data(plugin=p, empty_testid="empty", log_errors=lambda: [], timeout=0.05)


def test_empty_data_fails_without_empty_state(env):
    ui, c = env
    p = row_plugin(ui)
    p.present = {"other"}
    with pytest.raises(AssertionError):
        ec.empty_data(plugin=p, empty_testid="empty", log_errors=lambda: [], timeout=0.05)
    assert ec.current_step() == "empty_data:empty state shown"


def test_empty_data_fails_on_log_error(env):
    ui, c = env
    p = row_plugin(ui)
    with pytest.raises(AssertionError, match=r"empty_data.*no errors in the editor log.*'bad thing'"):
        ec.empty_data(plugin=p, empty_testid="empty", log_errors=lambda: ["bad thing"], timeout=0.05)


# --- invalid_selection ------------------------------------------------------

def inv_args(ui, c, delete, errors=()):
    p = row_plugin(ui)
    ui.item_effect = lambda t: c.state.update(sel=t)
    return dict(plugin=p, client=c, item_testid="item-1", delete=delete, get_state_cmd="foo.get_state",
                native_selected=lambda s: s["sel"] is not None, log_errors=lambda: list(errors), timeout=0.05)


def test_invalid_selection_passes(env):
    ui, c = env
    ec.invalid_selection(**inv_args(ui, c, lambda p: c.state.update(sel=None)))


def test_invalid_selection_fails_on_stale_selection(env):
    ui, c = env
    with pytest.raises(AssertionError, match=r"invalid_selection.*no stale selection natively.*still set"):
        ec.invalid_selection(**inv_args(ui, c, lambda p: None))


def test_invalid_selection_fails_on_log_error(env):
    ui, c = env
    with pytest.raises(AssertionError, match=r"invalid_selection.*no error in the editor log"):
        ec.invalid_selection(**inv_args(ui, c, lambda p: c.state.update(sel=None), errors=["boom"]))


# --- large_dataset ----------------------------------------------------------

def large_args(ui, c, **kw):
    p = row_plugin(ui)
    return dict(plugin=p, client=c, list_testid="list", item_testid="item-1", get_state_cmd="foo.get_state",
                native_selected=lambda s: s["sel"] == "item-1", count_rows=lambda pl: pl.rows, min_rows=3,
                timeout=0.05, **kw)


def test_large_dataset_passes(env):
    ui, c = env
    ui.item_effect = lambda t: c.state.update(sel=t)
    ec.large_dataset(**large_args(ui, c))


def test_large_dataset_fails_when_list_too_small(env):
    ui, c = env
    row_plugin(ui).rows = 1
    with pytest.raises(AssertionError, match=r"large_dataset.*list renders.*only 1 rows"):
        ec.large_dataset(**large_args(ui, c))


def test_large_dataset_fails_when_selection_does_not_land(env):
    ui, c = env
    with pytest.raises(AssertionError, match=r"large_dataset.*selection works"):
        ec.large_dataset(**large_args(ui, c))


def test_large_dataset_fails_over_time_limit(env, monkeypatch):
    ui, c = env
    ui.item_effect = lambda t: c.state.update(sel=t)
    import types
    ticks = iter([0.0, 50.0])
    monkeypatch.setattr(ec, "time", types.SimpleNamespace(monotonic=lambda: next(ticks)))
    with pytest.raises(AssertionError, match=r"large_dataset.*within the time limit.*limit 10.0s"):
        ec.large_dataset(**large_args(ui, c))


# --- persistence ------------------------------------------------------------

def pers_args(ui, c, save, reopen):
    return dict(plugin=row_plugin(ui), client=c, edit=lambda p: c.state.update(v=2), save=save, reopen=reopen,
                get_state_cmd="foo.get_state", project=lambda s: s["v"], timeout=0.05)


def test_persistence_passes(env):
    ui, c = env
    disk = {}
    ec.persistence(**pers_args(ui, c, lambda p: disk.update(v=c.state["v"]),
                               lambda cl: cl.state.update(v=disk.get("v", 1))))
    assert c.state["v"] == 2


def test_persistence_fails_when_change_lost(env):
    ui, c = env
    with pytest.raises(AssertionError, match=r"persistence.*change survived the reopen.*change lost"):
        ec.persistence(**pers_args(ui, c, lambda p: None, lambda cl: cl.state.update(v=1)))


def test_persistence_fails_when_edit_does_nothing(env):
    ui, c = env
    a = pers_args(ui, c, lambda p: None, lambda cl: None)
    a["edit"] = lambda p: None
    with pytest.raises(AssertionError, match=r"persistence.*edit changed native state"):
        ec.persistence(**a)


def test_persistence_default_reopen_uses_project_commands(env):
    ui, c = env
    calls = []
    orig = c.send_command

    def send(command, params=None, timeout=None):
        calls.append((command, params))
        if command == "project.get_state":
            return {"name": "" if ("project.close", {}) in calls and ("project.open_path", {"path": "p"}) not in calls
                    else "proj"}
        if command in ("project.close", "project.open_path"):
            return {}
        return orig(command, params, timeout)
    c.send_command = send
    a = pers_args(ui, c, lambda p: None, None)
    del a["reopen"]
    ec.persistence(**a, project_path="p", project_name="proj")
    assert [x[0] for x in calls if x[0].startswith("project.") and x[0] != "project.get_state"] == \
        ["project.close", "project.open_path"]


# --- reconnect --------------------------------------------------------------

class Conn(FakeClient):
    def __init__(self):
        super().__init__()
        self.connected = True

    def send_command(self, command, params=None, timeout=None):
        if command == "foo.conn":
            return {"connected": self.connected}
        if command == "foo.disc":
            self.connected = False
            return {}
        if command == "foo.conn_do":
            self.connected = self.reconnect_works
            return {}
        return super().send_command(command, params, timeout)

    reconnect_works = True


def rc_args(c, **kw):
    a = dict(plugin=None, client=c, connect="foo.conn_do", disconnect="foo.disc", connection_cmd="foo.conn",
             is_connected=lambda s: s["connected"], timeout=0.05)
    a.update(kw)
    return a


def test_reconnect_passes():
    c = Conn()
    ec.reconnect(**rc_args(c))
    assert c.connected


def test_reconnect_fails_when_not_recovered():
    c = Conn()
    c.reconnect_works = False
    with pytest.raises(AssertionError, match=r"reconnect.*native state reports connected again.*did not recover"):
        ec.reconnect(**rc_args(c))


def test_reconnect_fails_when_disconnect_ignored():
    c = Conn()
    with pytest.raises(AssertionError, match=r"reconnect.*native state reports disconnected.*still connected"):
        ec.reconnect(**rc_args(c, disconnect=lambda p: None))
