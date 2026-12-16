"""Journey evidence for editor E2E tests (journey-checks-and-evidence, Task 1).

Tests marked ``@pytest.mark.journey(plugin=..., checks=[...], fixture=...)`` get a JSON evidence report in the
evidence dir, plus a ``run.json`` index at session finish. Pure Python, no new dependencies.

Retry rule: ``--retries N`` re-runs ONLY inconclusive attempts. A product failure is never retried into a pass,
and every attempt is kept (append-only), so a retry never erases the original failure.
"""
import hashlib
import json
import platform
import re
import subprocess
import time
from pathlib import Path

import pytest
from _pytest.runner import runtestprotocol

import editor_checks

PASSED = "passed"
FAILED = "failed"
FLAKY = "flaky"
INCONCLUSIVE = "inconclusive"
MISSING = "missing"
STALE = "stale"
SKIPPED = "skipped"  # test skipped itself for a non-environment reason
ALL_STATUSES = (PASSED, FAILED, FLAKY, INCONCLUSIVE, MISSING, STALE)

INCONCLUSIVE_PREFIX = "inconclusive: "
ARTIFACT_KEYS = ("screenshot", "dom_dump", "native_responses")


# ---------------------------------------------------------------------------
# Options / marker
# ---------------------------------------------------------------------------

def pytest_addoption(parser):
    group = parser.getgroup("editor-evidence")
    group.addoption("--evidence-dir", action="store", default=None,
                    help="Directory for journey evidence JSON (default: Cluiche/out/e2e_reports/editor/<run-id>/)")
    group.addoption("--retries", action="store", type=int, default=0,
                    help="Retry INCONCLUSIVE journey attempts up to N times (product failures are never retried)")
    _coverage_opt(group)


def _coverage_opt(parser_group):
    parser_group.addoption("--editor-coverage", action="store_true", default=False,
                           help="Run the plug-in journey coverage check; record missing in run.json, fail if any non-gap plug-in has no journey")


def configure(config, default_dir_factory=None):
    """Register the marker and the evidence collector (called from plugin.pytest_configure)."""
    config.addinivalue_line(
        "markers",
        "journey(plugin, checks, fixture, game): editor journey; produces a JSON evidence report")
    if config.pluginmanager.get_plugin("editor-evidence-collector") is None:
        config.pluginmanager.register(EvidenceCollector(config, default_dir_factory), "editor-evidence-collector")


# ---------------------------------------------------------------------------
# Helpers
# ---------------------------------------------------------------------------

def journey_id(nodeid):
    return re.sub(r"[^A-Za-z0-9_.-]+", "_", nodeid).strip("_")


def _git(args, cwd):
    try:
        r = subprocess.run(["git", *args], cwd=str(cwd), capture_output=True, text=True, timeout=30)
        return r.stdout if r.returncode == 0 else None
    except (OSError, subprocess.SubprocessError):
        return None


def collect_revision(repo_root):
    """{commit, dirty, diff_hash}: HEAD, whether the tree is dirty, sha256 of `git diff HEAD`."""
    commit = (_git(["rev-parse", "HEAD"], repo_root) or "").strip() or "unknown"
    diff = _git(["diff", "HEAD"], repo_root)
    status = _git(["status", "--porcelain"], repo_root)
    return {
        "commit": commit,
        "dirty": bool(status.strip()) if status is not None else None,
        "diff_hash": hashlib.sha256((diff or "").encode("utf-8", "replace")).hexdigest() if diff is not None else "unknown",
    }


def collect_environment(build_config=None):
    def best_effort(fn):
        try:
            v = fn()
            return v if v not in (None, "") else "unknown"
        except Exception:  # noqa: BLE001
            return "unknown"

    def scale():
        import ctypes
        return int(ctypes.windll.shcore.GetScaleFactorForDevice(0))

    return {
        "build_config": build_config or "unknown",
        "windows_build": best_effort(platform.version),
        "display_scale": best_effort(scale),
        "cef_version": "unknown",
    }


def judge(report, head_revision):
    """Status of an evidence report judged against head_revision (commit string or revision dict).

    Returns 'stale' when the report's revision differs from head_revision, else the report's own status."""
    if not isinstance(report, dict):
        report = json.loads(Path(report).read_text(encoding="utf-8"))
    rev = report.get("revision") or {}
    if isinstance(head_revision, dict):
        same = rev.get("commit") == head_revision.get("commit") and (
            "diff_hash" not in head_revision or rev.get("diff_hash") == head_revision.get("diff_hash"))
    else:
        same = rev.get("commit") == head_revision
    return report.get("status", "unknown") if same else STALE


def resolve_status(attempt_statuses):
    """Overall status from ordered per-attempt statuses."""
    last = attempt_statuses[-1]
    if last == PASSED and len(attempt_statuses) > 1:
        return FLAKY
    return last


def _classify(reports):
    """(status, message, failing_step, duration) for one attempt's setup/call/teardown reports."""
    duration = sum(getattr(r, "duration", 0.0) or 0.0 for r in reports)
    for r in reports:
        if r.skipped:
            reason = ""
            lr = r.longrepr
            if isinstance(lr, tuple) and len(lr) >= 3:
                reason = str(lr[2])
            else:
                reason = str(lr)
            if INCONCLUSIVE_PREFIX in reason:
                return INCONCLUSIVE, reason.split(INCONCLUSIVE_PREFIX, 1)[1], r.when, duration
            return SKIPPED, reason, r.when, duration
        if r.failed:
            text = getattr(r.longrepr, "reprcrash", None)
            msg = text.message if text is not None else str(r.longrepr)
            return FAILED, msg, r.when, duration
    return PASSED, None, None, duration


# ---------------------------------------------------------------------------
# Called from plugin.pytest_runtest_makereport
# ---------------------------------------------------------------------------

def note_editor(item, output_path=None, workdir=None):
    """Remember the editor log / session folder for the evidence report (first non-empty value wins)."""
    info = getattr(item, "_evidence_editor", None) or {"stdout_log": None, "session_folder": None}
    if output_path and not info["stdout_log"]:
        info["stdout_log"] = str(output_path)
    if workdir is None and output_path:
        workdir = Path(output_path).parent
    if workdir and not info["session_folder"]:
        info["session_folder"] = str(workdir)
    item._evidence_editor = info


def note_live_game(item, evidence):
    """Remember the live-game fixture's evidence dict (game, stage, port, time to connected, log scans, teardown).
    The dict is live: teardown fills it in after this call."""
    item._evidence_live_game = evidence


def add_artifact(item, kind, path):
    """For checks/screenshot code: attach an artifact path to the current attempt."""
    if kind not in ARTIFACT_KEYS:
        raise ValueError(f"unknown artifact kind {kind!r}")
    arts = getattr(item, "_evidence_artifacts", None)
    if arts is None:
        arts = item._evidence_artifacts = {}
    arts[kind] = str(path)


# ---------------------------------------------------------------------------
# Collector plugin
# ---------------------------------------------------------------------------

class EvidenceCollector:
    def __init__(self, config, default_dir_factory=None):
        self.config = config
        self._default_dir_factory = default_dir_factory
        self._dir = None
        self._revision = None
        self.journeys = []  # [{journey, status, report}]

    # -- paths ---------------------------------------------------------
    def evidence_dir(self):
        if self._dir is None:
            opt = self.config.getoption("--evidence-dir", default=None)
            if opt:
                d = Path(opt)
            elif self._default_dir_factory:
                d = Path(self._default_dir_factory())
            else:
                d = Path.cwd() / "evidence"
            d.mkdir(parents=True, exist_ok=True)
            self._dir = d
        return self._dir

    def _repo_root(self):
        root = getattr(self.config, "_dia_repo_root", None)
        if root:
            return Path(root)
        from editor_process import REPO_ROOT
        return Path(REPO_ROOT)

    def revision(self):
        if self._revision is None:
            self._revision = collect_revision(self._repo_root())
        return self._revision

    # -- artifacts (evidence only; nothing ever compares or gates on them) --
    @pytest.hookimpl(hookwrapper=True)
    def pytest_runtest_makereport(self, item, call):
        yield
        if call.when != "call" or item.get_closest_marker("journey") is None:
            return
        try:
            self._capture_artifacts(item, failed=call.excinfo is not None)
        except Exception as e:  # noqa: BLE001 - capture must never change the attempt status
            item._evidence_artifacts["capture_error"] = f"{type(e).__name__}: {e}"

    def _capture_artifacts(self, item, failed):
        fa = getattr(item, "funcargs", {}) or {}
        ui, ed = fa.get("editor_ui"), fa.get("editor_app")
        proc = getattr(ed, "proc", None)
        if ui is None or (proc is not None and proc.poll() is not None):
            return  # no live editor: artifacts stay null
        arts = item._evidence_artifacts
        jid = journey_id(item.nodeid)
        rel = Path("artifacts") / jid
        out = self.evidence_dir() / rel
        out.mkdir(parents=True, exist_ok=True)
        stem = f"attempt{getattr(item, '_evidence_attempt', 1)}"
        try:
            ui.screenshot(str(out / f"{stem}.png"))
            arts["screenshot"] = (rel / f"{stem}.png").as_posix()
        except Exception as e:  # noqa: BLE001
            arts["screenshot_error"] = f"{type(e).__name__}: {e}"
        if not failed:
            return
        marker = item.get_closest_marker("journey")
        try:
            ids = list(ui.plugins_in_use()) or ([marker.kwargs["plugin"]] if marker.kwargs.get("plugin") else [])
            dumps = {pid: ui.plugin(pid).dom_dump() for pid in ids}
            (out / f"{stem}.dom.json").write_text(json.dumps(dumps, indent=2), encoding="utf-8")
            arts["dom_dump"] = (rel / f"{stem}.dom.json").as_posix()
        except Exception as e:  # noqa: BLE001
            arts["dom_dump_error"] = f"{type(e).__name__}: {e}"
        client = fa.get("editor_client")
        if client is not None:
            try:
                (out / f"{stem}.native.json").write_text(
                    json.dumps(list(client.recent_commands), indent=2, default=repr), encoding="utf-8")
                arts["native_responses"] = (rel / f"{stem}.native.json").as_posix()
            except Exception as e:  # noqa: BLE001
                arts["native_responses_error"] = f"{type(e).__name__}: {e}"

    # -- protocol ------------------------------------------------------
    @pytest.hookimpl(tryfirst=True)
    def pytest_runtest_protocol(self, item, nextitem):
        marker = item.get_closest_marker("journey")
        if marker is None:
            return None
        retries = max(0, int(self.config.getoption("--retries", default=0) or 0))
        item.ihook.pytest_runtest_logstart(nodeid=item.nodeid, location=item.location)
        attempts = []
        while True:
            item._evidence_artifacts = {}
            item._evidence_attempt = len(attempts) + 1
            item._evidence_editor = None
            item._evidence_live_game = None
            editor_checks.reset_step()
            reports = runtestprotocol(item, nextitem=nextitem, log=False)
            status, message, step, duration = _classify(reports)
            if status in (FAILED, INCONCLUSIVE) and editor_checks.current_step():
                step = editor_checks.current_step()  # '<check>:<step>' beats the pytest phase name
            arts = {k: None for k in ARTIFACT_KEYS}
            arts.update(getattr(item, "_evidence_artifacts", None) or {})
            attempts.append({
                "attempt": len(attempts) + 1,
                "status": status,
                "duration_s": round(duration, 3),
                "failure_message": message,
                "failing_step": step,
                "artifacts": arts,
                "editor": getattr(item, "_evidence_editor", None) or {"stdout_log": None, "session_folder": None},
                "live_game": getattr(item, "_evidence_live_game", None),
            })
            for r in reports:
                item.ihook.pytest_runtest_logreport(report=r)
            # Only an inconclusive attempt may be retried; a product failure never is.
            if status == INCONCLUSIVE and len(attempts) <= retries:
                # fresh editor for the retry: tear down module-scoped fixtures too
                item.session._setupstate.teardown_exact(None)
                continue
            break
        self._write_report(item, marker, attempts)
        item.ihook.pytest_runtest_logfinish(nodeid=item.nodeid, location=item.location)
        return True

    def _write_report(self, item, marker, attempts):
        kw = marker.kwargs
        plan = getattr(self.config, "_dia_plan", None) or {}
        jid = journey_id(item.nodeid)
        editor = attempts[-1]["editor"]
        for a in reversed(attempts):  # prefer the latest attempt that located an editor
            if a["editor"]["stdout_log"]:
                editor = a["editor"]
                break
        live_game = next((a["live_game"] for a in reversed(attempts) if a.get("live_game")), None)
        for a in attempts:
            a.pop("editor", None)
            a.pop("live_game", None)
        build_config = plan.get("config")
        report = {
            "journey": jid,
            "nodeid": item.nodeid,
            "plugin": kw.get("plugin"),
            "checks": list(kw.get("checks") or []),
            "fixture": kw.get("fixture"),
            "game": kw.get("game"),
            "live_game": live_game,
            "revision": self.revision(),
            "config": {"build_config": build_config or "unknown",
                       "app": plan.get("app", "unknown"),
                       "retries": int(self.config.getoption("--retries", default=0) or 0)},
            "environment": collect_environment(build_config),
            "status": resolve_status([a["status"] for a in attempts]),
            "attempts": attempts,
            "editor": editor,
        }
        path = self.evidence_dir() / f"{jid}.json"
        path.write_text(json.dumps(report, indent=2), encoding="utf-8")
        self.journeys.append({"journey": jid, "status": report["status"], "report": path.name})

    def pytest_sessionfinish(self, session, exitstatus):
        if self.config.getoption("--editor-coverage", default=False):
            self._write_run()
            import editor_coverage
            cov = editor_coverage.check_coverage(evidence_dir=self.evidence_dir())
            if cov["missing"]:
                session.exitstatus = 1
            return
        self._write_run()

    def _write_run(self):
        if not self.journeys:
            return
        counts = {s: 0 for s in ALL_STATUSES}
        for j in self.journeys:
            counts[j["status"]] = counts.get(j["status"], 0) + 1
        d = self.evidence_dir()
        run = {
            "run_id": d.name,
            "finished": time.strftime("%Y-%m-%dT%H:%M:%S"),
            "revision": self.revision(),
            "counts": counts,
            "total": len(self.journeys),
            "journeys": self.journeys,
        }
        (d / "run.json").write_text(json.dumps(run, indent=2), encoding="utf-8")
