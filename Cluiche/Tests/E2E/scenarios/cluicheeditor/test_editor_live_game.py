"""Unit tests for editor_live_game (live-game-inspector-fixture AC1-3, AC5-7) with fake processes and clients (no game, no editor)."""
import json
import sys
import types
from pathlib import Path

import pytest

pytest_plugins = ["pytester"]
E2E_DIR = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(E2E_DIR))

import editor_live_game as lg  # noqa: E402


class FakeProc:
    def __init__(self, pid, exit_code=None):
        self.pid, self.returncode = pid, exit_code
        self.dead = exit_code is not None

    def poll(self):
        return self.returncode if self.dead else None

    def wait(self, timeout=None):
        return self.returncode


class FakeBackend:
    def __init__(self, log, port_free=True, game_exits=False, game_never_ready=False):
        self.log, self._port_free = log, port_free
        self.game_exits, self.game_never_ready = game_exits, game_never_ready
        self.killed, self.alive = [], set()
        self.game_proc = None
        self.game_quit = False

    def port_free(self, port):
        self.log.append("port_check")
        return self._port_free

    def start_game(self, app, stage, config, output_path):
        self.log.append(f"start_game {app} {stage}")
        self.game_proc = FakeProc(100, exit_code=3 if self.game_exits else None)
        self.alive.add(100)
        return self.game_proc

    def game_client(self, port):
        be = self

        class C:
            def connect(self, timeout=0, abort_if=None):
                be.log.append("game_connect")
                if be.game_exits and abort_if and abort_if():
                    raise ConnectionError("exited")
                if be.game_never_ready:
                    raise TimeoutError("no accept")

            def quit(self):
                be.game_quit = True
                be.log.append("game_quit")

            def disconnect(self):
                pass
        return C()

    def snapshot_tree(self, proc):
        return [proc.pid, proc.pid + 1]

    def kill_tree(self, proc):
        self.log.append(f"kill {proc.pid}")
        self.killed.append(proc.pid)
        proc.dead, proc.returncode = True, 1
        self.alive -= {proc.pid, proc.pid + 1}

    def pid_alive(self, pid):
        return pid in self.alive


class FakeEditor:
    def __init__(self, log, backend):
        self.log, self.backend = log, backend
        self.proc = FakeProc(200)
        backend.alive.update({200, 201})
        self.output_path = Path("editor_output.log")
        self.cleaned = False

    def quit(self, timeout=0):
        self.log.append("editor_quit")
        self.proc.dead, self.proc.returncode = True, 0
        self.backend.alive -= {200, 201}

    def cleanup(self):
        self.cleaned = True
        self.log.append("editor_cleanup")


class FakeGateway:
    """Editor gateway client: game_connection.get_state / connect."""
    def __init__(self, log, initial="connected", connects_after_connect=True, polls_until_connected=0):
        self.log, self.state, self.can_connect = log, initial, connects_after_connect
        self.polls_left = polls_until_connected
        self.commands = []

    def send_command(self, command, params=None, timeout=30.0):
        self.commands.append((command, params))
        if command == "game_connection.connect":
            self.log.append("connect_cmd")
            assert params == {"url": "ws://localhost:9002"}
            if self.can_connect:
                self.state = "connecting"
            return {}
        assert command == "game_connection.get_state"
        if self.state == "connecting":
            if self.polls_left <= 0:
                self.state = "connected"
            self.polls_left -= 1
        elif self.state == "disconnected" and self.can_connect is None:
            pass
        return {"state": self.state, "connected": self.state == "connected", "lastError": "boom" if self.state != "connected" else ""}


def make(log, *, gateway=None, editor_fails=False, backend=None, scan=None, connect_timeout=0.3, **bk):
    be = backend or FakeBackend(log, **bk)
    game = lg.LiveGame("cluichetest/ArenaTestStage", backend=be, connect_timeout=connect_timeout, game_ready_timeout=0.1,
                       scan_logs=scan)
    gw = gateway or FakeGateway(log)

    def launcher(env):
        log.append(f"editor_launch env={env}")
        if editor_fails:
            raise AssertionError("editor reported DIA_FAILED")
        return FakeEditor(log, be)

    def client_factory(ed):
        log.append("editor_client")
        return gw
    return game, be, gw, launcher, client_factory


# --- parse ---------------------------------------------------------------------------------------------------------

def test_parse_game():
    assert lg.parse_game("cluichetest/ArenaTestStage") == ("cluichetest", "ArenaTestStage")
    for bad in ("cluichetest", "/x", "x/", "a/b/c"):
        with pytest.raises(ValueError):
            lg.parse_game(bad)


# --- AC1/AC2: ordering and the auto-connect branch ----------------------------------------------------------------

def test_steps_run_in_spec_order_and_editor_gets_session_lock_env():
    log = []
    game, be, gw, launcher, cf = make(log)
    handle = game.bring_up(launcher, cf)
    assert game.events == ["port", "game_start", "game_ready", "editor_start", "connect", "connected"]
    assert log[:5] == ["port_check", "start_game cluichetest ArenaTestStage", "game_connect",
                       "editor_launch env={'DIA_SESSION_LOCK_HELD': '1'}", "editor_client"]
    assert handle["game"] == "cluichetest/ArenaTestStage" and handle["port"] == 9002 and handle["stage"] == "ArenaTestStage"
    assert handle.editor_client is gw and handle.game_proc is be.game_proc and handle.editor is not None
    assert handle.game_client is not None


def test_already_connected_makes_no_connect_call():
    log = []
    game, be, gw, launcher, cf = make(log, gateway=FakeGateway(log, initial="connected"))
    game.bring_up(launcher, cf)
    assert "game_connection.connect" not in [c for c, _ in gw.commands]


def test_connecting_state_also_makes_no_connect_call():
    log = []
    game, be, gw, launcher, cf = make(log, gateway=FakeGateway(log, initial="connecting", polls_until_connected=2))
    game.bring_up(launcher, cf)
    assert "game_connection.connect" not in [c for c, _ in gw.commands]


def test_disconnected_calls_connect_once_then_waits_for_connected():
    log = []
    game, be, gw, launcher, cf = make(log, gateway=FakeGateway(log, initial="disconnected", polls_until_connected=3))
    game.bring_up(launcher, cf)
    assert [c for c, _ in gw.commands].count("game_connection.connect") == 1
    assert gw.state == "connected"
    # connect command comes after the first get_state and before the polling to connected
    cmds = [c for c, _ in gw.commands]
    assert cmds[0] == "game_connection.get_state" and cmds[1] == "game_connection.connect"
    assert game.evidence["time_to_connected_s"] is not None


# --- AC6: failure attribution -------------------------------------------------------------------------------------

def _fails(game, launcher, cf):
    with pytest.raises(lg.LiveGameFixtureError) as ei:
        game.bring_up(launcher, cf)
    return ei.value


def test_port_busy_fails_at_port_without_starting_game():
    log = []
    game, be, gw, launcher, cf = make(log, port_free=False)
    err = _fails(game, launcher, cf)
    assert err.step == "port" and "9002" in str(err)
    assert not any(l.startswith("start_game") for l in log)


def test_game_exit_before_ready_is_game_start():
    log = []
    game, be, gw, launcher, cf = make(log, game_exits=True)
    err = _fails(game, launcher, cf)
    assert err.step == "game_start" and "0x3" in str(err)


def test_game_never_ready_is_game_ready():
    log = []
    game, be, gw, launcher, cf = make(log, game_never_ready=True)
    err = _fails(game, launcher, cf)
    assert err.step == "game_ready"
    assert not any(l.startswith("editor_launch") for l in log)


def test_start_game_exception_is_game_start():
    log = []
    game, be, gw, launcher, cf = make(log)
    be.start_game = lambda *a: (_ for _ in ()).throw(RuntimeError("'dia' not found on PATH"))
    err = _fails(game, launcher, cf)
    assert err.step == "game_start" and "dia" in str(err)


def test_editor_failure_is_editor_start():
    log = []
    game, be, gw, launcher, cf = make(log, editor_fails=True)
    err = _fails(game, launcher, cf)
    assert err.step == "editor_start" and "DIA_FAILED" in str(err)


def test_never_connects_is_connected_and_reports_last_error():
    log = []
    gw = FakeGateway(log, initial="disconnected", connects_after_connect=False)
    game, be, _, launcher, cf = make(log, gateway=gw)
    err = _fails(game, launcher, cf)
    assert err.step == "connected" and "lastError='boom'" in str(err)


def test_get_state_failing_is_connect():
    log = []
    gw = FakeGateway(log)
    gw.send_command = lambda *a, **k: (_ for _ in ()).throw(RuntimeError("unknown command"))
    game, be, _, launcher, cf = make(log, gateway=gw)
    err = _fails(game, launcher, cf)
    assert err.step == "connect"


def test_failure_publishes_step_for_evidence():
    import editor_checks
    log = []
    game, be, gw, launcher, cf = make(log, port_free=False)
    _fails(game, launcher, cf)
    assert editor_checks.current_step() == "live_game_fixture:port"
    editor_checks.reset_step()


# --- teardown -----------------------------------------------------------------------------------------------------

def test_teardown_after_success_stops_editor_then_game_and_verifies_trees():
    log = []
    game, be, gw, launcher, cf = make(log)
    game.bring_up(launcher, cf)
    res = game.teardown()
    assert log.index("editor_quit") < log.index("game_quit")
    assert res["survivors"] == [] and res["editor_stopped"] and res["game_stopped"]
    assert be.game_proc.poll() is not None  # the fake wrapper was killed because it ignored quit
    assert be.alive == set()


def test_teardown_after_connect_failure_kills_both():
    log = []
    gw = FakeGateway(log, initial="disconnected", connects_after_connect=False)
    game, be, _, launcher, cf = make(log, gateway=gw)
    _fails(game, launcher, cf)
    res = game.teardown()
    assert 100 in be.killed and res["survivors"] == []
    assert game.editor.cleaned
    assert log.index("editor_quit") < log.index("kill 100")


def test_teardown_after_editor_start_failure_still_kills_game():
    log = []
    game, be, gw, launcher, cf = make(log, editor_fails=True)
    _fails(game, launcher, cf)
    res = game.teardown()
    assert be.killed == [100] and res["survivors"] == []


def test_teardown_after_port_failure_is_a_noop():
    log = []
    game, be, gw, launcher, cf = make(log, port_free=False)
    _fails(game, launcher, cf)
    res = game.teardown()
    assert be.killed == [] and res["survivors"] == []


def test_teardown_reports_survivors_when_a_tree_member_lives():
    log = []
    game, be, gw, launcher, cf = make(log)
    game.bring_up(launcher, cf)
    be.pid_alive = lambda pid: pid == 101  # grandchild of the game survives
    res = game.teardown()
    assert res["survivors"] == ["game:101"] and res["game_stopped"] is False


def test_teardown_continues_when_editor_quit_raises():
    log = []
    game, be, gw, launcher, cf = make(log)
    game.bring_up(launcher, cf)
    res = game.teardown(stop_editor=lambda ed: (_ for _ in ()).throw(RuntimeError("quit blew up")))
    assert "quit blew up" in res["editor_error"]
    assert 100 in be.killed and 200 not in be.alive


# --- AC5: evidence ------------------------------------------------------------------------------------------------

def test_evidence_has_game_stage_port_time_and_log_scans():
    log, scanned = [], []

    def scan(app):
        scanned.append(app)
        return ["editor says bad"] if app == "cluicheeditor" else []
    game, be, gw, launcher, cf = make(log, scan=scan)
    game.bring_up(launcher, cf)
    game.teardown()
    ev = game.evidence
    assert (ev["game"], ev["stage"], ev["port"]) == ("cluichetest/ArenaTestStage", "ArenaTestStage", 9002)
    assert isinstance(ev["time_to_connected_s"], float)
    assert scanned == ["cluichetest", "cluicheeditor"]
    assert ev["game_log_errors"] == [] and ev["editor_log_errors"] == ["editor says bad"]


# --- AC3: no sleeps in the fixture -------------------------------------------------------------------------------

def test_fixture_source_has_no_sleep():
    src = (E2E_DIR / "editor_live_game.py").read_text(encoding="utf-8")
    assert "sleep(" not in src


# --- plugin integration: launch env, classification, retry, evidence ---------------------------------------------

def test_launch_game_passes_env_and_stage(monkeypatch, tmp_path):
    import plugin
    seen = {}

    def fake_popen(cmd, stdout=None, stderr=None, env=None):
        seen.update(cmd=cmd, env=env)
        return types.SimpleNamespace(pid=1)
    monkeypatch.setattr(plugin.subprocess, "Popen", fake_popen)
    monkeypatch.setattr(plugin.shutil, "which", lambda n: "dia.exe")
    plugin.launch_game("cluichetest", "Debug", stage="ArenaTestStage", extra_env={"DIA_SESSION_LOCK_HELD": "1"},
                       stdout_path=tmp_path / "o.log")
    assert seen["cmd"] == ["dia.exe", "launch", "cluichetest", "--config", "Debug", "--stage", "ArenaTestStage", "--automation"]
    assert seen["env"]["DIA_SESSION_LOCK_HELD"] == "1"


def test_launch_game_default_matches_app_launcher_behaviour(monkeypatch):
    import plugin
    seen = {}
    monkeypatch.setattr(plugin.subprocess, "Popen", lambda cmd, **kw: seen.update(cmd=cmd, kw=kw) or types.SimpleNamespace(pid=1))
    monkeypatch.setattr(plugin.shutil, "which", lambda n: "dia.exe")
    plugin.launch_game("cluichetest", "Debug")
    assert seen["cmd"] == ["dia.exe", "launch", "cluichetest", "--config", "Debug", "--automation"]
    assert seen["kw"].get("env") is None


CONFTEST = '''
import sys, types, pathlib
sys.path.insert(0, {e2e!r})
import plugin
from plugin import *
from plugin import editor_app, editor_client, editor_ui, live_game, pytest_runtest_makereport, pytest_configure, pytest_addoption
import editor_live_game as lgm

class Proc:
    pid = 5; returncode = None
    def poll(self): return None
    def wait(self, timeout=0): return 0

class Be:
    def port_free(self, p): return {port_free}
    def start_game(self, *a): return Proc()
    def game_client(self, port):
        class C:
            def connect(self, **kw): pass
            def quit(self): pass
            def disconnect(self): pass
        return C()
    def snapshot_tree(self, p): return [5]
    def kill_tree(self, p): pass
    def pid_alive(self, pid): return False

class FakeEditor:
    gateway_port = 1; devtools_port = 1
    def __init__(self, workdir=None, output_path=None, **kw):
        self.workdir, self.output_path = workdir, output_path
        self.proc = types.SimpleNamespace(returncode=None, poll=lambda: None, pid=0)
    def start(self): open(self.output_path, "w").write("x\\n")
    def wait_line(self, timeout=0): return 'DIA_READY {{}}'
    def quit(self, timeout=0): pass
    def cleanup(self): pass

class FakeClient:
    recent_commands = []
    def __init__(self, port=0): pass
    def connect(self, **kw): pass
    def disconnect(self): pass
    def send_command(self, cmd, params=None, timeout=0): return {{"state": "connected", "connected": True, "lastError": ""}}

plugin.EditorProcess = FakeEditor
plugin.DiaClient = FakeClient
plugin._editor_run_dir = lambda config: pathlib.Path({out!r})
plugin._live_game_backend = lambda: Be()
'''

JOURNEY = '''
import pytest
@pytest.mark.journey(plugin="applicationflowinspector", checks=[], game="cluichetest/ArenaTestStage")
def test_journey(live_game):
    assert live_game["stage"] == "ArenaTestStage"
'''


def _run(pytester, port_free, *args):
    out = pytester.path / "run"
    out.mkdir(exist_ok=True)
    ev = pytester.path / "evidence"
    pytester.makeconftest(CONFTEST.format(e2e=str(E2E_DIR), out=str(out), port_free=port_free))
    pytester.makepyfile(test_x=JOURNEY)
    result = pytester.runpytest_subprocess("-p", "no:cacheprovider", "--evidence-dir", str(ev), *args)
    reports = [json.loads(p.read_text(encoding="utf-8")) for p in ev.glob("*.json") if p.name != "run.json"]
    return result, reports


def test_journey_with_game_passes_and_evidence_records_live_game(pytester):
    result, reports = _run(pytester, True)
    result.assert_outcomes(passed=1)
    rep = reports[0]
    assert rep["game"] == "cluichetest/ArenaTestStage"
    lgev = rep["live_game"]
    assert (lgev["stage"], lgev["port"]) == ("ArenaTestStage", 9002)
    assert lgev["time_to_connected_s"] is not None and lgev["teardown"]["survivors"] == []


def test_fixture_failure_is_inconclusive_fixture_failure_not_failed_and_retried(pytester):
    result, reports = _run(pytester, False, "--retries", "1")
    rep = reports[0]
    assert rep["status"] == "inconclusive"
    assert len(rep["attempts"]) == 2  # fixture-stage failures are retried
    a = rep["attempts"][-1]
    assert "live-game fixture failure at step 'port'" in a["failure_message"]
    assert a["failing_step"] == "live_game_fixture:port"
