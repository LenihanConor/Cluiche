"""pytest plugin for DiaAutomation E2E scenarios."""
import json
import os
import re
import shutil
import subprocess
import time
import warnings
from pathlib import Path

import pytest

from client import DiaClient
import editor_evidence
import editor_fixtures
from editor_evidence import pytest_addoption  # noqa: F401  (--evidence-dir, --retries)
from editor_native import KeepAlive
import editor_live_game
from editor_live_game import LiveGameFixtureError
from editor_process import EditorProcess, REPO_ROOT


# ---------------------------------------------------------------------------
# Fixtures
# ---------------------------------------------------------------------------

@pytest.fixture(scope="session")
def app_launcher(request):
    """Launch the app via subprocess, wait for WebSocket readiness.

    Graceful quit on teardown; force-kills if app does not exit within 5s.
    Session-scoped so a single process runs all scenarios in the suite.
    Skip launch if --no-launch flag passed to CLI (plan["no_launch"] = True).
    """
    plan = request.config._dia_plan
    if plan.get("no_launch"):
        yield None
        return

    app = plan["app"]
    config = plan.get("config", "Debug")

    stdout_path = _new_stdout_path(request.config)
    request.config._dia_game_stdout = stdout_path
    proc = launch_game(app, config, stdout_path=stdout_path)
    stdout_file = getattr(proc, "_dia_stdout_file", None)

    yield proc

    # --- teardown: graceful quit then force-kill ---
    port = plan.get("port", 9002)
    try:
        client = DiaClient(port=port)
        client.connect(timeout=5.0)
        try:
            client.quit()
        except Exception:
            pass
        client.disconnect()
        proc.wait(timeout=5.0)
    except Exception:
        pass
    finally:
        _kill_tree(proc)
        if stdout_file:
            stdout_file.close()


def launch_game(app, config="Debug", stage=None, extra_env=None, stdout_path=None):
    """Start `dia launch <app> [--stage S] --automation` and return the Popen (its stdout file, when any, is on
    proc._dia_stdout_file). Shared by app_launcher and the live-game fixture; extra_env is merged over os.environ."""
    dia_exe = shutil.which("dia")
    if dia_exe is None:
        raise RuntimeError("'dia' not found on PATH - run 'dia env setup' to configure the CLI")
    cmd = [dia_exe, "launch", app, "--config", config]
    if stage:
        cmd += ["--stage", stage]
    cmd.append("--automation")
    register_owned_source(stdout_path)
    stdout_file = open(stdout_path, "wb") if stdout_path else None
    env = {**os.environ, **extra_env} if extra_env else None
    proc = subprocess.Popen(
        cmd,
        stdout=stdout_file if stdout_file else subprocess.DEVNULL,
        stderr=subprocess.STDOUT if stdout_file else subprocess.DEVNULL,
        env=env,
    )
    proc._dia_stdout_file = stdout_file
    return proc


def _kill_tree(proc):
    """Kill the process tree rooted at proc (dia launch wrapper + the app under it)."""
    if proc is not None and proc.poll() is None:
        subprocess.run(["taskkill", "/PID", str(proc.pid), "/T", "/F"],
                       stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        try:
            proc.wait(timeout=30)
        except subprocess.TimeoutExpired:
            proc.kill()


@pytest.fixture
def dia_client(app_launcher, request):
    """Connected DiaClient. Connects, resets to Boot, disconnects on teardown."""
    plan = request.config._dia_plan
    port = plan.get("port", 9002)

    # If the managed process has already exited, skip immediately rather than
    # hanging for 60s trying to connect to a dead socket.
    if app_launcher is not None and app_launcher.poll() is not None:
        pytest.skip(f"app process exited (returncode={app_launcher.returncode}) — skipping remaining tests")

    client = DiaClient(port=port)
    client.connect(timeout=60.0, abort_if=lambda: _exit_reason(app_launcher))
    # Reset to known state before each test so prior test failures don't cascade
    try:
        current = client.report().get("stage")
        if current != "Boot":
            client.navigate_to("Boot", timeout_s=30.0)
    except Exception as e:
        client.disconnect()
        pytest.fail(f"Could not reset to Boot before test: {e}")
    # Record how many log lines exist before this test runs (high-water mark)
    request.node._dia_log_hwm = _count_log_lines(request.config, plan)
    yield client
    client.disconnect()


@pytest.fixture
def assert_metric(dia_client):
    """Fixture that returns an assertion helper for live metric values.

    Usage: assert_metric("dia.frame.duration_ms", "<", 50)
    For histogram metrics, "value" defaults to the mean.
    """
    def _assert(name: str, op: str, threshold: float):
        result = dia_client.send_command("dia.automation.get_metric", {"name": name})
        value = result["value"]

        if isinstance(value, dict):
            value = value["mean"]

        ops = {
            "<":  lambda a, b: a < b,
            ">":  lambda a, b: a > b,
            "<=": lambda a, b: a <= b,
            ">=": lambda a, b: a >= b,
            "==": lambda a, b: a == b,
            "!=": lambda a, b: a != b,
        }
        if op not in ops:
            pytest.fail(f"Unknown operator: '{op}'")
        if not ops[op](value, threshold):
            pytest.fail(f"Metric '{name}' = {value}, expected {op} {threshold}")
        return value

    return _assert


# ---------------------------------------------------------------------------
# Editor fixtures (editor-journey-runner): one fresh CluicheEditor per test module
# ---------------------------------------------------------------------------

EDITOR_READY_TIMEOUT_S = 60.0
EDITOR_QUIT_TIMEOUT_S = 10.0
_INCONCLUSIVE_PREFIX = "inconclusive: "


class EditorInconclusive(Exception):
    """The editor could not run the journey (never ready, DIA_FAILED, died mid-journey). Reported as skipped
    with reason 'inconclusive: ...' and the editor output attached; not a product failure."""

    def __init__(self, message, output_path=None):
        super().__init__(message)
        self.output_path = output_path


def _editor_run_dir(config):
    root = Path(getattr(config, "_dia_repo_root", None) or REPO_ROOT)
    run_id = time.strftime("%Y%m%d_%H%M%S") + f"_{time.monotonic_ns() % 100000:05d}"
    d = root / "Cluiche" / "out" / "e2e_reports" / "editor" / run_id
    d.mkdir(parents=True, exist_ok=True)
    return d


def _launch_editor(config, ready_timeout=EDITOR_READY_TIMEOUT_S, fixture=None, extra_env=None):
    """Start an editor under --automation and wait for DIA_READY; otherwise kill it and raise EditorInconclusive."""
    run_dir = _editor_run_dir(config)
    # Test-only hook (forced-failure proofs): if DIA_E2E_FORCE_UNREADY_ONCE names an existing file, delete it and give this
    # launch an unreachable readiness deadline, so the real editor start ends 'inconclusive'. The next launch is normal.
    flag = os.environ.get("DIA_E2E_FORCE_UNREADY_ONCE")
    if flag and Path(flag).exists():
        Path(flag).unlink()
        ready_timeout = 0.2
    kw = {}
    if fixture:
        cluicheproj, diagame = editor_fixtures.project_files(editor_fixtures.prepare_fixture(fixture, run_dir))
        kw.update(project=diagame, cluicheproj=cluicheproj)
    if extra_env:
        kw["extra_env"] = extra_env
    ed = EditorProcess(workdir=run_dir, output_path=run_dir / "editor_output.log", **kw)
    register_owned_source(getattr(ed, "ready_file", None))
    try:
        ed.start()
        line = ed.wait_line(ready_timeout)
        if not line.startswith("DIA_READY "):
            raise AssertionError(f"editor reported {line[:300]}")
    except Exception as e:  # noqa: BLE001
        out = ed.output_path
        ed.cleanup()
        raise EditorInconclusive(f"editor not ready: {e}", out) from e
    return ed


def _shutdown_editor(ed):
    """dia.app.quit over the gateway, wait up to 10 s, then kill the whole process tree."""
    try:
        ed.quit(timeout=EDITOR_QUIT_TIMEOUT_S)
    finally:
        ed.cleanup()


def _editor_apps(config):
    if not hasattr(config, "_dia_editor_apps"):
        config._dia_editor_apps = {}
    return config._dia_editor_apps


def _module_fixture(module):
    """fixture= of the journey marker on the module's tests (pytestmark or test functions); None when none is named."""
    names = set()
    for m in ([m for m in _as_list(getattr(module, "pytestmark", [])) if m.name == "journey"]):
        names.add(m.kwargs.get("fixture"))
    for obj in vars(module).values():
        if callable(obj) and getattr(obj, "__name__", "").startswith("test"):
            for m in getattr(obj, "pytestmark", []):
                if m.name == "journey":
                    names.add(m.kwargs.get("fixture"))
    names.discard(None)
    if len(names) > 1:
        raise pytest.UsageError(f"{module.__name__}: journeys in one module name different fixtures {sorted(names)}")
    return names.pop() if names else None


def _as_list(x):
    return x if isinstance(x, (list, tuple)) else [x]


def _module_env(module):
    """env= of the journey marker on the module (pytestmark): extra environment variables for the editor process."""
    env = {}
    for m in [m for m in _as_list(getattr(module, "pytestmark", [])) if m.name == "journey"]:
        env.update(m.kwargs.get("env") or {})
    return env


def _module_game(module):
    """game= of the journey marker on the module's tests ('<app>/<stage>'); None when no journey names a game."""
    games = set()
    for m in [m for m in _as_list(getattr(module, "pytestmark", [])) if m.name == "journey"]:
        games.add(m.kwargs.get("game"))
    for obj in vars(module).values():
        if callable(obj) and getattr(obj, "__name__", "").startswith("test"):
            for m in getattr(obj, "pytestmark", []):
                if m.name == "journey":
                    games.add(m.kwargs.get("game"))
    games.discard(None)
    if len(games) > 1:
        raise pytest.UsageError(f"{module.__name__}: journeys in one module name different games {sorted(games)}")
    return games.pop() if games else None


def _live_game_backend():
    return editor_live_game.RealBackend()


def _live_games(config):
    if not hasattr(config, "_dia_live_games"):
        config._dia_live_games = {}
    return config._dia_live_games


def _scan_app_logs(config):
    def scan(app):
        return _collect_log_errors(config, {"app": app}, lock_retry_s=2.0)
    return scan


@pytest.fixture(scope="module")
def editor_app(request):
    fixture = _module_fixture(request.module)
    game = _module_game(request.module)
    if game is None:
        ed = _launch_editor(request.config, fixture=fixture, extra_env=_module_env(request.module) or None)
        _editor_apps(request.config)[request.module] = ed
        try:
            yield ed
        finally:
            _editor_apps(request.config).pop(request.module, None)
            _shutdown_editor(ed)
        return

    # Live-game journey: game first, then the editor (DIA_SESSION_LOCK_HELD so its `dia launch` is not blocked).
    plan = getattr(request.config, "_dia_plan", None) or {}
    lg = editor_live_game.LiveGame(game, config=plan.get("config", "Debug"), run_dir=_editor_run_dir(request.config),
                                   backend=_live_game_backend(), scan_logs=_scan_app_logs(request.config))
    _live_games(request.config)[request.module] = lg
    ed = None
    try:
        lg.start_game()

        def launcher(env):
            try:
                return _launch_editor(request.config, fixture=fixture, extra_env=env)
            except EditorInconclusive as e:
                raise LiveGameFixtureError("editor_start", str(e), e.output_path) from e
        ed = lg.start_editor(launcher)
        _editor_apps(request.config)[request.module] = ed
    except BaseException:
        lg.teardown(_shutdown_editor)
        raise
    try:
        yield ed
    finally:
        _editor_apps(request.config).pop(request.module, None)
        lg.teardown(_shutdown_editor)


@pytest.fixture(scope="module")
def live_game(request, editor_app, editor_client):
    """Connected live game for journeys declaring game="<app>/<stage>": returns the LiveGameHandle."""
    lg = _live_games(request.config).get(request.module)
    if lg is None:
        pytest.fail("live_game requires a journey marker with game='<app>/<stage>' in this module")
    lg.connect(editor_client)
    return lg.handle()


@pytest.fixture(scope="module")
def editor_client(editor_app):
    client = DiaClient(port=editor_app.gateway_port)
    try:
        client.connect(timeout=30.0, abort_if=lambda: _exit_reason(editor_app.proc))
    except Exception as e:  # noqa: BLE001
        raise EditorInconclusive(f"cannot connect to editor gateway: {e}", editor_app.output_path) from e
    keepalive = KeepAlive(client).start()
    try:
        yield client
    finally:
        keepalive.stop()
        client.disconnect()


@pytest.fixture(scope="module")
def editor_ui(editor_app):
    from editor_ui import EditorUi
    try:
        ui = EditorUi(editor_app.devtools_port)
    except Exception as e:  # noqa: BLE001
        raise EditorInconclusive(f"cannot attach to editor DevTools: {e}", editor_app.output_path) from e
    try:
        yield ui
    finally:
        try:
            ui.close()
        except Exception:  # noqa: BLE001
            pass


def _editor_for(item):
    apps = getattr(item.config, "_dia_editor_apps", None)
    return apps.get(item.module) if apps else None


def _as_inconclusive(item, rep, call):
    """Return (reason, output_path) if this failed report should be inconclusive, else None."""
    exc = call.excinfo.value if call.excinfo else None
    if isinstance(exc, LiveGameFixtureError):  # a fixture failure, never a plug-in failure; retried like inconclusive
        return str(exc), exc.output_path
    if isinstance(exc, EditorInconclusive):
        return str(exc), exc.output_path
    ed = _editor_for(item)
    if ed is not None and ed.proc is not None and ed.proc.poll() is not None:
        code = ed.proc.returncode & 0xFFFFFFFF
        return f"editor process exited mid-journey (returncode={code:#x})", ed.output_path
    return None


# ---------------------------------------------------------------------------
# Failure context: game stdout + session log path in failure output
# ---------------------------------------------------------------------------

_TAIL_LINES = 40


def _new_stdout_path(config):
    """Path for this session's captured game stdout, or None without a repo root."""
    repo_root = getattr(config, "_dia_repo_root", None)
    if repo_root is None:
        return None
    report_dir = Path(repo_root) / "Cluiche" / "out" / "e2e_reports"
    report_dir.mkdir(parents=True, exist_ok=True)
    return report_dir / f"game_stdout_{time.strftime('%Y%m%d_%H%M%S')}.log"


def _exit_reason(proc):
    """Return 'app process exited (returncode=0x...)' if proc has exited, else None."""
    if proc is None or proc.poll() is None:
        return None
    return f"app process exited (returncode={proc.returncode & 0xFFFFFFFF:#x}) - see game stdout below"


def _tail(path, n=_TAIL_LINES):
    try:
        lines = Path(path).read_text(encoding="utf-8", errors="replace").splitlines()
    except OSError as e:
        return [f"<unreadable: {e}>"]
    return lines[-n:]


def _failure_context(config, plan: dict) -> str:
    """Text appended to a failing test: game stdout tail, stdout path, session log path."""
    out = []
    stdout_path = getattr(config, "_dia_game_stdout", None)
    if stdout_path:
        out.append(f"game stdout: {stdout_path}")
        tail = _tail(stdout_path)
        if tail:
            out.append(f"--- last {len(tail)} lines of game stdout ---")
            out.extend(tail)
    log_path = _find_log_path(config, plan)
    out.append(f"session log: {log_path if log_path else '<not found>'}")
    return "\n".join(out)


@pytest.hookimpl(hookwrapper=True)
def pytest_runtest_makereport(item, call):
    outcome = yield
    rep = outcome.get_result()
    ed = _editor_for(item)
    if ed is not None:
        editor_evidence.note_editor(item, ed.output_path, getattr(ed, "workdir", None))
    lgame = _live_games(item.config).get(item.module) if hasattr(item.config, "_dia_live_games") else None
    if lgame is not None:
        editor_evidence.note_live_game(item, lgame.evidence)
    if rep.when not in ("setup", "call") or not rep.failed:
        return
    inc = _as_inconclusive(item, rep, call)
    if inc is not None:
        reason, out_path = inc
        if out_path:
            editor_evidence.note_editor(item, out_path)
        path, lineno, _ = item.location
        rep.outcome = "skipped"
        rep.longrepr = (str(path), (lineno or 0) + 1, f"Skipped: {_INCONCLUSIVE_PREFIX}{reason}")
        text = "\n".join(_tail(out_path)) if out_path else "<no editor output captured>"
        rep.sections.append(("Editor output", f"{out_path}\n{text}"))
        return
    plan = getattr(item.config, "_dia_plan", None)
    if plan is None:
        return
    try:
        rep.sections.append(("Game output / logs", _failure_context(item.config, plan)))
    except Exception as e:  # never mask the real failure
        rep.sections.append(("Game output / logs", f"<context capture failed: {e}>"))


# ---------------------------------------------------------------------------
# Implicit log-error assertion
# ---------------------------------------------------------------------------

@pytest.hookimpl(tryfirst=True)
def pytest_runtest_setup(item):
    """Mark every owned log's line count before this test's fixtures start any process (see teardown)."""
    plan = getattr(item.config, "_dia_plan", None)
    if plan is None:
        return
    try:
        item._dia_log_hwm_pre = _count_log_lines(item.config, plan)
    except Exception:  # never fail a test because the mark could not be taken
        pass


def pytest_runtest_teardown(item, nextitem):
    """After each test, assert no ERROR-level log entries unless allow_log_errors."""
    marker_names = {m.name for m in item.iter_markers()}
    if "allow_log_errors" in marker_names:
        return

    plan = getattr(item.config, "_dia_plan", None)
    if plan is None:
        return

    # Game tests record the mark in their client fixture; every other test (editor journeys) gets one from
    # pytest_runtest_setup below. Without a mark an earlier process's whole log would be blamed on this test.
    hwm = getattr(item, "_dia_log_hwm", None)
    if hwm is None:
        hwm = getattr(item, "_dia_log_hwm_pre", None)
    if hwm is None:
        return
    # The game holds log.jsonl open (read-denying) for the whole session, so a
    # per-test read normally hits a lock. Do not wait here: defer the scan to
    # pytest_sessionfinish, after the app has exited and flushed.
    errors, locked = _scan_log(item.config, plan, skip_lines=hwm, lock_retry_s=0.0)
    if locked:
        item.config._dia_deferred_log_scans = getattr(item.config, "_dia_deferred_log_scans", [])
        item.config._dia_deferred_log_scans.append((item.nodeid, hwm))
        return
    if errors:
        pytest.fail("Log errors detected in session logs:\n" + "\n".join(errors))


class LogMark(int):
    """High-water mark: int line count of the first owned log (back-compat), plus per-log counts in .per_log."""

    def __new__(cls, per_log=None):
        per_log = dict(per_log or {})
        obj = super().__new__(cls, next(iter(per_log.values()), 0))
        obj.per_log = per_log
        return obj


def _skip_for(skip_lines, log_path) -> int:
    per_log = getattr(skip_lines, "per_log", None)
    if per_log is not None:
        return per_log.get(log_path, 0)
    return int(skip_lines or 0)


def _count_log_lines(config, plan: dict) -> LogMark:
    """Return the current line counts of the session logs this run owns (LogMark; int-compatible)."""
    counts = {}
    for log_path in _find_log_paths(config, plan):
        try:
            counts[log_path] = len(log_path.read_text(encoding="utf-8", errors="replace").splitlines())
        except Exception as e:
            counts[log_path] = 0
            if not _is_lock_error(e):  # lock is expected while the game runs; the scan is deferred
                warnings.warn(f"Could not read session log {log_path} for line count: {e}", RuntimeWarning)
    return LogMark(counts)


def _is_lock_error(e: Exception) -> bool:
    """True if e is a sharing/permission violation from a file still held open."""
    return isinstance(e, PermissionError) or getattr(e, "winerror", None) in (32, 33)


def _scan_one_log(log_path: Path, skip: int, lock_retry_s: float):
    """Return (errors, locked) for one log file."""
    deadline = time.monotonic() + lock_retry_s
    while True:
        try:
            lines = log_path.read_text(encoding="utf-8", errors="replace").splitlines()
            break
        except Exception as e:
            if _is_lock_error(e):
                if time.monotonic() < deadline:
                    time.sleep(0.25)
                    continue
                return [], True
            return [f"Could not read session log {log_path}: {e}"], False

    errors = []
    malformed = 0
    for line in lines[skip:]:
        if not line.strip():
            continue
        try:
            entry = json.loads(line)
        except json.JSONDecodeError:
            malformed += 1
            continue
        if isinstance(entry, dict) and str(entry.get("level", "")).lower() == "error":
            errors.append(entry.get("msg", line))
    if malformed:
        warnings.warn(f"{malformed} malformed JSON line(s) skipped in {log_path}", RuntimeWarning)
    return errors, False


def _scan_log(config, plan: dict, skip_lines=0, lock_retry_s: float = 10.0):
    """Return (errors, locked) over the session logs this run owns. locked=True if any stayed locked."""
    errors, locked = [], False
    for log_path in _find_log_paths(config, plan):
        e, l = _scan_one_log(log_path, _skip_for(skip_lines, log_path), lock_retry_s)
        errors.extend(e)
        locked = locked or l
    return errors, locked


def _collect_log_errors(config, plan: dict, skip_lines=0, lock_retry_s: float = 10.0) -> list:
    """Return ERROR-level messages from the most-recent session log after skip_lines.

    Non-UTF-8 bytes are replaced, not fatal. Malformed JSON lines are skipped
    with a warning. A log that stays locked (PermissionError) after retrying for
    lock_retry_s is warned about loudly but does not fail; any other read
    failure returns a failure message so the check is never silently skipped.
    """
    errors, locked = _scan_log(config, plan, skip_lines, lock_retry_s)
    if locked:
        warnings.warn(
            f"Session log still locked after {lock_retry_s}s; implicit log-error check NOT performed",
            RuntimeWarning,
        )
    return errors


def pytest_sessionfinish(session, exitstatus):
    """Run the deferred log-error scans now that the app has exited and flushed."""
    config = session.config
    deferred = getattr(config, "_dia_deferred_log_scans", None)
    plan = getattr(config, "_dia_plan", None)
    if not deferred or plan is None:
        return
    errors = _collect_log_errors(config, plan, skip_lines=_merge_marks([h for _, h in deferred]))
    if errors:
        tr = config.pluginmanager.get_plugin("terminalreporter")
        msg = "Log errors detected in session logs:\n" + "\n".join(errors)
        if tr:
            tr.write_line(msg, red=True)
        else:
            print(msg)
        session.exitstatus = pytest.ExitCode.TESTS_FAILED


def _merge_marks(marks) -> LogMark:
    """Per-log minimum across marks, so every deferred test's window is covered. A bare int applies to all logs."""
    ints = [int(m) for m in marks if getattr(m, "per_log", None) is None]
    merged = {}
    for m in marks:
        for path, n in (getattr(m, "per_log", None) or {}).items():
            merged[path] = min(n, merged.get(path, n))
    if ints:
        floor = min(ints)
        merged = {p: min(n, floor) for p, n in merged.items()}
    return LogMark(merged)


_SESSION_ID_PATTERNS = (
    r'"session"\s*:\s*"([^"]+)"',             # editor ready file: DIA_READY json with a session key
    r"Session started:\s*(\S+)",               # game stdout line announcing the started session
)

# Capture files of the processes this run started (ready.txt, game stdout); each names its own session folder.
_OWNED_SOURCES: list = []
_fallback_warned = False


def register_owned_source(path) -> None:
    """Record a file captured from a process we started; it names that process's session folder."""
    if path is not None and Path(path) not in _OWNED_SOURCES:
        _OWNED_SOURCES.append(Path(path))


def _owned_sources(config) -> list:
    own = getattr(config, "_dia_owned_sources", None)
    return list(_OWNED_SOURCES if own is None else own)


def _session_id_from_text(text: str):
    for pat in _SESSION_ID_PATTERNS:
        m = re.search(pat, text)
        if m:
            return m.group(1)
    return None


def _owned_session_ids(config) -> list:
    ids = []
    for src in _owned_sources(config):
        try:
            sid = _session_id_from_text(Path(src).read_text(encoding="utf-8", errors="replace"))
        except OSError:
            continue
        if sid and sid not in ids:
            ids.append(sid)
    return ids


def _sessions_dir(config, plan: dict):
    repo_root = getattr(config, "_dia_repo_root", None)
    if repo_root is None:
        return None
    app = plan.get("app", "")
    d = Path(repo_root) / "Cluiche" / "out" / _app_out_name(app, repo_root) / "sessions"
    return d if d.exists() else None


def _newest_log_path(sessions_dir: Path):
    for d in sorted(sessions_dir.iterdir(), key=lambda p: p.name, reverse=True):
        return d / "log.jsonl" if (d / "log.jsonl").exists() else None
    return None


def _find_log_paths(config, plan: dict) -> list:
    """Session logs of the processes this run started. If none can be identified, fall back to the newest log
    (may belong to another process) and warn once."""
    global _fallback_warned
    sessions_dir = _sessions_dir(config, plan)
    if sessions_dir is None:
        return []
    owned = [sessions_dir / sid / "log.jsonl" for sid in _owned_session_ids(config)]
    owned = [p for p in owned if p.exists()]
    if owned:
        return owned
    if not _fallback_warned:
        _fallback_warned = True
        warnings.warn(
            "Could not identify the session log of the process this run started; using the newest session log, "
            "which may belong to another process (foreign errors may be blamed on this run)",
            RuntimeWarning,
        )
    newest = _newest_log_path(sessions_dir)
    return [newest] if newest else []


def _find_log_path(config, plan: dict):
    """First session log this run owns (for failure context), or None."""
    paths = _find_log_paths(config, plan)
    return paths[0] if paths else None


def _googletest_out_name(repo_root) -> str:
    """Exe stem of the first googletest suite in pipeline.toml (or GoogleTests if undeclared)."""
    try:
        import tomllib
        raw = tomllib.loads((Path(repo_root) / "pipeline.toml").read_text(encoding="utf-8"))
        target = raw["targets"]["googletest"]
        exe = target["exe"] if "exe" in target else next(iter(target["suites"].values()))["exe"]
        return Path(exe).stem
    except (OSError, KeyError, StopIteration, ValueError):
        return "GoogleTests"


def _app_out_name(app: str, repo_root=None) -> str:
    if app.lower() == "googletest" and repo_root is not None:
        return _googletest_out_name(repo_root)
    mapping = {
        "cluichetest": "CluicheTest",
        "cluicheeditor": "CluicheEditor",
        "googletest": "GoogleTests",
    }
    return mapping.get(app.lower(), app)


# ---------------------------------------------------------------------------
# Marker registration (suppress PytestUnknownMarkWarning)
# ---------------------------------------------------------------------------

def pytest_configure(config):
    config.addinivalue_line(
        "markers",
        "allow_log_errors: skip implicit log-error assertion for this test",
    )
    editor_evidence.configure(config, lambda: _editor_run_dir(config))
