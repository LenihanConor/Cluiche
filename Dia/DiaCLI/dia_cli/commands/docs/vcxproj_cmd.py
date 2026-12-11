"""dia docs vcxproj-add — add source files to vcxproj + filters without AI."""
from __future__ import annotations

import re
import uuid
from pathlib import Path

import click

from dia_cli.utils.repo_root import find_repo_root
from dia_cli.utils.vcxproj_edit import edit_project_file, find_nested_items, project_files, repair_nested_items


def _already_present(text: str, filename: str) -> bool:
    return f'Include="{filename}"' in text or f"Include='{filename}'" in text


def add_to_vcxproj(vcxproj_path: Path, relative_path: str, is_header: bool) -> bool:
    if not vcxproj_path.exists():
        raise click.ClickException(f"vcxproj not found: {vcxproj_path}")

    text = vcxproj_path.read_bytes().decode("utf-8")

    if _already_present(text, relative_path):
        return False

    tag = "ClInclude" if is_header else "ClCompile"
    edit_project_file(vcxproj_path, [(tag, f'    <{tag} Include="{relative_path}" />')])
    return True


def _ensure_filter_declared(filters_path: Path, filter_name: str) -> bool:
    """Ensure <Filter Include="{filter_name}"> exists in the top Filter-declaration
    block. Returns True if a new declaration was inserted."""
    text = filters_path.read_bytes().decode("utf-8")

    if f'<Filter Include="{filter_name}">' in text or f'<Filter Include="{filter_name}" ' in text:
        return False

    new_guid = str(uuid.uuid4())
    block = (
        f'    <Filter Include="{filter_name}">\n'
        f'      <UniqueIdentifier>{{{new_guid}}}</UniqueIdentifier>\n'
        f'    </Filter>'
    )
    edit_project_file(filters_path, [("Filter", block)])
    return True


_FILTERED_ENTRY = re.compile(
    r'<(?:ClInclude|ClCompile)\s+Include="([^"]+)">\s*<Filter>([^<]+)</Filter>', re.S
)


def infer_filter(filters_path: Path, relative_path: str) -> str | None:
    """Pick a filter for a new file: reuse the filter of existing entries in the
    same directory, else the nearest ancestor directory that has filtered
    entries, else the first path segment (None for a file at the project root).

    Leading `..`/`.` segments (cross-project sources such as
    `..\\..\\CoW\\Shared\\X.cpp`) are not folders: they never become a filter
    name, and a bare `..\\..` ancestor is never matched (it would borrow another
    project's filter). The first real segment (`CoW`) is the fallback."""
    parts = relative_path.replace("/", "\\").split("\\")
    lead = 0
    while lead < len(parts) - 1 and parts[lead] in ("..", "."):
        lead += 1
    dir_filters: dict[str, str] = {}
    if filters_path.exists():
        text = filters_path.read_text(encoding="utf-8")
        for include, flt in _FILTERED_ENTRY.findall(text):
            d = include.replace("/", "\\").rpartition("\\")[0].lower()
            dir_filters.setdefault(d, flt.strip())
        for depth in range(len(parts) - 1, lead, -1):
            found = dir_filters.get("\\".join(parts[:depth]).lower())
            if found:
                return found
    return parts[lead] if len(parts) > lead + 1 else None


def add_to_filters(filters_path: Path, relative_path: str, is_header: bool, filter_name: str | None) -> bool:
    if not filters_path.exists():
        raise click.ClickException(f"filters file not found: {filters_path}")

    if filter_name:
        _ensure_filter_declared(filters_path, filter_name)

    text = filters_path.read_bytes().decode("utf-8")

    if _already_present(text, relative_path):
        return False

    tag = "ClInclude" if is_header else "ClCompile"

    if filter_name:
        block = (
            f'    <{tag} Include="{relative_path}">\n'
            f'      <Filter>{filter_name}</Filter>\n'
            f'    </{tag}>'
        )
    else:
        block = f'    <{tag} Include="{relative_path}" />'

    edit_project_file(filters_path, [(tag, block)])
    return True


@click.command("vcxproj-add")
@click.argument("project")
@click.argument("file_path")
@click.option("--filter", "filter_name", default=None, help="Filter folder name (for .vcxproj.filters).")
@click.option("--dry-run", is_flag=True, default=False, help="Show what would change.")
def vcxproj_add(project: str, file_path: str, filter_name: str, dry_run: bool) -> None:
    """Add a source file to a vcxproj and its .filters file.

    PROJECT is the vcxproj name (e.g. DiaCore, DiaTests, CluicheTest).
    FILE_PATH is the relative path from the vcxproj location (e.g. Containers\\Array.h).

    Auto-detects header vs source from extension. Idempotent — skips if already present.
    Without --filter, reuses the filter of existing files in the same directory
    (falling back to parent directories, then the first path segment).

    Examples:
        dia docs vcxproj-add DiaCore "NewModule\\NewModule.h" --filter NewModule
        dia docs vcxproj-add DiaCore "NewModule\\NewModule.cpp" --filter NewModule
        dia docs vcxproj-add DiaTests "DiaCore\\TestNewModule.cpp"
    """
    repo_root = find_repo_root(__file__)
    is_header = file_path.lower().endswith((".h", ".hpp", ".hxx"))

    # Find the vcxproj file
    candidates = list(repo_root.rglob(f"{project}.vcxproj"))
    candidates = [c for c in candidates if ".claude" not in str(c) and "node_modules" not in str(c)]

    if not candidates:
        raise click.ClickException(f"Could not find {project}.vcxproj in repo")
    if len(candidates) > 1:
        click.echo(f"Multiple matches found, using first: {candidates[0]}")

    vcxproj_path = candidates[0]
    filters_path = vcxproj_path.with_suffix(".vcxproj.filters")

    if not filter_name:
        filter_name = infer_filter(filters_path, file_path)

    if dry_run:
        tag = "ClInclude" if is_header else "ClCompile"
        click.echo(f"[dry-run] Would add to {vcxproj_path.name}:")
        click.echo(f"  <{tag} Include=\"{file_path}\" />")
        if filters_path.exists():
            click.echo(f"  + filters entry under '{filter_name or '(root)'}'")
        return

    added_proj = add_to_vcxproj(vcxproj_path, file_path, is_header)
    added_filt = False
    if filters_path.exists():
        added_filt = add_to_filters(filters_path, file_path, is_header, filter_name)

    if added_proj or added_filt:
        click.echo(f"[dia docs] Added {file_path} to {project}:")
        if added_proj:
            click.echo(f"  vcxproj: {'ClInclude' if is_header else 'ClCompile'} entry added")
        if added_filt:
            click.echo(f"  filters: entry added (filter: {filter_name or 'root'})")
    else:
        click.echo(f"[dia docs] {file_path} already present in {project} — no changes.")


@click.command("vcxproj-repair")
@click.option("--apply", "apply_", is_flag=True, default=False, help="Write the repairs (default: report only).")
def vcxproj_repair(apply_: bool) -> None:
    """Find (and with --apply, repair) items nested inside other items in every
    tracked .vcxproj / .vcxproj.filters. Exits 1 when nested items remain."""
    repo_root = find_repo_root(__file__)
    remaining = 0
    for path in project_files(repo_root):
        text = path.read_bytes().decode("utf-8")
        nested = find_nested_items(text)
        if not nested:
            continue
        rel = path.relative_to(repo_root).as_posix()
        if apply_:
            fixed = repair_nested_items(text)
            left = find_nested_items(fixed)
            if left:
                click.echo(f"  FAIL  {rel}: {len(left)} nested item(s) remain after repair")
                remaining += len(left)
                continue
            path.write_bytes(fixed.encode("utf-8"))
            click.echo(f"  FIXED {rel}: {len(nested)} nested item(s)")
        else:
            click.echo(f"  NESTED {rel}: {len(nested)} item(s), e.g. {nested[0]}")
            remaining += len(nested)
    if remaining:
        raise SystemExit(1)
    click.echo("[dia docs] No nested project items.")
