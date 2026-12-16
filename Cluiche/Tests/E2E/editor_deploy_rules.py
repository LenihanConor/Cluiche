"""Editor plug-in deploy-rule check (EditorAutomation F7 plugin-smoke-journeys, Task 1, AC3).

Static, no editor: every plug-in that serves a UI (``dia://plugins/<dir>/index.html`` from its C++ source) must have a
``pipeline.toml`` copy rule whose dest is exactly ``$(OutDir)plugins/<dir>/`` (case-insensitive) and whose src brings in
the UI (a ``UI`` or ``Assets`` folder). A rule that only copies ``dist/assets/*`` into ``plugins/<dir>/assets/`` is not
enough: index.html would be missing. A recursive Assets glob into ``plugins/`` covers ``<dir>`` when
``<glob base>/<dir>/index.html`` exists.

Statuses per plug-in: ``ok``, ``no_ui`` (GetUIPath is empty), ``no_ui_source`` (UI declared but the repo holds no UI
source; only allowed for names in KNOWN_NO_UI_SOURCE), ``missing`` (no deploy rule: failure), ``unknown`` (UI path not
found in source: failure).

CLI: python -m editor_deploy_rules [--json]
"""
import argparse
import functools
import json
import os
import re
import sys
from pathlib import Path

import editor_coverage

E2E_DIR = Path(__file__).resolve().parent
REPO_ROOT = E2E_DIR.parents[2]
PIPELINE_TOML = REPO_ROOT / "pipeline.toml"

# Plug-ins that declare a UI path but have no UI source in the repo yet. Explicit, reported, and the only way to pass
# without a deploy rule. Remove the entry when the UI is built and its rule added.
KNOWN_NO_UI_SOURCE = {
    "DiaAIInspector": "declares dia://plugins/aiinspector/index.html but Dia/DiaAIInspector has no UI folder or vite step",
}

_RULE_RE = re.compile(r'\{\s*src\s*=\s*"([^"]*)"\s*,\s*dest\s*=\s*"([^"]*)"\s*\}')
_UI_RE = re.compile(r'"dia://plugins/([^"]+)/[^/"]*"')
_EMPTY_UI_RE = re.compile(r'GetUIPath\s*\(\s*\)\s*const\s*override\s*\{\s*return\s*""\s*;')
_REGISTER_RE = editor_coverage._REGISTER_RE


def parse_rules(toml_text):
    """[(src, dest_normalized)] for every ``{ src = "...", dest = "..." }`` entry. dest: lowercase, no $(OutDir)."""
    rules = []
    for src, dest in _RULE_RE.findall(toml_text):
        d = re.sub(r"/+", "/", dest.replace("\\", "/").lower())
        if d.startswith("$(outdir)"):
            d = d[len("$(outdir)"):]
        if not d.endswith("/"):
            d += "/"
        rules.append((src.replace("\\", "/"), d))
    return rules


@functools.lru_cache(maxsize=None)
def _plugin_sources(repo_root):
    """{type_name: (class_name, source_dir)} from REGISTER_EDITOR_PLUGIN(Class, "TypeName") in .cpp files."""
    found = {}
    for root in editor_coverage.SOURCE_ROOTS:
        base = Path(repo_root) / root
        if not base.is_dir():
            continue
        for dirpath, dirnames, filenames in os.walk(base):
            dirnames[:] = [d for d in dirnames if d not in ("node_modules", "worktrees", "External", ".git")]
            for fn in filenames:
                if not fn.endswith(".cpp"):
                    continue
                path = Path(dirpath) / fn
                try:
                    text = path.read_text(encoding="utf-8", errors="replace")
                except OSError:
                    continue
                for m in re.finditer(r'^\s*REGISTER_EDITOR_PLUGIN\(\s*(\w+)\s*,\s*"([^"]+)"\s*\)', text, re.M):
                    found[m.group(2)] = (m.group(1), path.parent)
    return found


@functools.lru_cache(maxsize=None)
def _list_plugins(repo_root):
    return editor_coverage.list_plugins(repo_root)


def find_ui_dir(class_name, source_dir):
    """('ui', '<dir>') | ('no_ui', None) | ('unknown', None) from the files in source_dir that define class_name."""
    defs = re.compile(r"\bclass\s+%s\b(?!\s*;)|\b%s::%s\s*\(" % ((re.escape(class_name),) * 3))
    empty = False
    for path in sorted(Path(source_dir).glob("*")):
        if path.suffix not in (".h", ".cpp"):
            continue
        text = path.read_text(encoding="utf-8", errors="replace")
        if not defs.search(text):
            continue
        m = _UI_RE.search(text)
        if m:
            return "ui", m.group(1)
        empty = empty or bool(_EMPTY_UI_RE.search(text))
    return ("no_ui", None) if empty else ("unknown", None)


def _rule_covers(src, dest, ui_dir, repo_root):
    key = ui_dir.lower().strip("/") + "/"
    segments = [s.lower() for s in src.split("/")]
    if dest == "plugins/" + key:
        return "ui" in segments or "assets" in segments
    if dest == "plugins/" and "**" in src and "assets" in segments:
        base = src.split("**")[0].rstrip("/")
        first = key.split("/")[0]
        return (Path(repo_root) / base / first / "index.html").is_file()
    return False


def check_deploy_rules(repo_root=REPO_ROOT, pipeline_text=None, plugins=None):
    """{plugin_type: {status, ui_dir, reason}} for every plug-in; ``failures`` via failed_plugins()."""
    if pipeline_text is None:
        pipeline_text = (Path(repo_root) / "pipeline.toml").read_text(encoding="utf-8")
    rules = parse_rules(pipeline_text)
    sources = _plugin_sources(str(repo_root))
    names = plugins if plugins is not None else _list_plugins(str(repo_root))
    result = {}
    for name in sorted(names):
        class_name, src_dir = sources.get(name, (None, None))
        if class_name is None:
            result[name] = {"status": "unknown", "ui_dir": None, "reason": "REGISTER_EDITOR_PLUGIN source not found"}
            continue
        kind, ui_dir = find_ui_dir(class_name, src_dir)
        if kind == "no_ui":
            result[name] = {"status": "no_ui", "ui_dir": None, "reason": "GetUIPath returns empty"}
        elif kind == "unknown":
            result[name] = {"status": "unknown", "ui_dir": None, "reason": "no GetUIPath dia://plugins/ path found"}
        elif any(_rule_covers(s, d, ui_dir, repo_root) for s, d in rules):
            result[name] = {"status": "ok", "ui_dir": ui_dir, "reason": ""}
        elif name in KNOWN_NO_UI_SOURCE:
            result[name] = {"status": "no_ui_source", "ui_dir": ui_dir, "reason": KNOWN_NO_UI_SOURCE[name]}
        else:
            result[name] = {"status": "missing", "ui_dir": ui_dir,
                            "reason": f"no pipeline.toml copy rule lands UI/* under $(OutDir)plugins/{ui_dir}/"}
    return result


def failed_plugins(result):
    return {n: r for n, r in result.items() if r["status"] in ("missing", "unknown")}


def format_failures(result):
    return "; ".join(f"{n}: {r['reason']}" for n, r in failed_plugins(result).items())


def main(argv=None):
    ap = argparse.ArgumentParser(prog="editor_deploy_rules")
    ap.add_argument("--json", action="store_true")
    args = ap.parse_args(argv)
    result = check_deploy_rules()
    if args.json:
        print(json.dumps(result, indent=2))
    else:
        for n, r in result.items():
            print(f"{r['status']:13} {n} {r['ui_dir'] or ''} {r['reason']}".rstrip())
    return 1 if failed_plugins(result) else 0


if __name__ == "__main__":
    sys.exit(main())
