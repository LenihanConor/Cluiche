"""Structure-safe insertion of items into .vcxproj / .vcxproj.filters files.

Items are always inserted as direct children of the ``<ItemGroup>`` that already
holds items of the same kind, immediately before that group's closing tag. The
anchor is never "after a line that mentions an existing item": for a multi-line
item (``<ClCompile ...>`` / ``<Filter>`` / ``</ClCompile>``) such an anchor lands
inside the item element and silently nests the new item in it.

After every edit the result is parsed as XML and each new item must be a direct
child of an ``<ItemGroup>``; otherwise ``click.ClickException`` is raised and the
caller writes nothing.

Text is edited in place: BOM, newline style and every untouched byte are kept.
"""
from __future__ import annotations

import re
import xml.etree.ElementTree as ET
from pathlib import Path
from typing import Iterable, List, Sequence

import click

_ITEM_GROUP = re.compile(r"<ItemGroup\b[^>]*>(.*?)</ItemGroup>", re.S)
_INCLUDE = re.compile(r'<(\w+)\s+Include="([^"]+)"')


def _local(tag: str) -> str:
    return tag.rsplit("}", 1)[-1]


def insert_item(text: str, tag: str, block: str) -> str:
    """Return ``text`` with ``block`` (one or more lines, no trailing newline,
    ``\\n`` separated) added as the last child of the last ``<ItemGroup>`` that
    already contains ``<tag Include=...>`` items."""
    nl = "\r\n" if "\r\n" in text else "\n"
    opener = re.compile(rf"<{re.escape(tag)}\s+Include=")
    target = None
    for m in _ITEM_GROUP.finditer(text):
        if opener.search(m.group(1)):
            target = m
    if target is None:
        raise click.ClickException(
            f"Could not find an <ItemGroup> holding <{tag}> items to insert into."
        )
    close_at = target.end() - len("</ItemGroup>")
    line_start = text.rfind("\n", 0, close_at) + 1
    if text[line_start:close_at].strip() == "":
        at = line_start  # closing tag owns its line: insert whole lines before it
        payload = nl.join(block.split("\n")) + nl
    else:
        at = close_at
        payload = nl + nl.join(block.split("\n")) + nl
    return text[:at] + payload + text[at:]


def validate_project_xml(text: str, new_includes: Iterable[str] = ()) -> None:
    """Raise ``click.ClickException`` unless ``text`` is well-formed and every
    ``new_includes`` item exists as a direct child of an ``<ItemGroup>``."""
    try:
        root = ET.fromstring(text.lstrip("\ufeff").encode("utf-8"))
    except ET.ParseError as exc:
        raise click.ClickException(f"Refusing to write: result is not well-formed XML ({exc}).")
    wanted = set(new_includes)
    if not wanted:
        return
    found = set()
    for group in root:
        if _local(group.tag) != "ItemGroup":
            continue
        for item in group:
            inc = item.get("Include")
            if inc in wanted:
                found.add(inc)
    missing = sorted(wanted - found)
    if missing:
        raise click.ClickException(
            "Refusing to write: new item(s) are not direct children of an <ItemGroup>: "
            + ", ".join(missing)
        )


def insert_items(text: str, items: Sequence[tuple]) -> str:
    """Insert each ``(tag, block)`` and validate the result."""
    includes: List[str] = []
    for tag, block in items:
        text = insert_item(text, tag, block)
        m = _INCLUDE.search(block)
        if m:
            includes.append(m.group(2))
    validate_project_xml(text, includes)
    return text


def edit_project_file(path: Path, items: Sequence[tuple]) -> None:
    """Read ``path`` as UTF-8 bytes, insert items, validate, write back byte-exact
    apart from the inserted lines. Nothing is written on failure."""
    text = path.read_bytes().decode("utf-8")  # keeps a BOM as U+FEFF
    new_text = insert_items(text, items)
    path.write_bytes(new_text.encode("utf-8"))


# --- nested-item detection and repair -------------------------------------
# A past insertion bug (see module docstring) left items nested inside other
# items: the new item landed between a multi-line item's first line and its
# <Filter>. The damage is a pure insertion, so open/close tags still pair up by
# a stack, and the repair is to hoist every nested item out to just after its
# parent.

_ITEM_OPEN = re.compile(r'^\s*<(\w+)\s+Include="[^"]*"[^>]*?(/?)>\s*$')
_ITEM_CLOSE = re.compile(r"^\s*</(\w+)>\s*$")


def find_nested_items(text: str) -> List[str]:
    """``Include`` values of items that sit inside another item instead of
    directly under an ``<ItemGroup>``. Raises ``click.ClickException`` when the
    text is not well-formed XML."""
    try:
        root = ET.fromstring(text.lstrip("﻿").encode("utf-8"))
    except ET.ParseError as exc:
        raise click.ClickException(f"Not well-formed XML ({exc}).")
    nested: List[str] = []
    for group in root:
        if _local(group.tag) != "ItemGroup":
            continue
        for item in group:
            for child in item.iter():
                if child is not item and child.get("Include") is not None:
                    nested.append(child.get("Include"))
    return nested


class _Node:
    def __init__(self, open_line: str, tag: str):
        self.open_line = open_line
        self.tag = tag
        self.own: List[str] = []
        self.close_line = ""
        self.children: List["_Node"] = []


def _emit(node: _Node, out: List[str]) -> None:
    out.append(node.open_line)
    if not isinstance(node, _Leaf):
        out.extend(node.own)
        out.append(node.close_line)
    for child in node.children:
        _emit(child, out)


def repair_nested_items(text: str) -> str:
    """Hoist items nested inside other items to follow their parent. Only the
    line order changes; every other byte (BOM, newline style) is kept."""
    out: List[str] = []
    stack: List[_Node] = []
    for line in text.splitlines(keepends=True):
        m_open = _ITEM_OPEN.match(line)
        m_close = _ITEM_CLOSE.match(line)
        if m_open:
            if m_open.group(2) == "/":  # self-closing: complete as it stands
                _attach(_Leaf(line), stack, out)
            else:
                stack.append(_Node(line, m_open.group(1)))
        elif m_close and stack and stack[-1].tag == m_close.group(1):
            node = stack.pop()
            node.close_line = line
            _attach(node, stack, out)
        elif stack:
            stack[-1].own.append(line)
        else:
            out.append(line)
    if stack:
        raise click.ClickException("Unbalanced item tags; cannot repair.")
    return "".join(out)


class _Leaf(_Node):
    def __init__(self, line: str):
        super().__init__(line, "")


def _attach(node: _Node, stack: List[_Node], out: List[str]) -> None:
    if stack:
        stack[-1].children.append(node)
    elif isinstance(node, _Leaf):
        out.append(node.open_line)
    else:
        _emit(node, out)


def project_files(repo_root: Path) -> List[Path]:
    """Every tracked .vcxproj / .vcxproj.filters under the repo."""
    import subprocess
    res = subprocess.run(
        ["git", "ls-files", "*.vcxproj", "*.vcxproj.filters"],
        cwd=repo_root, capture_output=True, text=True, check=True,
    )
    return [repo_root / p for p in res.stdout.split() if (repo_root / p).exists()]
