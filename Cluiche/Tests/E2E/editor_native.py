"""Native-command helpers for editor journeys (editor-journey-runner spec, "Reliability rules").

wait_native polls a DiaClient command until a predicate holds; KeepAlive pings the editor so the automation
heartbeat (default 30 s, EAU-006) does not trip during long UI waits.
"""
import threading
import time

POLL_INTERVAL_S = 0.05
KEEPALIVE_COMMAND = "dia.automation.list_checkpoints"


class NativeWaitTimeout(Exception):
    pass


def wait_native(client, command, predicate, timeout=10, params=None):
    """Run `command` every ~50 ms until predicate(result) is truthy; return that result.

    DiaClient.send_command raises (AutomationError) for failed or unknown commands, so exceptions are NOT fed to
    the predicate: the last exception is remembered and polling continues. Timeout raises NativeWaitTimeout naming
    the command and the last value (or last exception) seen.
    """
    deadline = time.monotonic() + timeout
    last = "<no reply>"
    while True:
        try:
            result = client.send_command(command, params)
            last = f"value {result!r}"
            if predicate(result):
                return result
        except Exception as e:  # noqa: BLE001 - keep polling, report in the timeout message
            last = f"exception {type(e).__name__}: {e}"
        if time.monotonic() >= deadline:
            break
        time.sleep(POLL_INTERVAL_S)
    raise NativeWaitTimeout(f"'{command}' did not satisfy the predicate within {timeout}s; last {last}")


class KeepAlive:
    """Background thread sending list_checkpoints every `interval` seconds. Use as a context manager or start()/stop().

    Client errors are swallowed. Stop is prompt (Event wait, not sleep). DiaClient.send_command is serialised by a
    lock so this thread cannot steal the main thread's command response.
    """

    def __init__(self, client, interval=10):
        self._client = client
        self._interval = interval
        self._stop = threading.Event()
        self._thread = None

    def start(self):
        if self._thread is None:
            self._stop.clear()
            self._thread = threading.Thread(target=self._run, daemon=True, name="EditorKeepAlive")
            self._thread.start()
        return self

    def _run(self):
        while not self._stop.wait(self._interval):
            try:
                self._client.send_command(KEEPALIVE_COMMAND, timeout=5.0)
            except Exception:  # noqa: BLE001
                pass

    def stop(self):
        self._stop.set()
        if self._thread is not None:
            self._thread.join(timeout=5.0)

    close = stop

    def __enter__(self):
        return self.start()

    def __exit__(self, *exc):
        self.stop()
