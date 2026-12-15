"""Standard editor journey checks (journey-checks-and-evidence, Task 3).

Each check is a plain function a journey calls with plug-in specific test IDs / actions. Style: keyword-only args;
``plugin`` is an ``editor_ui`` PluginHandle (or anything with the same methods), ``client`` a DiaClient, state
accessors are native command names plus optional ``project`` callables that reduce the reply to what is compared.

Every check drives the UI, then confirms native state (EVR-003). Screenshots are never compared (AC8).
Failures raise AssertionError naming the check and step; the current ``check:step`` is also published through
``current_step()`` so editor_evidence can record it as the attempt's failing_step.
"""
from contextlib import contextmanager

from editor_fixtures import snapshot_tree
from editor_native import wait_native

# ---------------------------------------------------------------------------
# Shared helpers: step tracking
# ---------------------------------------------------------------------------

_state = {"check": None, "step": None}


def current_step():
    """'<check>:<step>' for the step that was running (or failed) last, or None."""
    if _state["check"] is None:
        return None
    return f"{_state['check']}:{_state['step'] or '-'}"


def reset_step():
    _state["check"] = _state["step"] = None


@contextmanager
def check(name):
    """Mark the start of a named check; resets the step."""
    _state["check"], _state["step"] = name, None
    yield


@contextmanager
def step(name):
    """Record the current step; an AssertionError inside is re-raised naming the check and step.

    Infrastructure timeouts (EditorUiTimeout, NativeWaitTimeout) propagate unchanged, but the step stays recorded."""
    _state["step"] = name
    try:
        yield
    except AssertionError as e:
        raise AssertionError(f"check '{_state['check']}' failed at step '{name}': {e}") from e


def fail(message):
    raise AssertionError(message)


def _native(client, command, params=None):
    return client.send_command(command, params)


def _commands(client):
    return set(_native(client, "list_commands")["api_commands"])


def _run_action(action, plugin, client):
    """An action is a callable(plugin) (UI driven) or a str native command name."""
    if callable(action):
        action(plugin)
    else:
        _native(client, action)


def _identity(x):
    return x


# ---------------------------------------------------------------------------
# load_and_register
# ---------------------------------------------------------------------------

def load_and_register(*, ui, client, plugin_type, panel_dir, get_state_cmd=None, ready_testid=None,
                      browser_dir="pluginbrowser", timeout=30):
    """Load `plugin_type` through the Plugin Browser UI, check panel / native state / commands, then unload.

    ui: EditorUi (has .plugin(dir)). panel_dir: the plug-in's UI folder (dia://plugins/<dir>/).
    get_state_cmd: native command that must answer once loaded. ready_testid: optional element in the panel.
    """
    with check("load_and_register"):
        pb = ui.plugin(browser_dir)
        with step("plugin browser lists the plug-in unloaded"):
            pb.wait_for("pb-list", timeout=timeout)
            entry = _entry(client, plugin_type)
            if entry is None:
                fail(f"{plugin_type} not offered by plugin_browser.get_available")
            if entry["loaded"]:
                fail(f"{plugin_type} already loaded before the check started")
            before = _commands(client)

        with step("load from the plugin browser UI"):
            pb.wait_for(f"pb-load-{plugin_type}")
            pb.click(f"pb-load-{plugin_type}")
            pb.wait_for(f"pb-unload-{plugin_type}")

        panel = ui.plugin(panel_dir)
        with step("panel appears"):
            panel.wait_panel(timeout=timeout)
            if ready_testid:
                panel.wait_for(ready_testid, timeout=timeout)

        with step("native side reports loaded"):
            wait_native(client, "plugin_browser.get_available",
                        lambda r: any(p["typeId"] == plugin_type and p["loaded"] for p in r["plugins"]),
                        timeout=timeout)

        with step("commands registered"):
            added = wait_native(client, "list_commands",
                                lambda r: set(r["api_commands"]) - before, timeout=timeout)
            added = set(added["api_commands"]) - before

        if get_state_cmd:
            with step("get_state answers natively"):
                wait_native(client, get_state_cmd, lambda r: True, timeout=timeout)

        with step("unload from the plugin browser UI"):
            pb.click(f"pb-unload-{plugin_type}")
            pb.wait_for(f"pb-load-{plugin_type}")

        with step("panel gone"):
            panel.wait_panel_gone(timeout=timeout)

        with step("native side reports unloaded and commands gone"):
            wait_native(client, "plugin_browser.get_available",
                        lambda r: any(p["typeId"] == plugin_type and not p["loaded"] for p in r["plugins"]),
                        timeout=timeout)
            try:
                wait_native(client, "list_commands", lambda r: not (added & set(r["api_commands"])),
                            timeout=timeout)
            except Exception:  # noqa: BLE001
                left = sorted(added & _commands(client))
                fail(f"commands still registered after unload: {left}")
    return added


def _entry(client, plugin_type):
    plugins = _native(client, "plugin_browser.get_available")["plugins"]
    return next((p for p in plugins if p["typeId"] == plugin_type), None)


# ---------------------------------------------------------------------------
# selection
# ---------------------------------------------------------------------------

def selection(*, plugin, client, item_testid, get_state_cmd, native_selected, ui_selected=None, timeout=10):
    """Click `item_testid`; it must be selected in the UI and in native state.

    native_selected(state) -> bool. ui_selected(plugin) -> bool (default: aria-selected == 'true' on the item).
    """
    if ui_selected is None:
        def ui_selected(p):
            return p.attr(item_testid, "aria-selected") == "true"

    with check("selection"):
        with step("not selected before the click"):
            if native_selected(_native(client, get_state_cmd)):
                fail(f"'{item_testid}' already selected in native state before the click")
        with step("click the item"):
            plugin.click(item_testid)
        with step("UI shows the item selected"):
            plugin.wait_until(lambda: ui_selected(plugin), timeout=timeout)
        with step("native state shows the item selected"):
            try:
                wait_native(client, get_state_cmd, native_selected, timeout=timeout)
            except Exception as e:  # noqa: BLE001
                fail(f"UI shows '{item_testid}' selected but native state does not ({e})")


# ---------------------------------------------------------------------------
# edit_undo_redo
# ---------------------------------------------------------------------------

def edit_undo_redo(*, plugin, client, edit, undo, redo, get_state_cmd, project=_identity, timeout=10):
    """An edit through the UI changes native state; undo restores it; redo reapplies it.

    edit: callable(plugin) driving the UI. undo / redo: callable(plugin) or a native command name (str).
    project(state) reduces the get_state reply to the part that edit changes (default: whole reply).
    """
    def view(c):
        return project(_native(c, get_state_cmd))

    def wait_view(label, predicate):
        try:
            return wait_native(client, get_state_cmd, lambda r: predicate(project(r)), timeout=timeout)
        except Exception as e:  # noqa: BLE001
            fail(f"{label} (native state now {view(client)!r}; {e})")

    with check("edit_undo_redo"):
        with step("read the original state"):
            original = view(client)
        with step("edit through the UI"):
            edit(plugin)
        with step("edit changed native state"):
            wait_view("edit did not change native state", lambda v: v != original)
            edited = view(client)
        with step("undo"):
            _run_action(undo, plugin, client)
        with step("undo restored the original state"):
            wait_view("undo did not restore the original state", lambda v: v == original)
        with step("redo"):
            _run_action(redo, plugin, client)
        with step("redo reapplied the edit"):
            wait_view("redo did not reapply the edit", lambda v: v == edited)


# ---------------------------------------------------------------------------
# no_mutation
# ---------------------------------------------------------------------------

@contextmanager
def no_mutation(client, get_state_cmd, fixture_dir, project=_identity):
    """Context manager: native state and the run-folder fixture copy must be unchanged on exit.

    Does not mask an exception raised by the body.
    """
    with check("no_mutation"):
        with step("snapshot native state and fixture files"):
            state_before = project(_native(client, get_state_cmd))
            files_before = snapshot_tree(fixture_dir)
        yield
        with step("native state unchanged"):
            state_after = project(_native(client, get_state_cmd))
            if state_after != state_before:
                fail(f"native state changed: before {state_before!r}, after {state_after!r}")
        with step("fixture files unchanged"):
            files_after = snapshot_tree(fixture_dir)
            if files_after != files_before:
                changed = sorted(k for k in files_before.keys() & files_after.keys()
                                 if files_before[k] != files_after[k])
                added = sorted(files_after.keys() - files_before.keys())
                removed = sorted(files_before.keys() - files_after.keys())
                fail(f"fixture files changed: modified {changed}, added {added}, removed {removed}")
