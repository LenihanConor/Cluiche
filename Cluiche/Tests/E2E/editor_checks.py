"""Standard editor journey checks (journey-checks-and-evidence, Task 3).

Each check is a plain function a journey calls with plug-in specific test IDs / actions. Style: keyword-only args;
``plugin`` is an ``editor_ui`` PluginHandle (or anything with the same methods), ``client`` a DiaClient, state
accessors are native command names plus optional ``project`` callables that reduce the reply to what is compared.

Every check drives the UI, then confirms native state (EVR-003). Screenshots are never compared (AC8).
Failures raise AssertionError naming the check and step; the current ``check:step`` is also published through
``current_step()`` so editor_evidence can record it as the attempt's failing_step.
"""
import time
from contextlib import contextmanager

from editor_fixtures import snapshot_tree
from editor_native import NativeWaitTimeout, wait_native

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


# ---------------------------------------------------------------------------
# Log helper
# ---------------------------------------------------------------------------

def editor_log_errors(config, plan):
    """Build a `log_errors` callable for the checks below: ERROR entries logged after this call, read with the
    same session-log scan plugin.py uses for the implicit log-error assertion. `plan` is the app plan dict."""
    import plugin as _plugin
    mark = _plugin._count_log_lines(config, plan)

    def log_errors():
        return _plugin._collect_log_errors(config, plan, skip_lines=mark)
    return log_errors


def _no_log_errors(log_errors, what):
    errors = list(log_errors())
    if errors:
        fail(f"{what}: {len(errors)} error(s) in the editor log, first: {errors[0]!r}")


# ---------------------------------------------------------------------------
# filtering
# ---------------------------------------------------------------------------

def filtering(*, plugin, client, filter_testid, filter_text, count_rows, get_state_cmd, project=_identity,
              timeout=10):
    """Typing `filter_text` into `filter_testid` narrows the visible list; native data is unchanged.

    count_rows(plugin) -> int: number of visible row test IDs (e.g. plugin.count('row-')).
    """
    with check("filtering"):
        with step("read rows and native data before filtering"):
            rows_before = count_rows(plugin)
            data_before = project(_native(client, get_state_cmd))
            if rows_before < 2:
                fail(f"need at least 2 rows to prove filtering, found {rows_before}")
        with step("type the filter"):
            plugin.fill(filter_testid, filter_text)
        with step("visible list narrowed"):
            try:
                plugin.wait_until(lambda: count_rows(plugin) < rows_before, timeout=timeout)
            except Exception as e:  # noqa: BLE001
                fail(f"filter '{filter_text}' left {count_rows(plugin)} of {rows_before} rows visible ({e})")
        with step("native data unchanged"):
            data_after = project(_native(client, get_state_cmd))
            if data_after != data_before:
                fail(f"filtering changed native data: before {data_before!r}, after {data_after!r}")


# ---------------------------------------------------------------------------
# empty_data
# ---------------------------------------------------------------------------

def empty_data(*, plugin, empty_testid, log_errors, timeout=10):
    """With the empty fixture the plug-in shows its empty state and the editor log has no errors."""
    with check("empty_data"):
        with step("empty state shown"):
            plugin.wait_for(empty_testid, timeout=timeout)
        with step("no errors in the editor log"):
            _no_log_errors(log_errors, "empty fixture")


# ---------------------------------------------------------------------------
# invalid_selection
# ---------------------------------------------------------------------------

def invalid_selection(*, plugin, client, item_testid, delete, get_state_cmd, native_selected, log_errors,
                      timeout=10):
    """Select an item, delete it: no stale selection natively and no error in the log.

    delete: callable(plugin) (UI) or native command name. native_selected(state) -> bool (anything selected).
    """
    with check("invalid_selection"):
        with step("select the item"):
            plugin.click(item_testid)
            try:
                wait_native(client, get_state_cmd, native_selected, timeout=timeout)
            except Exception as e:  # noqa: BLE001
                fail(f"selecting '{item_testid}' did not reach native state ({e})")
        with step("delete the selected item"):
            _run_action(delete, plugin, client)
        with step("no stale selection natively"):
            try:
                wait_native(client, get_state_cmd, lambda r: not native_selected(r), timeout=timeout)
            except Exception as e:  # noqa: BLE001
                fail(f"selection still set natively after deleting '{item_testid}' ({e})")
        with step("no error in the editor log"):
            _no_log_errors(log_errors, "after deleting the selected item")


# ---------------------------------------------------------------------------
# large_dataset
# ---------------------------------------------------------------------------

def large_dataset(*, plugin, client, list_testid, item_testid, get_state_cmd, native_selected, count_rows=None,
                  min_rows=1, limit_s=10.0, timeout=10):
    """With the large fixture the list renders and a selection works within `limit_s` seconds in total."""
    with check("large_dataset"):
        start = time.monotonic()
        with step("list renders"):
            plugin.wait_for(list_testid, timeout=timeout)
            if count_rows is not None:
                n = count_rows(plugin)
                if n < min_rows:
                    fail(f"only {n} rows rendered, expected at least {min_rows}")
        with step("selection works"):
            plugin.click(item_testid)
            try:
                wait_native(client, get_state_cmd, native_selected, timeout=timeout)
            except Exception as e:  # noqa: BLE001
                fail(f"selecting '{item_testid}' did not reach native state ({e})")
        with step("within the time limit"):
            elapsed = time.monotonic() - start
            if elapsed > limit_s:
                fail(f"took {elapsed:.1f}s, limit {limit_s:.1f}s")


# ---------------------------------------------------------------------------
# persistence
# ---------------------------------------------------------------------------

def persistence(*, plugin, client, edit, save, get_state_cmd, project=_identity, reopen=None, project_path=None,
                project_name=None, timeout=30):
    """Edit, save, then reopen the project through actions: the change survives.

    save: callable(plugin) or native command name. reopen: callable(client), or default project.close then
    project.open_path(project_path), waiting for project.get_state name == project_name (if given).
    """
    def view():
        return project(_native(client, get_state_cmd))

    def default_reopen(c):
        _native(c, "project.close", {})
        wait_native(c, "project.get_state", lambda r: r.get("name") == "", timeout=timeout)
        _native(c, "project.open_path", {"path": str(project_path)})
        if project_name is not None:
            wait_native(c, "project.get_state", lambda r: r.get("name") == project_name, timeout=timeout)

    if reopen is None:
        if project_path is None:
            raise ValueError("persistence needs reopen or project_path")
        reopen = default_reopen

    with check("persistence"):
        with step("read the original state"):
            original = view()
        with step("edit through the UI"):
            edit(plugin)
        with step("edit changed native state"):
            try:
                wait_native(client, get_state_cmd, lambda r: project(r) != original, timeout=timeout)
            except Exception as e:  # noqa: BLE001
                fail(f"edit did not change native state ({e})")
            edited = view()
        with step("save"):
            _run_action(save, plugin, client)
        with step("reopen the project"):
            reopen(client)
        with step("change survived the reopen"):
            try:
                wait_native(client, get_state_cmd, lambda r: project(r) == edited, timeout=timeout)
            except Exception as e:  # noqa: BLE001
                fail(f"change lost after reopen (native state now {view()!r}, expected {edited!r}; {e})")


# ---------------------------------------------------------------------------
# reconnect
# ---------------------------------------------------------------------------

def reconnect(*, plugin, client, connect, disconnect, connection_cmd, is_connected, timeout=30):
    """Disconnect then reconnect a game connection; native state follows each step.

    Run against a real CluicheTest started by the `app_launcher` fixture (plugin.py); the journey supplies
    the actions. connect / disconnect: callable(plugin) or native command name. connection_cmd: native
    command returning the connection state; is_connected(state) -> bool.
    """
    def wait_conn(label, expected):
        try:
            wait_native(client, connection_cmd, lambda r: bool(is_connected(r)) == expected, timeout=timeout)
        except Exception as e:  # noqa: BLE001
            fail(f"{label} (connection state {_native(client, connection_cmd)!r}; {e})")

    with check("reconnect"):
        with step("connected before the check"):
            wait_conn("not connected at the start", True)
        with step("disconnect"):
            _run_action(disconnect, plugin, client)
        with step("native state reports disconnected"):
            wait_conn("still connected after disconnect", False)
        with step("reconnect"):
            _run_action(connect, plugin, client)
        with step("native state reports connected again"):
            wait_conn("did not recover after reconnect", True)


# ---------------------------------------------------------------------------
# topic_coverage
# ---------------------------------------------------------------------------

# type id -> native prefix (LiveConnectionPluginBase ctor arg; every such plug-in answers <prefix>.get_state with the
# topics it subscribed to). DiaAssetRuntimeInspector is not a LiveConnectionPluginBase (it talks to the game through
# commands, not state topics), so it has no get_state topics and is not covered here.
TOPIC_INSPECTORS = {
    "DiaBlackboardInspector": "blackboard_inspector",
    "DiaAIInspector": "ai_inspector",
    "DiaEconomyInspector": "economy_inspector",
    "DiaScalarFieldInspector": "scalarfield_inspector",
    "DiaPerfInspector": "perf_inspector",
    "DiaApplicationFlowInspector": "app_flow_inspector",
    "DiaEntityInspector": "entity_inspector",
}

# DiaAIInspector has no UI (backlog row "DiaAIInspector UI"): loading it logs this one error, tolerated here only.
_KNOWN_LOG_ERRORS = ("dia://plugins/aiinspector/index.html", "ERR_UNKNOWN_URL_SCHEME")


def topic_coverage(*, stage, ui, client, game_client, log_errors=None, inspectors=None, gaps_file=None,
                   connect_timeout=30, settle_timeout=10):
    """Every live inspector's subscribed topics (<prefix>.get_state) vs the topics the game published (debug.topics).

    Loads each inspector through the Plugin Browser UI, waits (bounded) for them to connect, then compares via
    topic_coverage.compute_coverage. Fails with format_failures output. `log_errors` (editor_log_errors) when given:
    the editor log may hold only the known AI-inspector no-UI error."""
    import topic_coverage as tc
    inspectors = inspectors or TOPIC_INSPECTORS
    gaps = tc.load_gaps(gaps_file or tc.TOPIC_GAPS_FILE)
    with check("topic_coverage"):
        pb = ui.plugin("pluginbrowser")
        with step("load every live inspector from the plugin browser UI"):
            pb.wait_for("pb-list", timeout=30)
            for type_id in inspectors:
                pb.wait_for(f"pb-load-{type_id}")
                pb.click(f"pb-load-{type_id}")
                pb.wait_for(f"pb-unload-{type_id}")
            wait_native(client, "plugin_browser.get_available",
                        lambda r: all(any(p["typeId"] == t and p["loaded"] for p in r["plugins"]) for t in inspectors),
                        timeout=30)

        with step("inspectors connect to the game"):
            for prefix in inspectors.values():
                wait_native(client, f"{prefix}.get_state", lambda r: r.get("connected") is True, timeout=connect_timeout)

        verdict = {}

        def settled(reply):
            # Topics arrive a few frames after connect: poll until the verdict is clean, keep the last one on timeout.
            subscribed = {prefix: tc.subscribed_from_get_state(prefix, _native(client, f"{prefix}.get_state"))
                          for prefix in inspectors.values()}
            verdict["failures"] = tc.compute_coverage(stage, subscribed, reply.get("topics", []), gaps)
            return not verdict["failures"]

        with step("read subscribed and published topics"):
            try:
                wait_native(game_client, "debug.topics", settled, timeout=settle_timeout)
            except NativeWaitTimeout:
                if "failures" not in verdict:
                    raise
        failures = verdict["failures"]

        if log_errors is not None:
            with step("editor log holds only the known AI-inspector no-UI error"):
                other = [e for e in log_errors() if not all(k in str(e) for k in _KNOWN_LOG_ERRORS)]
                if other:
                    fail(f"unexpected editor log error(s): {other[:3]!r}")

        with step("coverage verdict"):
            if failures:
                fail(tc.format_failures(failures))
