"""Library roots (Dia, Draoi) shared by every command that scans module docs or sources.

Layer order is Application -> Draoi -> Dia. Both Dia and Draoi hold module docs named
``dia.*.architecture.module.md`` and are addressed by includes with the root folder stripped
(``<DiaCore/...>``, ``<DraoiHexWorld/...>``).
"""
from __future__ import annotations

from pathlib import Path
from typing import Iterator, Optional

LIBRARY_ROOTS: tuple[str, ...] = ("Dia", "Draoi")

# Group folders that are include roots of their own: packages are addressed without the group
# (``<DraoiHexWorldWeather/...>`` lives at ``Draoi/HexWorld/DraoiHexWorldWeather``).
# (package-name prefix, repo-relative group folder); longest group first.
PACKAGE_GROUPS: tuple[tuple[str, str], ...] = (("DraoiHexWorld", "Draoi/HexWorld"),)

_MODULE_DOC_GLOB = "dia.*.architecture.module.md"
_EXCLUDED_PARTS = frozenset({".claude", "node_modules", "out", "bin", "obj"})


def iter_module_docs(repo_root: Path) -> Iterator[Path]:
    """Yield module docs under every library root, sorted, skipping worktrees and build output."""
    for root in LIBRARY_ROOTS:
        base = Path(repo_root) / root
        if not base.is_dir():
            continue
        for doc in sorted(base.rglob(_MODULE_DOC_GLOB)):
            if _EXCLUDED_PARTS.intersection(doc.relative_to(repo_root).parts):
                continue
            yield doc


def root_of(path: str) -> Optional[str]:
    """Return the library root a repo-relative path belongs to, or None."""
    first = path.replace("\\", "/").strip("/").split("/", 1)[0]
    return first if first in LIBRARY_ROOTS else None


def strip_root(path: str) -> str:
    """Strip the include root and trailing slash.

    'Draoi/DraoiGameSpeed/' -> 'DraoiGameSpeed'; 'Draoi/HexWorld/DraoiHexWorld/' -> 'DraoiHexWorld'.
    """
    norm = path.replace("\\", "/").strip("/")
    root = root_of(norm)
    if root is None:
        return norm
    for _, group in PACKAGE_GROUPS:
        if norm == group or norm.startswith(group + "/"):
            return norm[len(group):].lstrip("/")
    return norm[len(root):].lstrip("/")


def package_dir(package: str) -> str:
    """Repo-relative folder of a Dia/Draoi package: 'DraoiHexWorldWeather' -> 'Draoi/HexWorld/DraoiHexWorldWeather'."""
    for prefix, group in PACKAGE_GROUPS:
        if package.startswith(prefix):
            return f"{group}/{package}"
    root = "Draoi" if package.startswith("Draoi") else "Dia"
    return f"{root}/{package}"
