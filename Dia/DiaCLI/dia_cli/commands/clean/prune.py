"""Pruning of timestamped run folders under Cluiche/out (sessions, E2E reports).

Pure policy (`select_deletions`) is separate from filesystem work so it can be
tested with tmp dirs. Safety rules: only folders whose name starts with a
`yyyymmdd[-_]hhmmss` stamp are ever candidates; loose files and protected
top-level folders are never touched; every path is resolved and verified to be
inside the out root; links/junctions are skipped; folders that are in use or
were touched in the last minutes are skipped.
"""
from __future__ import annotations

import os
import re
import shutil
import stat
import sys
import time
from dataclasses import dataclass, field
from pathlib import Path
from typing import Callable, Iterable, List, Optional, Sequence, Tuple

STAMP_RE = re.compile(r"^\d{8}[-_]\d{6}(?!\d)")
PROTECTED_TOP = frozenset({"scratch", "docs", "check"})
KINDS = ("sessions", "e2e")
DAY = 86400.0
DEFAULT_KEEP = 25
DEFAULT_OLDER_THAN_DAYS = 2.0
QUIET_SECONDS = 10 * 60
E2E_MAX_DEPTH = 3
AUTO_BUDGET_S = 60.0
AUTO_REPORT_BYTES = 100 * 1024 * 1024
NO_AUTO_ENV = "DIA_NO_AUTO_CLEAN"
_PROBE_SUFFIX = ".dia-clean-probe"


@dataclass(frozen=True)
class Policy:
    keep: int = DEFAULT_KEEP
    older_than_days: float = DEFAULT_OLDER_THAN_DAYS
    quiet_seconds: float = QUIET_SECONDS


@dataclass
class Folder:
    path: Path
    mtime: float          # newest mtime of the folder or its direct children
    size: int = 0


@dataclass
class Collection:
    name: str             # path relative to out root, e.g. "CluicheTest/sessions"
    kind: str             # "sessions" | "e2e"
    root: Path
    folders: List[Folder] = field(default_factory=list)


@dataclass
class CollectionResult:
    name: str
    kind: str
    total: int = 0
    kept: int = 0
    deleted: int = 0
    freed_bytes: int = 0
    in_use: int = 0
    skipped_recent: int = 0
    skipped_link: int = 0
    errors: List[str] = field(default_factory=list)


@dataclass
class PruneReport:
    applied: bool
    collections: List[CollectionResult] = field(default_factory=list)
    budget_exhausted: bool = False

    def _sum(self, attr):
        return sum(getattr(c, attr) for c in self.collections)

    deleted = property(lambda self: self._sum("deleted"))
    freed_bytes = property(lambda self: self._sum("freed_bytes"))
    in_use = property(lambda self: self._sum("in_use"))
    kept = property(lambda self: self._sum("kept"))

    @property
    def errors(self) -> List[str]:
        return [e for c in self.collections for e in c.errors]

    def summary(self) -> str:
        verb = "freed" if self.applied else "would free"
        dele = "deleted" if self.applied else "would delete"
        extra = f", {self.in_use} in use skipped" if self.in_use else ""
        extra += f", {len(self.errors)} errors" if self.errors else ""
        extra += ", time budget reached" if self.budget_exhausted else ""
        return (f"dia clean: {dele} {self.deleted} folders, {verb} {fmt_bytes(self.freed_bytes)}, "
                f"kept {self.kept}{extra}")


def fmt_bytes(n: float) -> str:
    for unit in ("B", "KB", "MB", "GB"):
        if n < 1024 or unit == "GB":
            return f"{n:.0f} {unit}" if unit == "B" else f"{n:.1f} {unit}"
        n /= 1024
    return f"{n} B"


# ---------------------------------------------------------------------------
# Policy (pure)
# ---------------------------------------------------------------------------

def select_deletions(folders: Sequence[Folder], policy: Policy, now: float) -> Tuple[List[Folder], List[Folder]]:
    """Return (kept, to_delete), each newest first. Keep newest `keep` and anything younger than the age limit."""
    ordered = sorted(folders, key=lambda f: f.mtime, reverse=True)
    cutoff = now - policy.older_than_days * DAY
    kept, doomed = [], []
    for i, f in enumerate(ordered):
        if i < policy.keep or f.mtime > cutoff:
            kept.append(f)
        else:
            doomed.append(f)
    return kept, doomed


# ---------------------------------------------------------------------------
# Discovery
# ---------------------------------------------------------------------------

def _is_link(p: Path) -> bool:
    try:
        if p.is_symlink():
            return True
        st = os.lstat(p)
        return bool(getattr(st, "st_file_attributes", 0) & getattr(stat, "FILE_ATTRIBUTE_REPARSE_POINT", 0x400))
    except OSError:
        return True


def effective_mtime(p: Path) -> float:
    """Newest mtime of the folder or its direct children (a live log.jsonl does not bump the dir mtime)."""
    newest = 0.0
    try:
        newest = os.stat(p).st_mtime
        with os.scandir(p) as it:
            for e in it:
                try:
                    newest = max(newest, e.stat(follow_symlinks=False).st_mtime)
                except OSError:
                    pass
    except OSError:
        pass
    return newest


def _stamped_children(parent: Path) -> List[Path]:
    out = []
    try:
        with os.scandir(parent) as it:
            for e in it:
                # links are listed too so prune can count them as skipped rather than ignore them
                if STAMP_RE.match(e.name) and (e.is_dir(follow_symlinks=False) or _is_link(Path(e.path))):
                    out.append(Path(e.path))
    except OSError:
        pass
    return out


def _subdirs(parent: Path) -> List[Path]:
    try:
        with os.scandir(parent) as it:
            return [Path(e.path) for e in it if e.is_dir(follow_symlinks=False)]
    except OSError:
        return []


def discover(out_root: Path, kinds: Iterable[str] = KINDS, apps: Optional[Iterable[str]] = None,
             e2e: bool = True) -> List[Collection]:
    """Find prunable collections. `apps` (case-insensitive) restricts the sessions kind to those app folders."""
    out_root = Path(out_root)
    kinds = set(kinds)
    wanted = {a.lower() for a in apps} if apps is not None else None
    cols: List[Collection] = []
    if "sessions" in kinds:
        for app in sorted(_subdirs(out_root)):
            if app.name in PROTECTED_TOP or app.name == "e2e_reports":
                continue
            if wanted is not None and app.name.lower() not in wanted:
                continue
            sess = app / "sessions"
            kids = _stamped_children(sess)
            if kids:
                cols.append(Collection(f"{app.name}/sessions", "sessions", sess,
                                       [Folder(k, effective_mtime(k)) for k in kids]))
    if "e2e" in kinds and e2e:
        base = out_root / "e2e_reports"

        def walk(d: Path, depth: int):
            kids = _stamped_children(d)
            if kids:
                cols.append(Collection(d.relative_to(out_root).as_posix(), "e2e", d,
                                       [Folder(k, effective_mtime(k)) for k in kids]))
            if depth < E2E_MAX_DEPTH:
                for sub in sorted(_subdirs(d)):
                    if not STAMP_RE.match(sub.name):
                        walk(sub, depth + 1)

        if base.is_dir():
            walk(base, 0)
    return cols


# ---------------------------------------------------------------------------
# Filesystem work
# ---------------------------------------------------------------------------

def dir_size(path: Path) -> int:
    total = 0
    stack = [str(path)]
    while stack:
        d = stack.pop()
        try:
            with os.scandir(d) as it:
                for e in it:
                    try:
                        if e.is_dir(follow_symlinks=False):
                            stack.append(e.path)
                        else:
                            total += e.stat(follow_symlinks=False).st_size
                    except OSError:
                        pass
        except OSError:
            pass
    return total


def _long(p: Path) -> str:
    s = str(p.resolve()) if p.exists() else str(p)
    if sys.platform == "win32" and not s.startswith("\\\\?\\"):
        s = "\\\\?\\" + s
    return s


def _onerror(func, path, exc_info):
    """rmtree error hook: clear the read-only bit and retry once."""
    try:
        os.chmod(path, stat.S_IWRITE | stat.S_IREAD)
        func(path)
    except OSError:
        raise exc_info[1]


def default_rmtree(path: Path) -> None:
    """Remove a folder tree, tolerating read-only files and long Windows paths."""
    shutil.rmtree(_long(Path(path)), onerror=_onerror)


def is_in_use(path: Path) -> bool:
    """True when something holds files in `path` open (rename probe; Windows only meaningful)."""
    probe = path.with_name(path.name + _PROBE_SUFFIX)
    try:
        os.rename(path, probe)
    except OSError:
        return True
    try:
        os.rename(probe, path)
    except OSError:
        return True  # cannot restore: leave it alone, never delete
    return False


def _inside(root: Path, p: Path) -> bool:
    try:
        p.resolve().relative_to(root.resolve())
        return True
    except (ValueError, OSError):
        return False


def prune_collections(out_root: Path, collections: Sequence[Collection], policy: Policy, apply: bool,
                      now: Optional[float] = None, budget_s: Optional[float] = None,
                      rmtree: Optional[Callable[[Path], None]] = None,
                      clock: Callable[[], float] = time.monotonic) -> PruneReport:
    """Apply the policy to a pre-discovered snapshot. Never raises for a single folder failure."""
    now = time.time() if now is None else now
    rmtree = rmtree or default_rmtree
    out_root = Path(out_root)
    start = clock()
    report = PruneReport(applied=apply)
    for col in collections:
        res = CollectionResult(col.name, col.kind, total=len(col.folders))
        report.collections.append(res)
        kept, doomed = select_deletions(col.folders, policy, now)
        res.kept = len(kept)
        for f in reversed(doomed):  # oldest first, so a budget stop leaves the newest
            if budget_s is not None and clock() - start > budget_s:
                report.budget_exhausted = True
                res.kept += 1
                continue
            if not _inside(out_root, f.path) or f.path.resolve().parent == out_root.resolve():
                res.errors.append(f"{f.path}: refused, not inside {out_root}")
                res.kept += 1
                continue
            if _is_link(f.path):
                res.skipped_link += 1
                res.kept += 1
                continue
            if now - effective_mtime(f.path) < policy.quiet_seconds:
                res.skipped_recent += 1
                res.kept += 1
                continue
            if apply and is_in_use(f.path):
                res.in_use += 1
                res.kept += 1
                continue
            try:
                size = dir_size(f.path)
                if apply:
                    rmtree(f.path)
                res.deleted += 1
                res.freed_bytes += size
            except Exception as e:  # noqa: BLE001 - collect, never abort the run
                res.errors.append(f"{f.path}: {e}")
                res.kept += 1
    return report


def prune_out(out_root: Path, policy: Policy, apply: bool = False, kinds: Iterable[str] = KINDS,
              apps: Optional[Iterable[str]] = None, now: Optional[float] = None,
              budget_s: Optional[float] = None, rmtree=None, clock=time.monotonic) -> PruneReport:
    cols = discover(out_root, kinds, apps)
    return prune_collections(out_root, cols, policy, apply, now=now, budget_s=budget_s, rmtree=rmtree, clock=clock)


def auto_prune(out_root: Path, apps: Sequence[str] = (), e2e: bool = False, now: Optional[float] = None,
               budget_s: float = AUTO_BUDGET_S, echo: Optional[Callable[[str], None]] = None) -> Optional[PruneReport]:
    """Quiet default-policy prune of just the collections a command produces. Never raises.

    Call at command START. The folder list is snapshotted first, so a session created
    afterwards (including the one the command is about to make) is never a candidate.
    """
    if os.environ.get(NO_AUTO_ENV) == "1":
        return None
    try:
        kinds = (["sessions"] if apps else []) + (["e2e"] if e2e else [])
        if not kinds:
            return None
        cols = discover(out_root, kinds, apps=list(apps) if apps else None)
        report = prune_collections(out_root, cols, Policy(), apply=True, now=now, budget_s=budget_s)
        if report.freed_bytes > AUTO_REPORT_BYTES and echo is not None:
            echo(f"[dia] auto-clean: freed {fmt_bytes(report.freed_bytes)} from old runs "
                 f"({report.deleted} folders; disable with {NO_AUTO_ENV}=1)")
        return report
    except Exception as e:  # noqa: BLE001
        try:
            from loguru import logger
            logger.debug(f"auto_prune failed: {e}")
        except Exception:
            pass
        return None
