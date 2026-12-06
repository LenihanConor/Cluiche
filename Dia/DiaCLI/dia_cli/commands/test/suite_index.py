"""Suite-to-exe index (DiaTestSuites Feature 5): which gtest suite names each exe holds.

Lives at Cluiche/out/GoogleTests/suite-index.json as
{ "<Suite>": {"exe_mtime": <float>, "suites": [gtest suite names]} }.
An entry older than its exe on disk (or whose exe is gone) counts as missing."""
import json
import re
import subprocess
import sys
from pathlib import Path
from typing import Callable, Optional

_SUITE_LINE = re.compile(r"^\S+\.$")


def index_path(repo_root: Path) -> Path:
    return repo_root / "Cluiche" / "out" / "GoogleTests" / "suite-index.json"


def load_index(repo_root: Path) -> dict:
    """The index, or {} when missing or unreadable."""
    try:
        data = json.loads(index_path(repo_root).read_text(encoding="utf-8"))
    except (OSError, ValueError):
        return {}
    return data if isinstance(data, dict) else {}


def save_index(repo_root: Path, index: dict) -> None:
    p = index_path(repo_root)
    p.parent.mkdir(parents=True, exist_ok=True)
    p.write_text(json.dumps(index, indent=2, sort_keys=True), encoding="utf-8")


def parse_list_tests(output: str) -> list:
    """gtest suite names from `--gtest_list_tests` output (lines not indented, ending in '.')."""
    names = []
    for line in output.splitlines():
        line = line.split("#", 1)[0].rstrip()
        if _SUITE_LINE.match(line):
            names.append(line[:-1])
    return names


def entry_is_fresh(entry, exe_path: Path) -> bool:
    """True when `entry` was recorded from an exe no older than the one on disk."""
    if not isinstance(entry, dict) or not isinstance(entry.get("suites"), list):
        return False
    try:
        return float(entry["exe_mtime"]) >= exe_path.stat().st_mtime
    except (KeyError, TypeError, ValueError, OSError):
        return False


def refresh_index(repo_root: Path, suites: list, config: str,
                  launcher: Optional[Callable[[Path], list]] = None,
                  timeout_s: float = 60) -> None:
    """Re-list each suite's exe and rewrite its entry. Never raises: a failure is logged and the
    old entry stays."""
    try:
        index = load_index(repo_root)
        changed = False
        for suite in suites:
            exe_path = repo_root / suite.exe.format(config=config)
            try:
                if not exe_path.exists():
                    raise FileNotFoundError(f"{exe_path} not found")
                cmd = (list(launcher(exe_path)) if launcher else [str(exe_path)]) + ["--gtest_list_tests"]
                from dia_cli.utils.asan_runtime import with_asan_runtime_on_path
                proc = subprocess.run(cmd, cwd=str(exe_path.parent), capture_output=True, text=True,
                                      timeout=timeout_s, env=with_asan_runtime_on_path(None, config))
                if proc.returncode != 0:
                    raise RuntimeError(f"--gtest_list_tests exited {proc.returncode}")
                index[suite.name] = {"exe_mtime": exe_path.stat().st_mtime,
                                     "suites": parse_list_tests(proc.stdout)}
                changed = True
            except Exception as e:  # noqa: BLE001 - the index is best-effort
                print(f"[dia] suite index: could not list {suite.name}: {e}", file=sys.stderr)
        if changed:
            save_index(repo_root, index)
    except Exception as e:  # noqa: BLE001
        print(f"[dia] suite index: refresh failed: {e}", file=sys.stderr)
