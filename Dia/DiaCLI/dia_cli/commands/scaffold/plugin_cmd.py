"""dia scaffold plugin — create all boilerplate for a new Dia editor plugin."""
from __future__ import annotations

import uuid
from pathlib import Path
from typing import Dict, List, Tuple

import click

from dia_cli.utils.repo_root import find_repo_root


# ---------------------------------------------------------------------------
# Name derivation
# ---------------------------------------------------------------------------

def _derive_names(name: str) -> dict:
    """Derive all name variants from a PascalCase plugin name like 'PipelineEditor'."""
    project_name = f"Dia{name}"
    plugin_class = f"Dia{name}Plugin"
    namespace_name = name
    plugin_id_lower = name.lower()
    ui_path = f"dia://plugins/{plugin_id_lower}/index.html"
    return dict(
        name=name,
        project_name=project_name,
        plugin_class=plugin_class,
        namespace_name=namespace_name,
        plugin_id_lower=plugin_id_lower,
        ui_path=ui_path,
    )


# ---------------------------------------------------------------------------
# GUID generation
# ---------------------------------------------------------------------------

def _make_guid(seed: str) -> str:
    """Generate a deterministic uppercase GUID with braces from a seed string."""
    return "{" + str(uuid.uuid5(uuid.NAMESPACE_DNS, seed)).upper() + "}"


# ---------------------------------------------------------------------------
# Templates (dia_cli/templates/plugin/, simple {{Token}} substitution)
# ---------------------------------------------------------------------------

TEMPLATE_DIR = Path(__file__).resolve().parents[2] / "templates" / "plugin"

# (template path relative to TEMPLATE_DIR, output path relative to Dia/<project>/ with tokens)
_FILE_MAP: List[Tuple[str, str]] = [
    ("Plugin.h.tmpl", "{{Class}}.h"),
    ("Plugin.cpp.tmpl", "{{Class}}.cpp"),
    ("module.md.tmpl", "dia.{{Lower}}.architecture.module.md"),
    ("vcxproj.tmpl", "{{Project}}.vcxproj"),
    ("vcxproj.filters.tmpl", "{{Project}}.vcxproj.filters"),
    ("UI/package.json.tmpl", "UI/package.json"),
    ("UI/tsconfig.json.tmpl", "UI/tsconfig.json"),
    ("UI/vite.config.ts.tmpl", "UI/vite.config.ts"),
    ("UI/src/index.html.tmpl", "UI/src/index.html"),
    ("UI/src/main.tsx.tmpl", "UI/src/main.tsx"),
    ("UI/src/App.tsx.tmpl", "UI/src/App.tsx"),
    ("UI/src/App.test.tsx.tmpl", "UI/src/App.test.tsx"),
    ("UI/src/test/setup.ts.tmpl", "UI/src/test/setup.ts"),
]

# Project items listed as <None> (module doc + UI sources) in the vcxproj / filters.
_NONE_ITEMS: List[Tuple[str, str]] = [
    ("dia.{{Lower}}.architecture.module.md", "Docs"),
    ("UI\\package.json", "UI"),
    ("UI\\tsconfig.json", "UI"),
    ("UI\\vite.config.ts", "UI"),
    ("UI\\src\\index.html", "UI"),
    ("UI\\src\\main.tsx", "UI"),
    ("UI\\src\\App.tsx", "UI"),
    ("UI\\src\\App.test.tsx", "UI"),
    ("UI\\src\\test\\setup.ts", "UI"),
]


def _substitute(text: str, tokens: Dict[str, str]) -> str:
    for key, value in tokens.items():
        text = text.replace("{{" + key + "}}", value)
    return text


def _tokens(n: dict, layout_mode: str) -> Dict[str, str]:
    none_items = "\n".join(
        f'    <None Include="{_substitute(p, {"Lower": n["plugin_id_lower"]})}" />' for p, _ in _NONE_ITEMS
    )
    none_filter_items = "\n".join(
        f'    <None Include="{_substitute(p, {"Lower": n["plugin_id_lower"]})}">\n      <Filter>{f}</Filter>\n    </None>'
        for p, f in _NONE_ITEMS
    )
    return {
        "Name": n["name"],
        "Project": n["project_name"],
        "Class": n["plugin_class"],
        "Lower": n["plugin_id_lower"],
        "UiPath": n["ui_path"],
        "Layout": "FullScreen" if layout_mode == "fullscreen" else "Dockable",
        "Guid": _make_guid(n["project_name"]),
        "UiGuid": _make_guid(f"{n['project_name']}.filter.ui"),
        "DocsGuid": _make_guid(f"{n['project_name']}.filter.docs"),
        "NoneItems": none_items,
        "NoneFilterItems": none_filter_items,
    }


def _render_files(n: dict, layout_mode: str) -> List[Tuple[str, str]]:
    """Return [(path relative to Dia/<project>/, rendered content)]."""
    tokens = _tokens(n, layout_mode)
    out: List[Tuple[str, str]] = []
    for tmpl, dest in _FILE_MAP:
        text = (TEMPLATE_DIR / tmpl).read_text(encoding="utf-8")
        out.append((_substitute(dest, tokens), _substitute(text, tokens)))
    return out


# ---------------------------------------------------------------------------
# pipeline.toml injection
# ---------------------------------------------------------------------------

_PIPELINE_TOML_ANCHOR = '  { src = "Dia/DiaPipelineEditor/UI/dist/*"'
_UI_BUILD_CMD = "node node_modules/typescript/bin/tsc && node node_modules/vite/bin/vite.js build"


def _patched_pipeline_toml(n: dict, text: str) -> Tuple[str, List[str]]:
    """Return (new text, list of what was added). Idempotent; raises ValueError if anchors are missing."""
    added: List[str] = []
    project = n["project_name"]
    lower = n["plugin_id_lower"]

    # ui_builds entry
    if f'cwd = "Dia/{project}/UI"' not in text:
        key = text.find("ui_builds = [")
        if key == -1:
            raise ValueError("pipeline.toml: could not find 'ui_builds = [' for the new UI build entry")
        close = text.find("\n]", key)
        if close == -1:
            raise ValueError("pipeline.toml: unterminated ui_builds list")
        before = text[:close].rstrip()
        if not before.endswith(",") and not before.endswith("["):
            before += ","
        entry = f'  {{ cwd = "Dia/{project}/UI", cmd = "{_UI_BUILD_CMD}" }}'
        text = before + "\n" + entry + text[close:]
        added.append("ui_builds entry")

    # deploy rules
    rules = [
        f'  {{ src = "Dia/{project}/UI/dist/*", dest = "$(OutDir)plugins/{lower}/" }},',
        f'  {{ src = "Dia/{project}/UI/dist/assets/*", dest = "$(OutDir)plugins/{lower}/assets/" }},',
    ]
    missing = [r for r in rules if r not in text]
    if missing:
        anchor_pos = text.find(_PIPELINE_TOML_ANCHOR)
        if anchor_pos == -1:
            raise ValueError("pipeline.toml: could not find insertion anchor for new deploy rules")
        line_start = text.rfind("\n", 0, anchor_pos) + 1
        text = text[:line_start] + "\n".join(missing) + "\n" + text[line_start:]
        added.append("deploy rules (dist/*, dist/assets/*)")
    return text, added


# Hook for task 4 (editor wiring, solution entry, pipeline journey). Returns descriptions of edits.
def _editor_wiring(n: dict, repo_root: Path, apply: bool) -> List[str]:
    return []


# ---------------------------------------------------------------------------
# Click command
# ---------------------------------------------------------------------------

@click.command("plugin")
@click.argument("name")
@click.option(
    "--layout",
    type=click.Choice(["fullscreen", "dockable"], case_sensitive=False),
    default="dockable",
    show_default=True,
    help="Layout mode for the plugin window.",
)
@click.option(
    "--dry-run",
    is_flag=True,
    default=False,
    help="List every file and edit without writing anything.",
)
@click.option(
    "--force",
    is_flag=True,
    default=False,
    help="Overwrite an existing plug-in directory of the same name.",
)
def plugin(name: str, layout: str, dry_run: bool, force: bool) -> None:
    """Scaffold all boilerplate for a new Dia editor plugin.

    NAME is a PascalCase plugin name WITHOUT the 'Dia' prefix, e.g. PipelineEditor.
    """
    layout = layout.lower()
    n = _derive_names(name)
    repo_root = find_repo_root(__file__)

    plugin_dir = repo_root / "Dia" / n["project_name"]
    files = _render_files(n, layout)
    rel = lambda p: str(p.relative_to(repo_root)).replace("\\", "/")

    toml_path = repo_root / "pipeline.toml"
    new_toml = None
    toml_added: List[str] = []
    if toml_path.exists():
        try:
            new_toml, toml_added = _patched_pipeline_toml(n, toml_path.read_text(encoding="utf-8"))
        except ValueError as exc:
            raise click.ClickException(str(exc))
    elif not dry_run:
        raise click.ClickException("pipeline.toml not found in repo root")

    if dry_run:
        click.echo(f"[dry-run] Would create the following for plugin '{n['project_name']}' (nothing written):\n")
        for relpath, _ in files:
            click.echo(f"  Create  {rel(plugin_dir / relpath)}")
        if toml_added:
            click.echo(f"  Patch   pipeline.toml  ({', '.join(toml_added)})")
        else:
            click.echo("  Skip    pipeline.toml  (already wired)")
        for edit in _editor_wiring(n, repo_root, apply=False):
            click.echo(f"  Patch   {edit}")
        if plugin_dir.exists():
            click.echo(f"\n  Note: {rel(plugin_dir)} already exists; a real run needs --force.")
        click.echo(f"\nNext: Add {n['project_name']} to Cluiche.sln and register in PluginLoaderModule.cpp")
        return

    if plugin_dir.exists() and not force:
        raise click.ClickException(
            f"{rel(plugin_dir)} already exists; nothing written. Re-run with --force to overwrite."
        )

    created: List[str] = []
    for relpath, content in files:
        path = plugin_dir / relpath
        path.parent.mkdir(parents=True, exist_ok=True)
        with open(path, "w", encoding="utf-8", newline="\n") as f:
            f.write(content)
        created.append(rel(path))

    if new_toml is not None and toml_added:
        toml_path.write_text(new_toml, encoding="utf-8")

    wiring = _editor_wiring(n, repo_root, apply=True)

    click.echo("")
    for path_str in created:
        click.echo(f"  Created  {path_str}")
    if toml_added:
        click.echo(f"  Patched  pipeline.toml  ({', '.join(toml_added)})")
    else:
        click.echo("  Skipped  pipeline.toml  (already wired)")
    for edit in wiring:
        click.echo(f"  Patched  {edit}")
    click.echo(f"\nNext: Add {n['project_name']} to Cluiche.sln and register in PluginLoaderModule.cpp")
