"""dia docs rename — scripted rename of folders, files and names, driven by a JSON map.

Deterministic and idempotent. Dry run by default; `--apply` moves files (git mv
for tracked files) and rewrites text. The map file is the single source:

{
  "path_scope":   ["docs/*", ".claude/*", "*.module.md"],   # files whose path references are rewritten
  "name_scope":   ["docs/*", ".claude/*"],                  # files whose names (prose/identifiers) are rewritten
  "exclude":      ["docs/archive/*"],                       # never touched
  "name_exclude": ["docs/research/*"],                      # path references only, names kept (historical records)
  "moves":   [{"from": "docs/a/old-dir", "to": "docs/a/new-dir"},
              {"from": "docs/a/old-dir/old-file.md", "to": "docs/a/new-dir/new-file.md"}],
  "names":   [{"from": "Old Name", "to": "NewName"},
              {"regex": "S26(?=[A-Z])", "to": "HydrologyTestbed"},
              {"from": "A4", "to": "X", "guard_before": "[A-Z]{2}-"}],
  "cleanup": [{"regex": "(\\w+Testbed) testbed\\b", "to": "\\1"}],
  "flag":    ["World Sim"],                                  # report leftovers, never rewrite
  "report_scope":   ["Cluiche/*"],                           # out-of-scope files scanned for old path refs
  "report_exclude": ["External/*"]
}

Literal names get word boundaries automatically on alphanumeric edges, and a
literal ending in a digit never matches before `.<digit>` (so `S-3` skips
`S-3.5`). Path tokens (moved basenames) and names are matched in one pass, path
tokens first, then names in map order, so a replacement is never re-replaced.
"""
from __future__ import annotations

import fnmatch
import json
import os
import re
import subprocess
from dataclasses import dataclass, field
from pathlib import Path
from typing import Dict, List, Optional, Sequence, Tuple

import click

from dia_cli.utils.repo_root import find_repo_root

_WORD = "A-Za-z0-9_"


# ---------------------------------------------------------------------------
# Matching
# ---------------------------------------------------------------------------

def literal_pattern(text: str, guard_before: Optional[str] = None) -> str:
    """Regex for a literal with automatic boundaries on alphanumeric edges."""
    pat = re.escape(text)
    if text and (text[0].isalnum() or text[0] == "_"):
        pat = f"(?<![{_WORD}])" + pat
    if guard_before:
        pat = f"(?<!{guard_before})" + pat
    if text and (text[-1].isalnum() or text[-1] == "_"):
        pat += f"(?![{_WORD}])"
    if text and text[-1].isdigit():
        pat += r"(?!\.\d)"
    return pat


def path_token_pattern(text: str) -> str:
    """Moved basenames: never part of a longer name (letters, digits, _, -)."""
    return f"(?<![{_WORD}-])" + re.escape(text) + f"(?![{_WORD}])"


@dataclass
class Rule:
    label: str
    pattern: str
    to: str
    kind: str  # "path" or "name"


@dataclass
class Matcher:
    rules: List[Rule]
    regex_all: "re.Pattern[str]"
    regex_paths: Optional["re.Pattern[str]"]

    def apply(self, text: str, names: bool, counts: Dict[str, int]) -> str:
        regex = self.regex_all if names else self.regex_paths
        if regex is None:
            return text

        def repl(m: "re.Match[str]") -> str:
            rule = self.rules[int(m.lastgroup[1:])]
            counts[rule.label] = counts.get(rule.label, 0) + 1
            return rule.to

        return regex.sub(repl, text)


def build_matcher(path_tokens: Sequence[Tuple[str, str]], names: Sequence[dict]) -> Matcher:
    rules: List[Rule] = []
    for old, new in sorted(path_tokens, key=lambda t: -len(t[0])):
        rules.append(Rule(f"path:{old}", path_token_pattern(old), new, "path"))
    for n in names:
        if "regex" in n:
            rules.append(Rule(f"name:/{n['regex']}/", n["regex"], n["to"], "name"))
        else:
            rules.append(Rule(f"name:{n['from']}", literal_pattern(n["from"], n.get("guard_before")),
                              n["to"], "name"))
    groups = [f"(?P<g{i}>{r.pattern})" for i, r in enumerate(rules)]
    path_groups = [g for g, r in zip(groups, rules) if r.kind == "path"]
    return Matcher(
        rules=rules,
        regex_all=re.compile("|".join(groups)) if groups else re.compile(r"(?!x)x"),
        regex_paths=re.compile("|".join(path_groups)) if path_groups else None,
    )


def apply_cleanup(text: str, cleanup: Sequence[dict], counts: Dict[str, int]) -> str:
    for c in cleanup:
        text, n = re.subn(c["regex"], c["to"], text)
        if n:
            counts[f"cleanup:/{c['regex']}/"] = counts.get(f"cleanup:/{c['regex']}/", 0) + n
    return text


# ---------------------------------------------------------------------------
# Moves
# ---------------------------------------------------------------------------

def plan_moves(files: Sequence[str], moves: Sequence[dict]) -> Dict[str, str]:
    """Old repo-relative path -> new path for every file affected by the moves.
    Exact file moves win over directory prefix moves; both may apply (a file
    renamed inside a renamed directory is listed under its old full path)."""
    file_moves = {m["from"]: m["to"] for m in moves}
    dir_moves = sorted(((m["from"].rstrip("/") + "/", m["to"].rstrip("/") + "/") for m in moves),
                       key=lambda t: -len(t[0]))
    result: Dict[str, str] = {}
    for f in files:
        if f in file_moves:
            result[f] = file_moves[f]
            continue
        for old, new in dir_moves:
            if f.startswith(old):
                result[f] = new + f[len(old):]
                break
    return result


def path_tokens_from_moves(moves: Sequence[dict]) -> List[Tuple[str, str]]:
    """Basename tokens to rewrite in references: `old-dir` -> `new-dir`,
    `old-file.md` -> `new-file.md` (skipped when the stem rule already covers it)."""
    tokens: Dict[str, str] = {}
    for m in moves:
        old, new = Path(m["from"]).name, Path(m["to"]).name
        if old != new:
            tokens[old] = new
    # Drop file tokens fully implied by a directory token (a4-weather.md via a4-weather).
    implied = {o for o, n in tokens.items()
               for so, sn in tokens.items()
               if o != so and o.startswith(so) and n == sn + o[len(so):]}
    return [(o, n) for o, n in tokens.items() if o not in implied]


# ---------------------------------------------------------------------------
# Files
# ---------------------------------------------------------------------------

def _matches(path: str, globs: Sequence[str]) -> bool:
    return any(fnmatch.fnmatch(path, g) for g in globs)


def _git_files(root: Path) -> Tuple[List[str], set]:
    tracked = subprocess.run(["git", "ls-files", "-z"], cwd=root, capture_output=True,
                             check=True).stdout.decode("utf-8").split("\0")
    untracked = subprocess.run(["git", "ls-files", "-z", "-o", "--exclude-standard"], cwd=root,
                               capture_output=True, check=True).stdout.decode("utf-8").split("\0")
    tracked = [t for t in tracked if t and (root / t).is_file()]
    untracked = [u for u in untracked if u and (root / u).is_file()]
    return sorted(set(tracked) | set(untracked)), set(tracked)


def _read_text(path: Path) -> Optional[str]:
    try:
        data = path.read_bytes()
    except OSError:
        return None
    if len(data) > 4_000_000 or b"\0" in data[:8192]:
        return None
    try:
        return data.decode("utf-8")
    except UnicodeDecodeError:
        return None


@dataclass
class Report:
    moves: Dict[str, str] = field(default_factory=dict)
    skipped_moves: List[str] = field(default_factory=list)
    file_counts: Dict[str, Dict[str, int]] = field(default_factory=dict)
    rule_counts: Dict[str, int] = field(default_factory=dict)
    flags: List[Tuple[str, int, str, str]] = field(default_factory=list)
    out_of_scope: List[Tuple[str, int, str]] = field(default_factory=list)
    leftovers: List[Tuple[str, int, str]] = field(default_factory=list)

    def render(self, applied: bool) -> str:
        lines = [f"# dia docs rename report ({'applied' if applied else 'dry run'})", ""]
        lines += [f"Moves: {len(self.moves)} files. Files rewritten: {len(self.file_counts)}. "
                  f"Replacements: {sum(self.rule_counts.values())}. Flags: {len(self.flags)}. "
                  f"Out-of-scope path refs: {len(self.out_of_scope)}. Leftovers: {len(self.leftovers)}.", ""]
        lines += ["## Rule counts", ""] + [f"- `{k}`: {v}" for k, v in
                                           sorted(self.rule_counts.items(), key=lambda kv: -kv[1])]
        lines += ["", "## Moves", ""] + [f"- {o} -> {n}" for o, n in sorted(self.moves.items())]
        if self.skipped_moves:
            lines += ["", "## Moves skipped", ""] + [f"- {s}" for s in self.skipped_moves]
        lines += ["", "## Files", ""] + [
            f"- {f}: {sum(c.values())}" for f, c in sorted(self.file_counts.items())]
        lines += ["", "## Flags (left as is, need a human or AI decision)", ""] + [
            f"- {f}:{ln} `{tok}` {txt}" for f, ln, tok, txt in self.flags]
        lines += ["", "## Path references outside scope (not rewritten)", ""] + [
            f"- {f}:{ln} {txt}" for f, ln, txt in self.out_of_scope]
        lines += ["", "## Leftover old path tokens inside scope (should be empty)", ""] + [
            f"- {f}:{ln} {txt}" for f, ln, txt in self.leftovers]
        return "\n".join(lines) + "\n"


def _line_hits(text: str, regex: "re.Pattern[str]") -> List[Tuple[int, str]]:
    hits = []
    for i, line in enumerate(text.splitlines(), 1):
        if regex.search(line):
            hits.append((i, line.strip()[:200]))
    return hits


def run_rename(root: Path, spec: dict, apply: bool, map_rel: Optional[str] = None) -> Report:
    report = Report()
    files, tracked = _git_files(root)
    exclude = list(spec.get("exclude", []))
    if map_rel:
        exclude.append(map_rel)
    path_scope = spec.get("path_scope", [])
    name_scope = spec.get("name_scope", [])
    name_exclude = spec.get("name_exclude", [])
    moves = spec.get("moves", [])
    report_scope = spec.get("report_scope", [])
    report_exclude = spec.get("report_exclude", [])

    # Skip moves already done (idempotent re-runs).
    live_moves = []
    for m in moves:
        src, dst = root / m["from"], root / m["to"]
        if not src.exists() and dst.exists():
            report.skipped_moves.append(f"{m['from']} (already at {m['to']})")
        elif not src.exists():
            report.skipped_moves.append(f"{m['from']} (missing)")
        else:
            live_moves.append(m)

    matcher = build_matcher(path_tokens_from_moves(moves), spec.get("names", []))
    old_tokens = [o for o, _ in path_tokens_from_moves(moves)]
    token_regex = re.compile("|".join(path_token_pattern(t) for t in old_tokens)) if old_tokens else None
    flag_regex = [(f, re.compile(literal_pattern(f))) for f in spec.get("flag", [])]

    # 1. Text rewrite (on old paths, before moving).
    new_texts: Dict[str, str] = {}
    for f in files:
        if _matches(f, exclude):
            continue
        in_paths = _matches(f, path_scope)
        in_names = _matches(f, name_scope) and not _matches(f, name_exclude)
        if not (in_paths or in_names):
            if token_regex is not None and _matches(f, report_scope) \
                    and not _matches(f, report_exclude):
                text = _read_text(root / f)
                if text and token_regex.search(text):
                    report.out_of_scope += [(f, ln, t) for ln, t in _line_hits(text, token_regex)]
            continue
        text = _read_text(root / f)
        if text is None:
            continue
        counts: Dict[str, int] = {}
        new = matcher.apply(text, names=in_names, counts=counts)
        if in_names:
            new = apply_cleanup(new, spec.get("cleanup", []), counts)
            for tok, rx in flag_regex:
                report.flags += [(f, ln, tok, t) for ln, t in _line_hits(new, rx)]
        if token_regex is not None:
            report.leftovers += [(f, ln, t) for ln, t in _line_hits(new, token_regex)]
        if new != text:
            new_texts[f] = new
            report.file_counts[f] = counts
            for k, v in counts.items():
                report.rule_counts[k] = report.rule_counts.get(k, 0) + v

    # 2. Moves.
    report.moves = plan_moves([f for f in files if not _matches(f, exclude)], live_moves)

    if apply:
        for f, text in new_texts.items():
            with open(root / f, "w", encoding="utf-8", newline="") as fh:
                fh.write(text)
        for old, new in sorted(report.moves.items()):
            (root / new).parent.mkdir(parents=True, exist_ok=True)
            if old in tracked:
                subprocess.run(["git", "mv", old, new], cwd=root, check=True, capture_output=True)
            else:
                os.replace(root / old, root / new)
        # Remove directories emptied by the moves.
        for m in live_moves:
            src = root / m["from"]
            if src.is_dir():
                for d in sorted((p for p in src.rglob("*") if p.is_dir()), key=lambda p: -len(p.parts)):
                    if not any(d.iterdir()):
                        d.rmdir()
                if not any(src.iterdir()):
                    src.rmdir()
    return report


@click.command("rename")
@click.argument("map_file", type=click.Path(exists=True, dir_okay=False))
@click.option("--apply", "do_apply", is_flag=True, help="Move files and rewrite text (default: dry run).")
@click.option("--report", "report_path", default="Cluiche/out/docs/rename-report.md", show_default=True,
              help="Where to write the full report (repo-relative).")
def rename(map_file: str, do_apply: bool, report_path: str) -> None:
    """Rename folders, files and names across docs from a JSON MAP_FILE (dry run unless --apply)."""
    root = find_repo_root(__file__)
    spec = json.loads(Path(map_file).read_text(encoding="utf-8"))
    try:
        map_rel = Path(map_file).resolve().relative_to(root).as_posix()
    except ValueError:
        map_rel = None
    report = run_rename(root, spec, apply=do_apply, map_rel=map_rel)
    out = root / report_path
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_text(report.render(do_apply), encoding="utf-8")
    click.echo(f"{'Applied' if do_apply else 'Dry run'}: {len(report.moves)} moves, "
               f"{len(report.file_counts)} files, {sum(report.rule_counts.values())} replacements, "
               f"{len(report.flags)} flags, {len(report.out_of_scope)} out-of-scope refs, "
               f"{len(report.leftovers)} leftovers")
    click.echo(f"Report: {out}")
    if report.leftovers:
        raise SystemExit(1)
