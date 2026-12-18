"""Manual check (editor-journey-runner AC4): Ctrl+C on `dia test e2e` leaves no editor / CEF processes behind.

Run:  python Cluiche/Tests/E2E/scripts/check_ctrl_c_cleanup.py [--suite cluicheeditor/default] [--sigbreak]

Starts `dia test e2e --suite <suite> --no-build` in its own hidden console, waits (bounded) for the run's editor to
write DIA_READY, then delivers a real console Ctrl+C to that console (a helper attaches to it and calls
GenerateConsoleCtrlEvent; --sigbreak sends CTRL_BREAK instead). Then waits for the wrapper to exit and fails if any
process whose command line mentions this run's cef-cache dir (or a CluicheEditor.exe that was not running before)
is still alive. Not run by any suite. Exit 0 = clean, 1 = survivors, 2 = setup problem.
"""
import argparse
import json
import os
import shutil
import subprocess
import sys
import time
from pathlib import Path

REPO = Path(__file__).resolve().parents[4]
REPORTS = REPO / "Cluiche" / "out" / "e2e_reports" / "editor"
PS = shutil.which("pwsh") or shutil.which("powershell") or r"C:\Windows\System32\WindowsPowerShell\v1.0\powershell.exe"
READY_TIMEOUT_S = 120
EXIT_TIMEOUT_S = 60

SENDER = r'''
import ctypes, sys
k = ctypes.windll.kernel32
pid, ev = int(sys.argv[1]), int(sys.argv[2])
k.FreeConsole()
if not k.AttachConsole(pid): sys.exit("AttachConsole failed %d" % ctypes.get_last_error())
k.SetConsoleCtrlHandler(None, True)      # ignore the event in this helper
if not k.GenerateConsoleCtrlEvent(ev, 0): sys.exit("GenerateConsoleCtrlEvent failed")
import time; time.sleep(1)
'''


# A parent that started with Ctrl+C disabled (CI shells, some agents) passes the "ignore" flag to children, so the
# wrapper would never see the event. This launcher re-enables Ctrl+C, then runs the real command and stays alive.
LAUNCHER = ("import ctypes,subprocess,sys\n"
            "ctypes.windll.kernel32.SetConsoleCtrlHandler(None, False)\n"
            "p = subprocess.Popen(sys.argv[1:])\n"
            "while True:\n"
            "    try: sys.exit(p.wait())\n"
            "    except KeyboardInterrupt: pass\n")


def processes():
    ps = ("Get-CimInstance Win32_Process | Where-Object { $_.Name -match 'CluicheEditor|msedgewebview2|cef|dia' } | "
          "Select-Object ProcessId,Name,CommandLine | ConvertTo-Json -Compress")
    out = subprocess.run([PS, "-NoProfile", "-Command", ps], capture_output=True, text=True).stdout.strip()
    if not out:
        return []
    data = json.loads(out)
    return data if isinstance(data, list) else [data]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--suite", default="cluicheeditor/default")
    ap.add_argument("--sigbreak", action="store_true")
    a = ap.parse_args()

    before_runs = set(p.name for p in REPORTS.iterdir()) if REPORTS.exists() else set()
    before_editors = {p["ProcessId"] for p in processes() if p["Name"] == "CluicheEditor.exe"}
    log = open(REPO / "Cluiche" / "out" / "ctrl_c_check_wrapper.log", "wb")
    wrapper = subprocess.Popen([sys.executable, "-c", LAUNCHER, "dia", "test", "e2e", "--suite", a.suite, "--no-build"], stdout=log,
                               stderr=subprocess.STDOUT, creationflags=subprocess.CREATE_NO_WINDOW)
    print(f"wrapper pid {wrapper.pid}")
    run_dir = None
    deadline = time.monotonic() + READY_TIMEOUT_S
    while time.monotonic() < deadline and run_dir is None:
        if wrapper.poll() is not None:
            print("wrapper exited before the editor was ready"); return 2
        if REPORTS.exists():
            for d in REPORTS.iterdir():
                r = d / "ready.txt"
                if d.name not in before_runs and r.exists() and "DIA_READY" in r.read_text(errors="ignore"):
                    run_dir = d
                    break
        time.sleep(0.25)
    if run_dir is None:
        subprocess.run(["taskkill", "/PID", str(wrapper.pid), "/T", "/F"], capture_output=True)
        print("editor never became ready"); return 2
    print(f"editor ready in {run_dir.name}; sending {'CTRL_BREAK' if a.sigbreak else 'CTRL_C'}")
    sent = subprocess.run([sys.executable, "-c", SENDER, str(wrapper.pid), "1" if a.sigbreak else "0"],
                          capture_output=True, text=True)
    if sent.returncode:
        print("could not send event:", sent.stderr.strip()); subprocess.run(
            ["taskkill", "/PID", str(wrapper.pid), "/T", "/F"], capture_output=True); return 2
    wrapper_hung = False
    try:
        wrapper.wait(timeout=EXIT_TIMEOUT_S)
        print(f"wrapper exited code {wrapper.returncode}")
    except subprocess.TimeoutExpired:
        wrapper_hung = True
        print(f"FAIL: wrapper still alive {EXIT_TIMEOUT_S}s after the interrupt (Ctrl+C not honoured)")
    time.sleep(3)           # let orphaned children finish dying
    cache = str(run_dir / "cef_cache").lower()
    left = [p for p in processes() if (p["CommandLine"] and cache in p["CommandLine"].lower())
            or (p["Name"] == "CluicheEditor.exe" and p["ProcessId"] not in before_editors)]
    for p in left:
        print("SURVIVOR", p["ProcessId"], p["Name"], (p["CommandLine"] or "")[:160])
    if wrapper_hung:
        subprocess.run(["taskkill", "/PID", str(wrapper.pid), "/T", "/F"], capture_output=True)
    if left or wrapper_hung:
        for p in left:                      # only processes proven to belong to this run
            subprocess.run(["taskkill", "/PID", str(p["ProcessId"]), "/T", "/F"], capture_output=True)
        print("FAIL: survivors or hung wrapper (killed now)"); return 1
    print("PASS: no editor/CEF processes survive"); return 0


if __name__ == "__main__":
    sys.exit(main())
