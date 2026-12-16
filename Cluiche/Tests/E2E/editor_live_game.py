"""Live-game fixture for inspector journeys (live-game-inspector-fixture spec, Feature 2 of EditorAutomation).

A journey declares ``game="<app>/<stage>"`` on its ``journey`` marker. The fixture starts that game, starts the
editor, connects the editor to the game with no UI clicks and returns only once ``game_connection.get_state``
reports connected. Order:

  1 port        9002 must be free
  2 game_start  ``dia launch <app> --stage <stage> --automation`` (DIA_SESSION_LOCK_HELD=1)
  3 game_ready  a DiaClient connects to ws://localhost:9002 (bounded)
  4 editor_start  editor under --automation (DIA_SESSION_LOCK_HELD=1), DIA_READY
  5 connect     game_connection.connect only when get_state is "disconnected" (the editor auto-connects at load)
  6 connected   poll get_state until connected (bounded; lastError reported on timeout)

Every wait is a bounded poll (EVR-002, no fixed sleeps). A failure raises LiveGameFixtureError naming the step;
plugin.py reports it as inconclusive ("fixture failure"), so it is never a plug-in failure and the --retries rule
(inconclusive only) applies to it. Teardown (editor, then game, then both process trees verified gone) always runs.
"""
import os
import shutil
import socket
import subprocess
import time
from pathlib import Path

from editor_native import NativeWaitTimeout, wait_native

GAME_PORT = 9002
GAME_URL = f"ws://localhost:{GAME_PORT}"
SESSION_LOCK_ENV = {"DIA_SESSION_LOCK_HELD": "1"}
GAME_READY_TIMEOUT_S = 60.0
CONNECT_TIMEOUT_S = 30.0
EDITOR_READY_TIMEOUT_S = 60.0
STEPS = ("port", "game_start", "game_ready", "editor_start", "connect", "connected")
FIXTURE_PREFIX = "live-game fixture failure at step '{step}': {message}"
CONNECTION_STATE_CMD = "game_connection.get_state"
CONNECT_CMD = "game_connection.connect"


class LiveGameFixtureError(Exception):
    """The live-game fixture could not provide a connected game. ``step`` is one of STEPS."""

    def __init__(self, step, message, output_path=None):
        super().__init__(FIXTURE_PREFIX.format(step=step, message=message))
        self.step = step
        self.detail = message
        self.output_path = output_path


def parse_game(spec):
    """'cluichetest/ArenaTestStage' -> ('cluichetest', 'ArenaTestStage')."""
    app, sep, stage = str(spec).partition("/")
    if not sep or not app or not stage or "/" in stage:
        raise ValueError(f"game={spec!r} must be '<app>/<stage>'")
    return app, stage


# ---------------------------------------------------------------------------
# Real backend (process / socket plumbing). Tests substitute a fake with the same methods.
# ---------------------------------------------------------------------------

def _pid_alive(pid):
    r = subprocess.run(["tasklist", "/FI", f"PID eq {pid}", "/NH"], capture_output=True, text=True)
    return str(pid) in r.stdout


def _descendants(pid):
    """Best-effort child/grandchild PIDs of pid (PowerShell CIM); [] when unavailable."""
    script = ("$all=Get-CimInstance Win32_Process|Select ProcessId,ParentProcessId;"
              f"$q=@({pid});$out=@();while($q.Count){{$p=$q[0];$q=$q[1:];"
              "$k=$all|?{$_.ParentProcessId -eq $p};foreach($c in $k){$out+=$c.ProcessId;$q+=$c.ProcessId}};$out")
    try:
        r = subprocess.run(["powershell", "-NoProfile", "-Command", script], capture_output=True, text=True, timeout=30)
        return [int(x) for x in r.stdout.split() if x.strip().isdigit()]
    except (OSError, subprocess.SubprocessError, ValueError):
        return []


class RealBackend:
    def port_free(self, port):
        with socket.socket() as s:
            return s.connect_ex(("127.0.0.1", port)) != 0

    def start_game(self, app, stage, config, output_path):
        """Reuses plugin.launch_game (the app_launcher Popen), with the session-lock env and a stage."""
        import plugin
        return plugin.launch_game(app, config, stage=stage, extra_env=SESSION_LOCK_ENV, stdout_path=output_path)

    def game_client(self, port):
        from client import DiaClient
        return DiaClient(port=port)

    def snapshot_tree(self, proc):
        return [proc.pid] + _descendants(proc.pid)

    def kill_tree(self, proc):
        import plugin
        plugin._kill_tree(proc)

    def pid_alive(self, pid):
        return _pid_alive(pid)


# ---------------------------------------------------------------------------
# The fixture
# ---------------------------------------------------------------------------

class LiveGame:
    def __init__(self, game, *, config="Debug", port=GAME_PORT, run_dir=None, backend=None,
                 game_ready_timeout=GAME_READY_TIMEOUT_S, connect_timeout=CONNECT_TIMEOUT_S, scan_logs=None):
        self.game = game
        self.app, self.stage = parse_game(game)
        self.config, self.port = config, port
        self.run_dir = Path(run_dir) if run_dir else None
        self.backend = backend or RealBackend()
        self.game_ready_timeout = game_ready_timeout
        self.connect_timeout = connect_timeout
        self.scan_logs = scan_logs            # callable(app) -> list[str] of ERROR messages; None = not scanned
        self.game_proc = self.game_client = self.editor = self.editor_client = None
        self.game_stdout = (self.run_dir / "game_stdout.log") if self.run_dir else None
        self.step = None                      # last step started / failed
        self.events = []                      # ordered step log (also used by the unit tests)
        self.evidence = {"game": game, "app": self.app, "stage": self.stage, "port": port,
                         "time_to_connected_s": None, "game_log_errors": None, "editor_log_errors": None,
                         "game_stdout_log": str(self.game_stdout) if self.game_stdout else None,
                         "teardown": None}
        self._t0 = None
        self._pids = {}

    # -- steps ---------------------------------------------------------
    def _begin(self, step):
        self.step = step
        self.events.append(step)
        try:  # published for the evidence report's failing_step
            import editor_checks
            editor_checks._state["check"], editor_checks._state["step"] = "live_game_fixture", step
        except Exception:  # noqa: BLE001
            pass

    def _fail(self, step, message, output_path=None):
        raise LiveGameFixtureError(step, message, output_path or self.game_stdout)

    def start_game(self):
        """Steps 1-3: port pre-check, launch, wait for the WebSocket accept."""
        self._t0 = time.monotonic()
        self._begin("port")
        if not self.backend.port_free(self.port):
            self._fail("port", f"port {self.port} is already in use (another game or a stale process); "
                               f"live-game journeys run one at a time")
        self._begin("game_start")
        try:
            self.game_proc = self.backend.start_game(self.app, self.stage, self.config, self.game_stdout)
        except Exception as e:  # noqa: BLE001
            self._fail("game_start", f"could not start {self.app}/{self.stage}: {type(e).__name__}: {e}")
        self._pids["game"] = self.backend.snapshot_tree(self.game_proc)
        self._begin("game_ready")
        self.game_client = self.backend.game_client(self.port)
        try:
            self.game_client.connect(timeout=self.game_ready_timeout, abort_if=self._game_exit_reason)
        except Exception as e:  # noqa: BLE001
            exited = self._game_exit_reason()
            self._fail("game_start" if exited else "game_ready",
                       f"{exited or 'game never accepted a connection'} ({type(e).__name__}: {e})")
        self._pids["game"] = self.backend.snapshot_tree(self.game_proc)
        return self

    def _game_exit_reason(self):
        code = self.game_proc.poll() if self.game_proc is not None else None
        if code is None:
            return None
        return f"game process exited before it was ready (returncode={code & 0xFFFFFFFF:#x})"

    def start_editor(self, launcher):
        """Step 4. launcher(extra_env) -> started, ready editor (raises on failure)."""
        self._begin("editor_start")
        try:
            self.editor = launcher(dict(SESSION_LOCK_ENV))
        except Exception as e:  # noqa: BLE001
            self._fail("editor_start", f"{type(e).__name__}: {e}", getattr(e, "output_path", None))
        self._pids["editor"] = self.backend.snapshot_tree(self.editor.proc) if getattr(self.editor, "proc", None) else []
        return self.editor

    def connect(self, editor_client):
        """Steps 5-6 over the editor gateway. Returns the time to connected in seconds."""
        self.editor_client = editor_client
        self._begin("connect")
        try:
            state = editor_client.send_command(CONNECTION_STATE_CMD)
        except Exception as e:  # noqa: BLE001
            self._fail("connect", f"{CONNECTION_STATE_CMD} failed: {type(e).__name__}: {e}", self._editor_out())
        if state.get("state") == "disconnected":
            try:
                editor_client.send_command(CONNECT_CMD, {"url": GAME_URL})
            except Exception as e:  # noqa: BLE001
                self._fail("connect", f"{CONNECT_CMD} {GAME_URL} failed: {type(e).__name__}: {e}", self._editor_out())
        self._begin("connected")
        try:
            wait_native(editor_client, CONNECTION_STATE_CMD, lambda r: r.get("state") == "connected",
                        timeout=self.connect_timeout)
        except NativeWaitTimeout as e:
            last = self._last_state()
            self._fail("connected", f"editor never connected to {GAME_URL} within {self.connect_timeout}s "
                                    f"(lastError={last.get('lastError')!r}; {e})", self._editor_out())
        self.evidence["time_to_connected_s"] = round(time.monotonic() - self._t0, 3)
        return self.evidence["time_to_connected_s"]

    def _last_state(self):
        try:
            return self.editor_client.send_command(CONNECTION_STATE_CMD) or {}
        except Exception:  # noqa: BLE001
            return {}

    def _editor_out(self):
        return getattr(self.editor, "output_path", None)

    def bring_up(self, launcher, client_factory):
        """All steps in order; client_factory(editor) -> connected editor-gateway client."""
        self.start_game()
        ed = self.start_editor(launcher)
        try:
            client = client_factory(ed)
        except Exception as e:  # noqa: BLE001
            self._fail("editor_start", f"cannot connect to the editor gateway: {type(e).__name__}: {e}",
                       self._editor_out())
        self.connect(client)
        return self.handle()

    def handle(self):
        return LiveGameHandle(editor_client=self.editor_client, game_client=self.game_client,
                              editor=self.editor, game_proc=self.game_proc,
                              info={k: self.evidence[k] for k in ("game", "app", "stage", "port")},
                              evidence=self.evidence)

    # -- teardown ------------------------------------------------------
    def teardown(self, stop_editor=None):
        """Editor first, then the game, then verify both trees are gone. Never raises; result in evidence."""
        result = {"editor_stopped": None, "game_stopped": None, "survivors": []}
        if self.editor is not None:
            try:
                (stop_editor or self._default_stop_editor)(self.editor)
            except Exception as e:  # noqa: BLE001
                result["editor_error"] = f"{type(e).__name__}: {e}"
            self._ensure_dead(getattr(self.editor, "proc", None))
        if self.game_client is not None:
            try:
                self.game_client.quit()
            except Exception:  # noqa: BLE001
                pass
            try:
                self.game_client.disconnect()
            except Exception:  # noqa: BLE001
                pass
        if self.game_proc is not None:
            try:
                self.game_proc.wait(timeout=5.0)
            except Exception:  # noqa: BLE001
                pass
            self._ensure_dead(self.game_proc)
        for who in ("editor", "game"):
            for pid in self._pids.get(who, []):
                if self.backend.pid_alive(pid):
                    result["survivors"].append(f"{who}:{pid}")
        result["editor_stopped"] = self.editor is None or "editor" not in {s.split(":")[0] for s in result["survivors"]}
        result["game_stopped"] = self.game_proc is None or "game" not in {s.split(":")[0] for s in result["survivors"]}
        self.evidence["teardown"] = result
        if self.scan_logs is not None and self.game_client is not None:
            for key, app in (("game_log_errors", self.app), ("editor_log_errors", "cluicheeditor")):
                try:
                    self.evidence[key] = list(self.scan_logs(app))
                except Exception as e:  # noqa: BLE001
                    self.evidence[key] = [f"<scan failed: {type(e).__name__}: {e}>"]
        return result

    @staticmethod
    def _default_stop_editor(ed):
        try:
            ed.quit(timeout=10.0)
        finally:
            ed.cleanup()

    def _ensure_dead(self, proc):
        if proc is not None and proc.poll() is None:
            self.backend.kill_tree(proc)


class LiveGameHandle:
    """What the journey receives: both clients, both processes and the game info."""

    def __init__(self, editor_client, game_client, editor, game_proc, info, evidence):
        self.editor_client, self.game_client = editor_client, game_client
        self.editor, self.game_proc = editor, game_proc
        self.info, self.evidence = info, evidence

    def __getitem__(self, key):
        return self.info[key]
