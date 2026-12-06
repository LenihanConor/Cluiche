"""Filter auto-routing (DiaTestSuites Feature 5): pick the exes a --filter can match."""
import re
from pathlib import Path
from typing import Callable, Optional

from .suite_index import entry_is_fresh, load_index


def positive_patterns(filter_pattern: str) -> list:
    """The ':'-separated positive patterns, i.e. the text before the first '-'."""
    return [p for p in filter_pattern.split("-", 1)[0].split(":") if p]


def suite_part(pattern: str) -> str:
    return pattern.split(".", 1)[0]


def _wildcard_match(pattern: str, name: str) -> bool:
    """gtest wildcards: '*' any run, '?' one character. Everything else is literal."""
    rx = "".join(".*" if c == "*" else "." if c == "?" else re.escape(c) for c in pattern)
    return re.fullmatch(rx, name) is not None


def route(filter_pattern: Optional[str], index: dict, suites: list, repo_root: Path, config: str):
    """(selected suites, routing line, refresh_needed) for a --filter given without --layer."""
    everything = list(suites)
    patterns = positive_patterns(filter_pattern) if filter_pattern else []
    if not patterns:
        return everything, "routed: all suites (no positive pattern)", False

    fresh = {}
    for s in suites:
        entry = index.get(s.name)
        if entry_is_fresh(entry, repo_root / s.exe.format(config=config)):
            fresh[s.name] = entry["suites"]
    if not fresh:
        return everything, "routed: all suites (index missing or stale - refreshed after build)", True

    matched = set()
    for pat in patterns:
        part = suite_part(pat)
        hits = set() if part[:1] in ("*", "?") else {
            s.name for s in suites if any(_wildcard_match(part, n) for n in fresh.get(s.name, []))}
        if not hits:
            return everything, f"routed: all suites (unknown pattern '{pat}' - index refreshed after build)", True
        matched |= hits
    selected = [s for s in suites if s.name in matched]
    return selected, f"routed: {', '.join(s.name for s in selected)} (index)", False


def route_and_report(repo_root: Path, suites: list, config: str, filter_pattern: Optional[str],
                     echo: Callable[[str], None] = print):
    """route() against the on-disk index, printing the routing line. -> (selected, refresh_needed)."""
    selected, line, refresh = route(filter_pattern, load_index(repo_root), suites, repo_root, config)
    echo(line)
    return selected, refresh
