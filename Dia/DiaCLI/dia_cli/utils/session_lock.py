"""Repo-wide lock so only one dia build/run executes at a time.

Concurrent AI sessions share one repo, one DebugServer port and one set of
`sharedlibs` .lib files. A second session that builds or runs at the same time
sees LNK1104 or port clashes and tries to "fix" them. Instead it waits here, and
after a timeout it stops and tells the user.
"""
import contextlib
import json
import os
import time
from pathlib import Path

HELD_ENV = "DIA_SESSION_LOCK_HELD"
TIMEOUT_ENV = "DIA_LOCK_TIMEOUT"
DEFAULT_TIMEOUT = 600  # seconds (10 minutes)
DEFAULT_POLL = 2.0
EXIT_CODE_TIMEOUT = 75  # EX_TEMPFAIL


class SessionLockTimeout(Exception):
    """Another session held the lock for the whole timeout."""


def lock_path(repo_root) -> Path:
    return Path(repo_root) / "Cluiche" / "out" / "dia-session.lock"


def resolve_timeout(explicit) -> float:
    if explicit is not None:
        return explicit
    raw = os.environ.get(TIMEOUT_ENV)
    if raw:
        try:
            value = float(raw)
            if value > 0:
                return value
        except ValueError:
            pass
    return DEFAULT_TIMEOUT


def pid_alive(pid: int) -> bool:
    if pid <= 0:
        return False
    if os.name == "nt":
        import ctypes
        PROCESS_QUERY_LIMITED_INFORMATION = 0x1000
        STILL_ACTIVE = 259
        kernel32 = ctypes.windll.kernel32
        handle = kernel32.OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, False, pid)
        if not handle:
            return False
        try:
            code = ctypes.c_ulong()
            if not kernel32.GetExitCodeProcess(handle, ctypes.byref(code)):
                return True
            return code.value == STILL_ACTIVE
        finally:
            kernel32.CloseHandle(handle)
    try:
        os.kill(pid, 0)
    except ProcessLookupError:
        return False
    except PermissionError:
        return True
    return True


def _read(path: Path):
    try:
        return json.loads(path.read_text())
    except (OSError, ValueError):
        return None


def _try_create(path: Path, command: str) -> bool:
    path.parent.mkdir(parents=True, exist_ok=True)
    try:
        fd = os.open(str(path), os.O_CREAT | os.O_EXCL | os.O_WRONLY)
    except FileExistsError:
        return False
    with os.fdopen(fd, "w") as f:
        json.dump({"pid": os.getpid(), "command": command, "started": time.time()}, f)
    return True


def _describe(info: dict) -> str:
    started = info.get("started")
    when = time.strftime("%H:%M:%S", time.localtime(started)) if started else "?"
    return f"pid {info.get('pid')}, '{info.get('command', '?')}', started {when}"


@contextlib.contextmanager
def session_lock(repo_root, command: str, timeout=None, poll: float = DEFAULT_POLL, echo=print):
    """Hold the repo-wide dia lock for the duration of the block.

    Nested use (this process or a child dia it spawned) is a no-op, via HELD_ENV.
    """
    if os.environ.get(HELD_ENV):
        yield
        return

    path = lock_path(repo_root)
    limit = resolve_timeout(timeout)
    deadline = time.monotonic() + limit
    announced_for = None

    while not _try_create(path, command):
        info = _read(path)
        if info is None or not pid_alive(int(info.get("pid", 0) or 0)):
            echo(f"[dia] Removing stale session lock ({_describe(info) if info else 'unreadable'}).")
            with contextlib.suppress(OSError):
                path.unlink()
            continue
        if announced_for != info.get("pid"):
            announced_for = info.get("pid")
            echo(f"[dia] Waiting: another session is running dia ({_describe(info)}). "
                 f"This is not an error and there is nothing to fix; waiting for it to finish "
                 f"(up to {int(limit)}s).")
        if time.monotonic() >= deadline:
            raise SessionLockTimeout(
                f"Gave up after {int(limit)}s: another session is still running dia "
                f"({_describe(info)}). Do not try to fix this. Tell the user and ask whether to wait "
                f"longer (rerun with {TIMEOUT_ENV}=<seconds>).")
        time.sleep(poll)

    os.environ[HELD_ENV] = "1"
    try:
        yield
    finally:
        os.environ.pop(HELD_ENV, None)
        with contextlib.suppress(OSError):
            path.unlink()


def with_session_lock(command_name: str):
    """Decorator for click commands that take `ctx` first (use under @click.pass_context)."""
    import functools
    import click

    def deco(fn):
        @functools.wraps(fn)
        def wrapper(ctx, *args, **kwargs):
            from dia_cli.utils.repo_root import find_repo_root
            try:
                with session_lock(find_repo_root(__file__), command_name,
                                  echo=lambda m: click.echo(m, err=True)):
                    return fn(ctx, *args, **kwargs)
            except SessionLockTimeout as e:
                click.echo(f"[dia] {e}", err=True)
                ctx.exit(EXIT_CODE_TIMEOUT)
        return wrapper
    return deco
