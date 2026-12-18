"""Manual check (journey-checks-and-evidence AC4 + AC5): forced failures against the REAL editor.

Run:  python Cluiche/Tests/E2E/scripts/check_forced_journeys.py     (needs a built CluicheEditor; ~3 editor launches)

Runs the intentionally-red suite cluicheeditor/forced through `dia test e2e --no-build` and asserts on the JSON evidence:
  AC4  product failure, --retries 1          -> status failed, exactly 1 attempt (never retried)
  AC5a env failure (forced unready launch)   -> status inconclusive, 1 attempt
  AC5b same, --retries 1 (2nd launch normal) -> status flaky, 2 attempts [inconclusive, passed]
Exit 0 = all hold, 1 = an assertion failed, 2 = setup problem.
"""
import json
import os
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

REPO = Path(__file__).resolve().parents[4]
SUITE = "cluicheeditor/forced"


def run(scenario, retries, evidence, flag=None):
    env = dict(os.environ)
    env.pop("DIA_E2E_FORCE_UNREADY_ONCE", None)
    if flag:
        Path(flag).write_text("1")
        env["DIA_E2E_FORCE_UNREADY_ONCE"] = str(flag)
    cmd = ["dia", "test", "e2e", "--suite", SUITE, "--no-build", "--scenario", scenario,
           "--retries", str(retries), "--evidence-dir", str(evidence)]
    r = subprocess.run(cmd, cwd=str(REPO), env=env, capture_output=True, text=True, timeout=600, shell=shutil.which("dia") is None)
    reports = [p for p in Path(evidence).glob("*.json") if p.name != "run.json"]
    if len(reports) != 1:
        print(r.stdout[-3000:], r.stderr[-1000:])
        sys.exit(2)
    return json.loads(reports[0].read_text(encoding="utf-8")), r.returncode


def main():
    root = Path(tempfile.mkdtemp(prefix="forced_journeys_"))
    failures = []

    def check(name, rep, status, statuses):
        got = (rep["status"], [a["status"] for a in rep["attempts"]])
        ok = got == (status, statuses)
        print(f"{'OK  ' if ok else 'FAIL'} {name}: status={rep['status']} attempts={len(rep['attempts'])} {got[1]}")
        if not ok:
            failures.append(name)

    rep, _ = run("*forced_product_failure*", 1, root / "ac4")
    check("AC4 product failure --retries 1", rep, "failed", ["failed"])
    rep, _ = run("*forced_env_failure*", 0, root / "ac5a", flag=root / "flag_a")
    check("AC5a env failure", rep, "inconclusive", ["inconclusive"])
    rep, code = run("*forced_env_failure*", 1, root / "ac5b", flag=root / "flag_b")
    check("AC5b env failure --retries 1", rep, "flaky", ["inconclusive", "passed"])
    print(f"evidence: {root}")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
