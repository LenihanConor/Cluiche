"""dia docs precommit — run all pre-commit checks as a deterministic script."""
from __future__ import annotations

import json
import re
import subprocess
from pathlib import Path
from typing import List, Tuple

import click

from dia_cli.utils.repo_root import find_repo_root


_FORBIDDEN_PATTERNS = [
    (r'#include\s*<iostream>', "Use DIA_LOG_* instead of iostream", True),
    (r'using\s+namespace\s+std\s*;', "Never use 'using namespace std'", True),
    (r'\bGetStatic\s*\(', "Singleton without approval (GetStatic)", False),
    (r'\bsInstance\b', "Singleton without approval (sInstance)", False),
]

# Patterns that only apply under some paths: (pattern, message, is_error, include path regex, exclude path regex).
# Paths are matched with forward slashes.
_SCOPED_FORBIDDEN_PATTERNS = [
    # CoW.exe builds with RuntimeTypeInfo=false (CoWTests has it on): a dynamic_cast passes the tests and throws
    # std::__non_rtti_object in the game. Resolve by type id + static_cast (see ParticipantProviders.h).
    (r'\bdynamic_cast\s*<', "dynamic_cast in CoW game code: CoW.exe has no RTTI (use a type id + static_cast)", True,
     r'(^|/)Cluiche/CoW/', r'/(Tests|Testing)/'),
    # DiaInspectorDataContract: SimPU modules publish over the InspectorPublish stream and never touch the DebugServer.
    # Allow-listed: the Main/Render-PU host modules, the Main-PU InspectorSources/, and ValueSchemaModule (kAny; it
    # resolves the server for its query registry). DebugServerService stays for the CluicheTest SimPU reader
    # (CellLayersViewerTestStageModule), which lives outside this directory.
    (r'Dia::DebugServer::DebugServer\s*\*|\bDebugServerService\b|DebugServerHostModule(?:\.h|::)',
     "DebugServer reached from a SimPU baseline module: publish over the InspectorPublish stream instead "
     "(allow-list: Main/Render-PU host modules)", True,
     r'(^|/)Cluiche/CluicheGameBaseline/Modules/',
     r'/(Tests|Testing)/|/InspectorSources/|/(DebugServerHostModule|DebugPanelPage|DebugPanelPageModule|'
     r'InspectorSourcesModule|StageCatalogueModule|BootMenuModule|ValueSchemaModule)\.(h|cpp)$'),
]


def _get_staged_files(repo_root: Path) -> List[Path]:
    result = subprocess.run(
        ["git", "diff", "--cached", "--name-only", "--diff-filter=ACMR"],
        cwd=repo_root, capture_output=True, text=True
    )
    if result.returncode != 0:
        result = subprocess.run(
            ["git", "diff", "--name-only", "--diff-filter=ACMR", "HEAD"],
            cwd=repo_root, capture_output=True, text=True
        )
    files = [repo_root / f.strip() for f in result.stdout.strip().splitlines() if f.strip()]
    return files


def _get_modified_files(repo_root: Path) -> List[Path]:
    result = subprocess.run(
        ["git", "status", "--porcelain"],
        cwd=repo_root, capture_output=True, text=True
    )
    files = []
    for line in result.stdout.strip().splitlines():
        if len(line) > 3:
            status = line[:2]
            filepath = line[3:].strip()
            if status.strip() and not status.startswith("?"):
                files.append(repo_root / filepath)
    return files


def _check_forbidden_patterns(files: List[Path]) -> List[Tuple[str, str, bool]]:
    issues: List[Tuple[str, str, bool]] = []
    cpp_files = [f for f in files if f.suffix in (".h", ".hpp", ".cpp", ".inl")]

    for f in cpp_files:
        if not f.exists():
            continue
        try:
            text = f.read_text(encoding="utf-8", errors="ignore")
        except OSError:
            continue

        for pattern, message, is_error in _FORBIDDEN_PATTERNS:
            for m in re.finditer(pattern, text):
                line_num = text[:m.start()].count("\n") + 1
                issues.append((f"{f.name}:{line_num}", message, is_error))

        posix = str(f).replace("\\", "/")
        for pattern, message, is_error, include, exclude in _SCOPED_FORBIDDEN_PATTERNS:
            if not re.search(include, posix) or re.search(exclude, posix):
                continue
            for m in re.finditer(pattern, text):
                line_num = text[:m.start()].count("\n") + 1
                issues.append((f"{f.name}:{line_num}", message, is_error))

    return issues


_TEST_HYGIENE_PATTERNS = [
    (r"\bDISABLED_", "Disabled test (DISABLED_)"),
    (r"\bSUCCEED\(\)\s*;", "Bare SUCCEED() hides an empty test"),
    (r"\bGTEST_SKIP\b", "Skipped test (GTEST_SKIP)"),
    (r"Test removed", "'Test removed' marker - a test was deleted/disabled"),
]


_E2E_EDITOR_DIR = "Cluiche/Tests/E2E/scenarios/cluicheeditor/"
_E2E_SLEEP_PATTERN = (r"\btime\.sleep\s*\(",
                      "time.sleep in an editor scenario - use the polled helpers (wait_for/wait_until/wait_native)")


def _is_editor_scenario(f: Path) -> bool:
    return _E2E_EDITOR_DIR in f.as_posix() and f.suffix == ".py"


def _is_tests_file(f: Path) -> bool:
    return "Tests" in f.parts and f.suffix in (".h", ".hpp", ".cpp", ".inl")


def _git_added_lines(repo_root: Path):
    """Return a callable file -> set of added line numbers (None = scan whole file)."""
    def lookup(f: Path):
        r = subprocess.run(
            ["git", "diff", "-U0", "HEAD", "--", str(f)],
            cwd=repo_root, capture_output=True, text=True)
        if r.returncode != 0 or not r.stdout.strip():
            return None
        added = set()
        for m in re.finditer(r"^@@ -\S+ \+(\d+)(?:,(\d+))? @@", r.stdout, re.M):
            start, n = int(m.group(1)), int(m.group(2) or 1)
            added.update(range(start, start + n))
        return added
    return lookup


def _check_test_hygiene(files: List[Path], added_lines) -> List[Tuple[str, str, bool]]:
    """Hard-fail disabled/skipped/hollow-test markers on added lines in Tests/ files."""
    issues: List[Tuple[str, str, bool]] = []
    for f in files:
        editor_scenario = _is_editor_scenario(f)
        if not (_is_tests_file(f) or editor_scenario) or not f.exists():
            continue
        try:
            text = f.read_text(encoding="utf-8", errors="ignore")
        except OSError:
            continue
        only = added_lines(f)
        patterns = list(_TEST_HYGIENE_PATTERNS) if _is_tests_file(f) else []
        if editor_scenario:
            patterns.append(_E2E_SLEEP_PATTERN)
        for pattern, message in patterns:
            for m in re.finditer(pattern, text):
                line_num = text[:m.start()].count("\n") + 1
                if only is None or line_num in only:
                    issues.append((f"{f.name}:{line_num}", message, True))
    return issues


_CODE_ROOTS = ("Dia", "Draoi", "Cluiche")


def _in_code_root(repo_root: Path, f: Path) -> bool:
    """True when f lives under a code root (Dia/, Draoi/, Cluiche/) of the repo."""
    try:
        return f.relative_to(repo_root).parts[0] in _CODE_ROOTS
    except (ValueError, IndexError):
        return False


def _check_vcxproj_sync(repo_root: Path, files: List[Path]) -> List[str]:
    missing: List[str] = []
    new_cpp_files = [
        f for f in files
        if f.suffix in (".h", ".hpp", ".cpp")
        and _in_code_root(repo_root, f)
        and f.exists()
    ]

    for f in new_cpp_files:
        proj_dir = f.parent
        while proj_dir != repo_root:
            vcxproj_candidates = list(proj_dir.glob("*.vcxproj"))
            if vcxproj_candidates:
                vcxproj = vcxproj_candidates[0]
                try:
                    vcx_text = vcxproj.read_text(encoding="utf-8")
                except OSError:
                    break
                rel = str(f.relative_to(proj_dir)).replace("/", "\\")
                if rel not in vcx_text and f.name not in vcx_text:
                    missing.append(f"{f.name} not in {vcxproj.name}")
                break
            proj_dir = proj_dir.parent

    return missing


def _check_nested_project_items(files: List[Path]) -> List[str]:
    """Changed .vcxproj / .vcxproj.filters files must have no item nested in another item."""
    from dia_cli.utils.vcxproj_edit import find_nested_items
    problems: List[str] = []
    for f in files:
        if not f.name.endswith((".vcxproj", ".vcxproj.filters")) or not f.exists():
            continue
        try:
            nested = find_nested_items(f.read_bytes().decode("utf-8"))
        except (click.ClickException, UnicodeDecodeError) as exc:
            problems.append(f"{f.name}: {getattr(exc, 'message', exc)}")
            continue
        if nested:
            problems.append(f"{f.name}: {len(nested)} nested item(s), e.g. {nested[0]} (run `dia docs vcxproj-repair --apply`)")
    return problems


def _check_manifests(repo_root: Path, files: List[Path]) -> List[str]:
    errors: List[str] = []
    manifest_files = [
        f for f in files
        if f.suffix in (".diaapp", ".diagame", ".diastage") and f.exists()
    ]

    for mf in manifest_files:
        try:
            import json
            text = mf.read_text(encoding="utf-8")
            json.loads(text)
        except (json.JSONDecodeError, UnicodeDecodeError, OSError) as e:
            errors.append(f"{mf.name}: {e}")

    return errors


def _conformance_dir(repo_root: Path) -> Path:
    from dia_cli.commands.validate import schema_discovery
    return (repo_root / Path(*schema_discovery.CONFORMANCE_REL)).resolve()


def _under(path: Path, root: Path) -> bool:
    return path == root or root in path.parents


def _in_schemad_folder(f: Path, assets: Path) -> bool:
    """True when a *.schema.json sits in f's folder or any folder above it (up to the asset root)."""
    d = f.resolve().parent
    while _under(d, assets):
        try:
            if any(c.is_file() and c.name.lower().endswith(".schema.json") for c in d.iterdir()):
                return True
        except OSError:
            return False
        if d == assets:
            break
        d = d.parent
    return False


def _schema_candidates(repo_root: Path, files: List[Path]) -> List[Path]:
    """Changed *.schema.json files, plus changed asset *.json that dia validate schema would check.

    A changed asset *.json is a candidate when it carries a top-level string `format`, or when it
    sits in a schema'd folder (so a missing `format` / unparsable JSON is caught). The intentionally
    bad shared fixtures under Dia/DiaValueSchema/Testing are never candidates.
    """
    assets = (repo_root / "Cluiche" / "Assets").resolve()
    fixtures = _conformance_dir(repo_root)
    out: List[Path] = []
    for f in files:
        name = f.name.lower()
        if not name.endswith(".json") or not f.is_file() or name.endswith(".catalogue.json"):
            continue
        rf = f.resolve()
        if _under(rf, fixtures):
            continue
        if name.endswith(".schema.json"):
            out.append(f)
            continue
        if not _under(rf, assets):
            continue
        try:
            doc = json.loads(f.read_text(encoding="utf-8-sig"))
        except (OSError, ValueError, RecursionError):
            doc = None
        if (isinstance(doc, dict) and isinstance(doc.get("format"), str)) or _in_schemad_folder(f, assets):
            out.append(f)
    return out


def _check_schema(repo_root: Path, files: List[Path]) -> Tuple[List[str], List[str]]:
    """Run `dia validate schema` over changed schema/data files; returns (errors, warnings).

    The whole Cluiche/Assets tree is scanned so cross-file refs resolve, but only findings
    whose file is one of the changed files are reported. Nothing is scanned when no
    relevant file changed. A changed schema outside the asset tree is validated on its own
    (one run per file, so same-named files cannot collide).
    """
    candidates = _schema_candidates(repo_root, files)
    if not candidates:
        return [], []

    from dia_cli.commands.validate import schema_discovery

    assets = (repo_root / "Cluiche" / "Assets").resolve()
    names = set()
    outside: List[Path] = []
    for f in candidates:
        rf = f.resolve()
        if assets in rf.parents:
            names.add(rf.relative_to(assets).as_posix())
        else:
            outside.append(f)

    runs: List[Tuple[List[Path], set]] = []
    if names:
        runs.append(([assets], names))
    for f in outside:
        runs.append(([f], {f.name}))

    errors: List[str] = []
    warnings: List[str] = []
    for paths, wanted in runs:
        findings, _checked = schema_discovery.discover_and_validate(paths, None)
        for fd in findings:
            if fd.file not in wanted:
                continue
            line = f"{fd.severity} {fd.file}: {fd.message}"
            (errors if fd.severity == "FAIL" else warnings).append(line)
    return errors, warnings


def _check_value_reference(repo_root: Path, files: List[Path]) -> List[str]:
    """WARN lines when a changed sidecar/ramps/reference page leaves docs/reference/<app>/values.md stale."""
    from dia_cli.commands.docs import value_reference
    return value_reference.precommit_warnings(repo_root, files)


def _check_stage_proves(repo_root: Path) -> Tuple[List[str], int]:
    """Run the stage-proves check (non-strict); returns (broken-link errors, unproven count)."""
    from dia_cli.commands.check import stage_proves
    res = stage_proves.check(repo_root)
    errors = [f"stage '{b.stage}' (game {b.game}): proves path not found: {b.path}"
              for b in res.broken_links]
    return errors, len(res.unproven)


def _check_draoi_boundary(repo_root: Path) -> List[str]:
    """Violations of the Draoi test boundary rule (test.path-literal, same rule as `dia check arch`)."""
    from dia_cli.commands.check.arch_test_suites import check_draoi_boundary
    return [f"{v.source_file}:{v.lineno}: {v.rule} [{v.include_path}]" for v in check_draoi_boundary(repo_root)]


@click.command("precommit")
@click.option("--scope", default=None, help="Limit to files under this path.")
@click.option("--staged", is_flag=True, default=False, help="Check only git-staged files.")
def precommit(scope: str, staged: bool) -> None:
    """Run all pre-commit validation checks (zero AI tokens).

    Checks: forbidden patterns, vcxproj sync, manifest validity.
    Equivalent to /pre-commit skill but runs instantly as a script.

    Examples:
        dia docs precommit
        dia docs precommit --staged
        dia docs precommit --scope Dia/DiaCore
    """
    repo_root = find_repo_root(__file__)

    if staged:
        files = _get_staged_files(repo_root)
    else:
        files = _get_modified_files(repo_root)

    if scope:
        scope_path = (repo_root / scope).resolve()
        files = [f for f in files if str(f.resolve()).startswith(str(scope_path))]

    if not files:
        click.echo("[dia precommit] No files in scope.")
        return

    click.echo(f"[dia precommit] Checking {len(files)} file(s)...\n")

    errors = 0
    warnings = 0

    # Check 1: Forbidden patterns
    forbidden = _check_forbidden_patterns(files)
    forbidden += _check_test_hygiene(files, _git_added_lines(repo_root))
    hard_fails = [f for f in forbidden if f[2]]
    soft_warns = [f for f in forbidden if not f[2]]

    if hard_fails:
        click.echo("  FAIL  Forbidden patterns:")
        for loc, msg, _ in hard_fails:
            click.echo(f"        {loc}: {msg}")
        errors += len(hard_fails)
    elif soft_warns:
        click.echo("  WARN  Forbidden patterns:")
        for loc, msg, _ in soft_warns:
            click.echo(f"        {loc}: {msg}")
        warnings += len(soft_warns)
    else:
        click.echo("  OK    Forbidden patterns")

    # Check 2: vcxproj sync
    vcx_missing = _check_vcxproj_sync(repo_root, files)
    if vcx_missing:
        click.echo("  FAIL  vcxproj sync:")
        for m in vcx_missing:
            click.echo(f"        {m}")
        errors += len(vcx_missing)
    else:
        click.echo("  OK    vcxproj sync")

    nested_problems = _check_nested_project_items(files)
    if nested_problems:
        click.echo("  FAIL  vcxproj structure:")
        for m in nested_problems:
            click.echo(f"        {m}")
        errors += len(nested_problems)
    else:
        click.echo("  OK    vcxproj structure")

    # Check 3: Manifest validity
    manifest_errors = _check_manifests(repo_root, files)
    if manifest_errors:
        click.echo("  FAIL  Manifest validity:")
        for e in manifest_errors:
            click.echo(f"        {e}")
        errors += len(manifest_errors)
    else:
        click.echo("  OK    Manifest validity")

    # Check 4: schema (dia validate schema on changed schema/data files)
    schema_errors, schema_warnings = _check_schema(repo_root, files)
    if schema_errors or schema_warnings:
        click.echo(f"  {'FAIL' if schema_errors else 'WARN'}  schema:")
        for line in schema_errors + schema_warnings:
            click.echo(f"        {line}")
        errors += len(schema_errors)
        warnings += len(schema_warnings)
    elif _schema_candidates(repo_root, files):
        click.echo("  OK    schema")

    # Check 5: value reference page (WARN only, never blocks)
    ref_warnings = _check_value_reference(repo_root, files)
    if ref_warnings:
        click.echo("  WARN  value reference:")
        for line in ref_warnings:
            click.echo(f"        {line}")
        warnings += len(ref_warnings)

    # Check 6: stage-proves (broken links fail; unproven specs informational, non-strict)
    proves_errors, unproven = _check_stage_proves(repo_root)
    if proves_errors:
        click.echo("  FAIL  stage-proves:")
        for line in proves_errors:
            click.echo(f"        {line}")
        errors += len(proves_errors)
    else:
        suffix = f" ({unproven} unproven spec(s), informational)" if unproven else ""
        click.echo(f"  OK    stage-proves{suffix}")

    # Check 7: Draoi test boundary (dia check arch rule test.path-literal)
    boundary = _check_draoi_boundary(repo_root)
    if boundary:
        click.echo("  FAIL  Draoi test boundary:")
        for line in boundary:
            click.echo(f"        {line}")
        errors += len(boundary)
    else:
        click.echo("  OK    Draoi test boundary")

    # Summary
    click.echo("")
    if errors:
        click.echo(f"Result: {errors} ERROR(s), {warnings} WARNING(s) — fix before committing.")
        raise SystemExit(1)
    elif warnings:
        click.echo(f"Result: PASS ({warnings} warning(s))")
    else:
        click.echo("Result: PASS")

    click.echo("")
    click.echo("CI also runs: dia check deps   dia check arch   dia validate manifest")
