"""dia scaffold plugin — create all boilerplate for a new Dia editor plugin."""
from __future__ import annotations

import re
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


# ---------------------------------------------------------------------------
# Editor wiring, solution entry, journey stub
# ---------------------------------------------------------------------------

_EDITOR_VCXPROJ = Path("Cluiche") / "CluicheEditor" / "CluicheEditor.vcxproj"
_EDITOR_FILTERS = Path("Cluiche") / "CluicheEditor" / "CluicheEditor.vcxproj.filters"
_EDITOR_PLAN = Path("Cluiche") / "Tests" / "E2E" / "plans" / "cluicheeditor" / "default.json"


def _journey_rel(n: dict) -> str:
    lower = n["plugin_id_lower"]
    return f"scenarios/cluicheeditor/{lower}/test_{lower}_load.py"


def _add_lib_dependency(text: str, lib: str) -> Tuple[str, int]:
    """Prepend $(LibOutDir)<lib>; to every AdditionalDependencies that lacks it. Returns (text, edits)."""
    token = f"$(LibOutDir){lib};"
    edits = 0

    def repl(m):
        nonlocal edits
        if token in m.group(2):
            return m.group(0)
        edits += 1
        return m.group(1) + token + m.group(2) + m.group(3)

    text = re.sub(r"(<AdditionalDependencies>)(.*?)(</AdditionalDependencies>)", repl, text)
    return text, edits


def _patch_editor_project(n: dict, repo_root: Path, apply: bool) -> List[str]:
    from dia_cli.commands.docs.vcxproj_cmd import add_to_filters, add_to_vcxproj
    from dia_cli.utils.vcxproj_edit import edit_project_file

    project = n["project_name"]
    proj_path = repo_root / _EDITOR_VCXPROJ
    if not proj_path.exists():
        raise click.ClickException(f"{_EDITOR_VCXPROJ} not found")
    done: List[str] = []
    text = proj_path.read_bytes().decode("utf-8")

    cpp_rel = f"..\\..\\Dia\\{project}\\{n['plugin_class']}.cpp"
    if f'Include="{cpp_rel}"' not in text:
        done.append(f"{_EDITOR_VCXPROJ.as_posix()}  (ClCompile {n['plugin_class']}.cpp)")
        if apply:
            add_to_vcxproj(proj_path, cpp_rel, is_header=False)
            filters_path = repo_root / _EDITOR_FILTERS
            if filters_path.exists():
                add_to_filters(filters_path, cpp_rel, is_header=False, filter_name=None)

    ref_rel = f"..\\..\\Dia\\{project}\\{project}.vcxproj"
    if f'<ProjectReference Include="{ref_rel}"' not in text:
        done.append(f"{_EDITOR_VCXPROJ.as_posix()}  (ProjectReference {project})")
        if apply:
            block = (f'    <ProjectReference Include="{ref_rel}">\n'
                     f'      <Project>{_make_guid(project)}</Project>\n'
                     f'    </ProjectReference>')
            edit_project_file(proj_path, [("ProjectReference", block)])

    if apply:
        text = proj_path.read_bytes().decode("utf-8")
    new_text, lib_edits = _add_lib_dependency(text, f"{project}.lib")
    if lib_edits:
        done.append(f"{_EDITOR_VCXPROJ.as_posix()}  (AdditionalDependencies {project}.lib x{lib_edits})")
        if apply:
            proj_path.write_bytes(new_text.encode("utf-8"))
    return done


def _wire_solution(n: dict, repo_root: Path, apply: bool) -> List[str]:
    from dia_cli.commands.check.sln_sync import run_sln_sync
    from dia_cli.commands.scaffold.sln_cmd import add_project_to_solution, solution_has_project

    project = n["project_name"]
    sln_path = repo_root / "Cluiche" / "Cluiche.sln"
    if not sln_path.exists():
        raise click.ClickException(f"Solution not found: {sln_path}")
    done: List[str] = []
    if not solution_has_project(sln_path.read_text(encoding="utf-8"), project):
        done.append(f"Cluiche/Cluiche.sln  (add {project})")
        if apply:
            add_project_to_solution(repo_root, project, folder="library")
    if apply:
        changes, _warnings, _code = run_sln_sync(repo_root=repo_root, dry_run=False)
        done.extend(f"Cluiche/Cluiche.sln  (sln-sync: {c})" for c in changes if "already in sync" not in c)
    return done


def _patch_plan(n: dict, repo_root: Path, apply: bool) -> List[str]:
    path = repo_root / _EDITOR_PLAN
    if not path.exists():
        return []
    rel = _journey_rel(n)
    text = path.read_bytes().decode("utf-8")
    if f'"{rel}"' in text:
        return []
    if apply:
        m = re.search(r'("scenarios"\s*:\s*\[)(.*?)(\n?[ \t]*\])', text, re.S)
        if not m:
            raise click.ClickException(f"{_EDITOR_PLAN.as_posix()}: no scenarios list")
        nl = "\r\n" if "\r\n" in text else "\n"
        indent = re.search(r'\n([ \t]*)"', m.group(2))
        pad = indent.group(1) if indent else "        "
        body = m.group(2).rstrip()
        sep = "," if body.strip() else ""
        text = text[:m.start()] + m.group(1) + body + sep + nl + pad + f'"{rel}"' + m.group(3) + text[m.end():]
        path.write_bytes(text.encode("utf-8"))
    return [f"{_EDITOR_PLAN.as_posix()}  (scenario {rel})"]


def _write_journey(n: dict, repo_root: Path, apply: bool) -> List[str]:
    tokens = {"Name": n["name"], "Project": n["project_name"], "Lower": n["plugin_id_lower"]}
    dest = repo_root / "Cluiche" / "Tests" / "E2E" / _journey_rel(n)
    text = _substitute((TEMPLATE_DIR / "journey.py.tmpl").read_text(encoding="utf-8"), tokens)
    if dest.exists() and dest.read_text(encoding="utf-8") == text:
        return []
    if apply:
        dest.parent.mkdir(parents=True, exist_ok=True)
        with open(dest, "w", encoding="utf-8", newline="\n") as f:
            f.write(text)
    return [f"Cluiche/Tests/E2E/{_journey_rel(n)}  (journey stub)"]


def _editor_wiring(n: dict, repo_root: Path, apply: bool) -> List[str]:
    """Wire the plug-in into CluicheEditor, the solution and the editor journey plan.

    Idempotent. With apply=False nothing is written; returns what would be edited."""
    done: List[str] = []
    done += _patch_editor_project(n, repo_root, apply)
    done += _wire_solution(n, repo_root, apply)
    done += _write_journey(n, repo_root, apply)
    done += _patch_plan(n, repo_root, apply)
    return done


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
        click.echo("\nA real run also wires CluicheEditor.vcxproj, Cluiche.sln and the editor journey plan.")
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
    click.echo(f"\nWired {n['project_name']}: CluicheEditor.vcxproj (ClCompile, ProjectReference, lib), "
               "Cluiche.sln (+ sln-sync), journey stub + plan, pipeline.toml.")
    click.echo(f"Next: build, then run the {n['plugin_id_lower']} journey.")
