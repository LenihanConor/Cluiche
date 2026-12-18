"""Editor journey coverage + stale judging (journey-checks-and-evidence, Task 7, AC6/AC7).

Static: plug-ins come from ``REGISTER_EDITOR_PLUGIN(Class, "TypeName")`` in the C++ sources; journeys come from
``pytest.mark.journey(plugin=...)`` found by ast in scenarios/cluicheeditor. No editor, no imports of tests.
A plug-in with no journey is ``missing`` unless listed in editor_known_gaps.json (pre-existing gaps only;
new or touched plug-ins must get a journey).

CLI: python -m editor_coverage coverage [--evidence-dir DIR] [--json]
     python -m editor_coverage stale --evidence-dir DIR [--head COMMIT]
"""
import argparse
import ast
import json
import re
import sys
from pathlib import Path

import editor_evidence

E2E_DIR = Path(__file__).resolve().parent
REPO_ROOT = E2E_DIR.parents[2]
KNOWN_GAPS_FILE = E2E_DIR / "editor_known_gaps.json"
SCENARIOS_DIR = E2E_DIR / "scenarios" / "cluicheeditor"
SOURCE_ROOTS = ("Dia", "Cluiche", "Draoi")
_REGISTER_RE = re.compile(r'^\s*REGISTER_EDITOR_PLUGIN\(\s*\w+\s*,\s*"([^"]+)"\s*\)', re.M)


def normalize(name):
    """Plug-in type names and journey ids meet on one key: lowercase, no Dia prefix, no Plugin/Editor suffix."""
    n = re.sub(r"[^a-z0-9]", "", str(name).lower())
    if n.startswith("dia") and len(n) > 3:
        n = n[3:]
    for suffix in ("plugin", "editor"):
        if n.endswith(suffix) and len(n) > len(suffix):
            n = n[: -len(suffix)]
    return n


def list_plugins(repo_root=REPO_ROOT, source_roots=SOURCE_ROOTS):
    found = set()
    for root in source_roots:
        base = Path(repo_root) / root
        if not base.is_dir():
            continue
        for path in base.rglob("*.cpp"):
            if "worktrees" in path.parts or "External" in path.parts:
                continue
            try:
                text = path.read_text(encoding="utf-8", errors="replace")
            except OSError:
                continue
            found.update(_REGISTER_RE.findall(text))
    return sorted(found)


def _marker_plugin(node):
    """plugin= string of a ``pytest.mark.journey(...)`` call node, else None."""
    if isinstance(node, ast.Call) and isinstance(node.func, ast.Attribute) and node.func.attr == "journey":
        for kw in node.keywords:
            if kw.arg == "plugin" and isinstance(kw.value, ast.Constant) and isinstance(kw.value.value, str):
                return kw.value.value
        if node.args and isinstance(node.args[0], ast.Constant) and isinstance(node.args[0].value, str):
            return node.args[0].value
    return None


def list_journey_plugins(scenarios_dir=SCENARIOS_DIR):
    """Set of plugin= values of every journey marker under scenarios_dir (static scan)."""
    found = set()
    for path in Path(scenarios_dir).rglob("*.py"):
        try:
            tree = ast.parse(path.read_text(encoding="utf-8"))
        except (OSError, SyntaxError):
            continue
        for node in ast.walk(tree):
            p = _marker_plugin(node)
            if p:
                found.add(p)
    return found


def load_known_gaps(path=KNOWN_GAPS_FILE):
    p = Path(path)
    if not p.exists():
        return {}
    return {e["plugin"]: e.get("reason", "") for e in json.loads(p.read_text(encoding="utf-8")).get("known_gaps", [])}


def compute_coverage(plugins, journey_plugins, known_gaps):
    """{missing, known_gaps, covered}: lists of plug-in type names (sorted)."""
    covered_keys = {normalize(j) for j in journey_plugins}
    gap_keys = {normalize(g) for g in known_gaps}
    out = {"missing": [], "known_gaps": [], "covered": []}
    for plugin in sorted(plugins):
        key = normalize(plugin)
        if key in covered_keys:
            out["covered"].append(plugin)
        elif key in gap_keys:
            out["known_gaps"].append(plugin)
        else:
            out["missing"].append(plugin)
    return out


def check_coverage(repo_root=REPO_ROOT, scenarios_dir=SCENARIOS_DIR, known_gaps_file=KNOWN_GAPS_FILE,
                   plugins=None, evidence_dir=None):
    """Coverage result; with evidence_dir, also records it (and the missing count) in that dir's run.json."""
    result = compute_coverage(plugins if plugins is not None else list_plugins(repo_root),
                              list_journey_plugins(scenarios_dir), load_known_gaps(known_gaps_file))
    if evidence_dir is not None:
        run_path = Path(evidence_dir) / "run.json"
        run = json.loads(run_path.read_text(encoding="utf-8")) if run_path.exists() else {}
        counts = run.setdefault("counts", {})
        counts[editor_evidence.MISSING] = len(result["missing"])
        run["coverage"] = result
        run_path.parent.mkdir(parents=True, exist_ok=True)
        run_path.write_text(json.dumps(run, indent=2), encoding="utf-8")
    return result


def judge_dir(evidence_dir, head_revision):
    """Judge every journey report in evidence_dir against head_revision.
    Returns {journeys: [{journey, status}], counts: {status: n}, stale: [journey ids]}."""
    journeys, counts, stale = [], {}, []
    for path in sorted(Path(evidence_dir).glob("*.json")):
        if path.name == "run.json":
            continue
        try:
            report = json.loads(path.read_text(encoding="utf-8"))
        except (OSError, ValueError):
            continue
        if not isinstance(report, dict) or "status" not in report:
            continue
        status = editor_evidence.judge(report, head_revision)
        jid = report.get("journey", path.stem)
        journeys.append({"journey": jid, "status": status})
        counts[status] = counts.get(status, 0) + 1
        if status == editor_evidence.STALE:
            stale.append(jid)
    return {"journeys": journeys, "counts": counts, "stale": stale}


def main(argv=None):
    ap = argparse.ArgumentParser(prog="editor_coverage")
    sub = ap.add_subparsers(dest="cmd", required=True)
    c = sub.add_parser("coverage")
    c.add_argument("--evidence-dir")
    c.add_argument("--json", action="store_true")
    s = sub.add_parser("stale")
    s.add_argument("--evidence-dir", required=True)
    s.add_argument("--head", help="commit to judge against (default: git HEAD)")
    args = ap.parse_args(argv)
    if args.cmd == "coverage":
        r = check_coverage(evidence_dir=args.evidence_dir)
        if args.json:
            print(json.dumps(r, indent=2))
        else:
            for k in ("missing", "known_gaps", "covered"):
                print(f"{k} ({len(r[k])}): {', '.join(r[k]) or '-'}")
        return 1 if r["missing"] else 0
    head = args.head or editor_evidence.collect_revision(REPO_ROOT)["commit"]
    r = judge_dir(args.evidence_dir, head)
    print(json.dumps(r, indent=2))
    return 0


if __name__ == "__main__":
    sys.exit(main())
