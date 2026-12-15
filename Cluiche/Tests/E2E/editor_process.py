"""Launch CluicheEditor under --automation through `dia launch` and wait for its readiness line.

The editor is a GUI exe, so its stdout does not reach `dia launch`'s terminal. The readiness line is read from
`--ready-file` (the second readiness sink) instead.
"""
import json
import os
import shutil
import socket
import subprocess
import tempfile
import time
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[3]
EDITOR_OUT = REPO_ROOT / "Cluiche" / "out" / "CluicheEditor"


def free_port() -> int:
    with socket.socket() as s:
        s.bind(("127.0.0.1", 0))
        return s.getsockname()[1]


class EditorProcess:
    def __init__(self, config="Debug", gateway_port=None, devtools_port=None, extra_env=None, automation=True,
                 workdir=None, output_path=None, project=None, cluicheproj=None):
        self.config = config
        self.gateway_port = gateway_port or free_port()
        self.devtools_port = devtools_port or free_port()
        if workdir is None:
            self.workdir = Path(tempfile.mkdtemp(prefix="editor_e2e_"))
            self._owns_workdir = True
        else:
            self.workdir = Path(workdir)
            self.workdir.mkdir(parents=True, exist_ok=True)
            self._owns_workdir = False
        self.output_path = Path(output_path) if output_path else None
        self._output_file = None
        self.cache_dir = self.workdir / "cef_cache"
        self.ready_file = self.workdir / "ready.txt"
        self.extra_env = extra_env or {}
        self.automation = automation
        self.project = project            # .diagame to open at start-up (dia launch --project)
        self.cluicheproj = cluicheproj    # .cluicheproj editor project file (dia launch --cluicheproj)
        self.proc = None

    def start(self):
        dia = shutil.which("dia")
        if dia is None:
            raise RuntimeError("'dia' not found on PATH")
        env = dict(os.environ)
        env.update(self.extra_env)
        cmd = [dia, "launch", "cluicheeditor", "--config", self.config]
        if self.automation:
            cmd += ["--automation", f"--gateway-port={self.gateway_port}", f"--devtools-port={self.devtools_port}",
                    f"--cef-cache={self.cache_dir}", f"--ready-file={self.ready_file}"]
        if self.project is not None:
            cmd += ["--project", str(self.project)]
        if self.cluicheproj is not None:
            cmd += ["--cluicheproj", str(self.cluicheproj)]
        if self.output_path is not None:
            self._output_file = open(self.output_path, "wb")
            sink = self._output_file
        else:
            sink = subprocess.PIPE
        self.proc = subprocess.Popen(cmd, stdout=sink, stderr=subprocess.STDOUT, env=env)
        return self

    def ready_lines(self):
        if not self.ready_file.exists():
            return []
        return [l for l in self.ready_file.read_text(encoding="utf-8").splitlines() if l.strip()]

    def wait_line(self, timeout=120.0):
        """First readiness line (DIA_READY or DIA_FAILED), or fail if the process dies / times out first."""
        deadline = time.time() + timeout
        while time.time() < deadline:
            lines = self.ready_lines()
            if lines:
                return lines[0]
            if self.proc.poll() is not None:
                lines = self.ready_lines()
                if lines:
                    return lines[0]
                raise AssertionError(f"editor exited (code {self.proc.returncode}) without a readiness line")
            time.sleep(0.25)
        raise AssertionError(f"no readiness line within {timeout}s")

    def wait_ready(self, timeout=120.0) -> dict:
        line = self.wait_line(timeout)
        assert line.startswith("DIA_READY "), line
        return json.loads(line[len("DIA_READY "):])

    def quit(self, timeout=20.0):
        from client import DiaClient
        if self.proc is not None and self.proc.poll() is None:
            try:
                c = DiaClient(port=self.gateway_port)
                c.connect(timeout=3.0)
                try:
                    c.quit()
                except Exception:
                    pass
                c.disconnect()
            except Exception:
                pass
            try:
                self.proc.wait(timeout=timeout)
            except subprocess.TimeoutExpired:
                self.kill()
        return self.proc.returncode if self.proc else None

    def kill(self):
        """Stop only the process tree this object started (dia launch + the editor under it)."""
        if self.proc is not None and self.proc.poll() is None:
            subprocess.run(["taskkill", "/PID", str(self.proc.pid), "/T", "/F"],
                           stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
            self.proc.wait(timeout=30)

    def cleanup(self):
        self.kill()
        if self._output_file is not None:
            self._output_file.close()
        if self._owns_workdir:
            shutil.rmtree(self.workdir, ignore_errors=True)
