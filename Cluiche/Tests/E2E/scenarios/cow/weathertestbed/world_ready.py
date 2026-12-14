"""Shared waits for the WeatherTestbed e2e tests.

A baked bundle import blocks SimPU for 0.4-1.5 s per frame while it loads, so a sim-hosted command issued during the load can
hit the 2 s sim-hosted request timeout. Wait for the world to be ready before the first command, and retry (only) on that
timeout for commands issued during or just after the load.
"""
import time

from client import AutomationError

DEFAULT_TIMEOUT_S = 90.0


def send_with_retry(c, cmd, args=None, timeout_s=DEFAULT_TIMEOUT_S):
    """send_command, retried only on an AutomationError 'sim timeout', until the overall deadline. Other errors raise at once."""
    deadline = time.time() + timeout_s
    while True:
        try:
            return c.send_command(cmd, args) if args is not None else c.send_command(cmd)
        except AutomationError as e:
            if "sim timeout" not in str(e) or time.time() >= deadline:
                raise
            time.sleep(0.25)


def wait_world_ready(c, timeout_s=DEFAULT_TIMEOUT_S):
    """Blocks until the bundle is loaded (idle, bundle named) and the weather stage is ready. Returns cow.world.status."""
    deadline = time.time() + timeout_s
    last = None
    while time.time() < deadline:
        try:
            world = c.send_command("cow.world.status")
            last = world
            if world.get("loadState") == "idle" and world.get("bundle") not in (None, "none"):
                if c.send_command("cow.worldstep.status").get("ready") is True:
                    return world
        except AutomationError as e:
            last = str(e)   # commands register once the module has started; sim timeouts happen mid-load
        time.sleep(0.25)
    raise AssertionError(f"world ready not reached within {timeout_s}s (last={str(last)[:400]})")
