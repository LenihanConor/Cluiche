"""arch_test_suites: DiaTestSuites Feature 4, test.* boundary rules for each test exe.

A suite may only reach its own layer or below (dia < draoi < cow, cluiche; cow and
cluiche are siblings, both may use CluicheGameBaseline). Suites come from pipeline.toml
and each suite's vcxproj. A suite spanning several layers (the legacy GoogleTests during
the migration) gets no findings.
"""
from __future__ import annotations

import posixpath
import re
from pathlib import Path

_RANK = {"dia": 0, "draoi": 1, "cow": 2, "cluiche": 2}
_ALWAYS = ("External/", "Dia/Tests/")
_ROOTS = {
    "dia": ("Dia/",),
    "draoi": ("Dia/", "Draoi/"),
    "cow": ("Dia/", "Draoi/", "Cluiche/CoW/", "Cluiche/CluicheGameBaseline/"),
    "cluiche": ("Dia/", "Draoi/", "Cluiche/CluicheTest/", "Cluiche/CluicheEditor/",
                "Cluiche/CluicheGameBaseline/", "Cluiche/Assets/CluicheTest/"),
}
# First include segment -> layers whose suites may include it (Dia packages are always fine).
_INCLUDE_APPS = {"CoW": ("cow",), "CluicheTest": ("cluiche",), "CluicheEditor": ("cluiche",),
                 "CluicheGameBaseline": ("cow", "cluiche")}

_REF_RE = re.compile(r'<ProjectReference\s+Include="([^"]+)"')
_SRC_RE = re.compile(r'<(?:ClCompile|ClInclude)\s+Include="([^"]+)"')
_INCDIR_RE = re.compile(r"<AdditionalIncludeDirectories>([^<]*)</AdditionalIncludeDirectories>")
_INCLUDE_RE = re.compile(r'^\s*#\s*include\s+([<"])([^>"]+)[>"]', re.M)
_TOKEN_RE = re.compile(r'"(?:\\.|[^"\\\n])*"|//[^\n]*|/\*.*?\*/', re.S)
_APP_PATH_RE = re.compile(r"(?<![\w])Cluiche(?:/|\\\\|\\)+(?!(?:out|bin)\b)\w+")
_SOURCE_EXTS = {".h", ".hpp", ".inl", ".cpp", ".cc"}


def suite_layer(layers: list[str]) -> str | None:
    """The suite's highest layer, or None for a suite that spans layers (no findings)."""
    known = [x for x in layers if x in _RANK]
    if not known:
        return None
    apps = {x for x in known if x in ("cow", "cluiche")}
    if len(apps) > 1 or ("dia" in known and apps):
        return None
    return max(known, key=lambda x: _RANK[x])


def _allowed(path: str, roots: tuple[str, ...], tests_dir: str, external: bool = True) -> bool:
    p = path.strip("/") + "/"
    prefixes = list(roots) + ([_ALWAYS[0]] if external else []) + [_ALWAYS[1]]
    if tests_dir:
        prefixes.append(tests_dir.strip("/") + "/")
    return any(p.startswith(x) for x in prefixes)


def _resolve(value: str, proj_dir: str) -> str | None:
    """Repo-relative path for a vcxproj value, or None when it cannot be resolved."""
    v = value.strip().replace("\\", "/")
    if v.startswith("$(ProjectDir)"):
        v = posixpath.join(proj_dir, v[len("$(ProjectDir)"):])
    elif v.startswith("$(RepoRoot)"):
        v = v[len("$(RepoRoot)"):]
    elif "$(" in v or "%(" in v or ":" in v or v.startswith("/"):
        return None
    else:
        v = posixpath.join(proj_dir, v)
    if "$(" in v or "%(" in v:
        return None
    v = posixpath.normpath(v)
    return None if v in ("", ".") or v.startswith("..") else v


def _finding(suite: str, rule: str, why: str, file: str, line: int, ref: str):
    from .arch_checker import ArchViolation
    return ArchViolation(from_module=suite, to_module=ref, rule=f"{rule}: {why}",
                         source_file=file, lineno=line, include_path=ref, kind="test")


def load_suites(repo_root: Path) -> list:
    """The googletest target's suites; empty when pipeline.toml or the target is absent."""
    from dia_cli.commands.pipeline.pipeline_config import PipelineConfigError, load_pipeline_config
    try:
        target = load_pipeline_config(repo_root).targets.get("googletest")
    except PipelineConfigError:
        return []
    return list(target.suites) if target else []


def check_test_suites(repo_root: Path) -> list:
    out: list = check_draoi_boundary(repo_root)
    for suite in load_suites(repo_root):
        layer = suite_layer(suite.layers)
        if layer:
            out.extend(_check_suite(repo_root, suite, layer))
    return out


def _check_suite(repo_root: Path, suite, layer: str) -> list:
    roots = _ROOTS[layer]
    tests_dir = suite.tests_dir.replace("\\", "/").strip("/")
    name = suite.name
    out: list = []
    proj_rel = suite.project.replace("\\", "/")
    proj_dir = posixpath.dirname(proj_rel)

    for s in suite.deploy:
        src = s.src.replace("\\", "/")
        if not _allowed(src, roots, tests_dir):
            out.append(_finding(name, "test.deploy-src", f"deploy source outside the {layer} layer",
                                "pipeline.toml", 0, src))

    proj = repo_root / proj_rel
    if proj.is_file():
        text = proj.read_text(encoding="utf-8", errors="replace")

        def scan(regex, rule, why, values):
            for m in regex.finditer(text):
                for raw in values(m.group(1)):
                    path = _resolve(raw, proj_dir)
                    if path is None:
                        continue
                    if rule == "test.project-ref":
                        path = posixpath.dirname(path)
                    if not _allowed(path, roots, tests_dir):
                        line = text.count("\n", 0, m.start()) + 1
                        out.append(_finding(name, rule, why, proj_rel, line, raw.replace("\\", "/")))

        one = lambda v: [v]  # noqa: E731
        scan(_REF_RE, "test.project-ref", f"project outside the {layer} layer or below", one)
        scan(_SRC_RE, "test.source-root", f"source outside the tests dir or the {layer} layer", one)
        scan(_INCDIR_RE, "test.include-dir", f"include directory outside the {layer} layer or External",
             lambda v: [x for x in v.split(";") if x.strip()])

    tdir = repo_root / tests_dir if tests_dir else None
    if tdir and tdir.is_dir():
        for src in sorted(f for f in tdir.rglob("*") if f.suffix in _SOURCE_EXTS):
            out.extend(_check_source(repo_root, name, layer, roots, tests_dir, src))
    return out


def _check_source(repo_root: Path, name: str, layer: str, roots, tests_dir: str, src: Path) -> list:
    rel = src.relative_to(repo_root).as_posix()
    try:
        text = src.read_text(encoding="utf-8", errors="replace")
    except OSError:
        return []
    out: list = []
    for m in _INCLUDE_RE.finditer(text):
        inc = m.group(2).strip().replace("\\", "/")
        line = text.count("\n", 0, m.start(2)) + 1
        if inc.startswith("."):
            target = posixpath.normpath(posixpath.join(posixpath.dirname(rel), inc))
            bad = not _allowed(target, roots, tests_dir)
        else:
            parts = inc.split("/")
            if parts[0] == "Cluiche" and len(parts) > 1:
                parts = parts[1:]
            allowed_in = _INCLUDE_APPS.get(parts[0])
            if allowed_in is None and parts[0].startswith("Draoi"):
                allowed_in = ("draoi", "cow", "cluiche")
            bad = allowed_in is not None and layer not in allowed_in
        if bad:
            out.append(_finding(name, "test.include", f"include reaches above the {layer} layer", rel, line, inc))
    if layer in ("dia", "draoi"):
        for m in _TOKEN_RE.finditer(text):
            lit = m.group(0)
            if lit.startswith('"') and (hit := _APP_PATH_RE.search(lit)):
                line = text.count("\n", 0, m.start()) + 1
                out.append(_finding(name, "test.path-literal",
                                    f"{layer} test names an application folder", rel, line,
                                    lit[1:-1].replace("\\\\", "/")))
    return out


# DraoiTestDatasets Feature 4: Draoi test helpers and DraoiTests must not name CoW or its shipped data.
# Scope (ODQ 1): `Draoi/**/Testing/**` and `Draoi/Tests/**`, code and data. Allowed: lowercase `cow.` format
# ids (hard-coded loader strings), `applications/cow` spec paths, .filters/.vcxproj/.md files.
_BOUNDARY_SKIP_EXTS = {".filters", ".vcxproj", ".user", ".md", ".png", ".bin", ".obj", ".pdb", ".exe", ".dll"}
_BOUNDARY_SKIP_DIRS = {"out", "bin", "x64", "Debug", "Release", ".vs"}
_BOUNDARY_RULES = (
    ("CoW header include", re.compile(r'^\s*#\s*include\s+[<"]([^>"]*(?:Shared/CoW|(?<![\w])CoW/)[^>"]*)[>"]')),
    ("Cluiche/ path literal", re.compile(r"(?<![\w])Cluiche[/\\]")),
    ("the identifier CoW", re.compile(r"CoW")),
    ("a shipped CoW name", re.compile(r"(?<![A-Za-z])(?:Hearth|Nexus|Throne|FirstShores|WildReaches|AncientInteriors)")),
)


def _boundary_files(repo_root: Path):
    draoi = repo_root / "Draoi"
    if not draoi.is_dir():
        return
    for f in sorted(draoi.rglob("*")):
        if not f.is_file() or f.suffix.lower() in _BOUNDARY_SKIP_EXTS:
            continue
        parts = f.relative_to(draoi).parts
        if _BOUNDARY_SKIP_DIRS.intersection(parts[:-1]):
            continue
        if "Testing" in parts[:-1] or (len(parts) > 1 and parts[0] == "Tests"):
            yield f


def check_draoi_boundary(repo_root: Path) -> list:
    """test.path-literal findings for CoW names inside Draoi Testing folders and DraoiTests."""
    out: list = []
    for f in _boundary_files(repo_root):
        try:
            text = f.read_text(encoding="utf-8", errors="replace")
        except OSError:
            continue
        rel = f.relative_to(repo_root).as_posix()
        for i, line in enumerate(text.splitlines(), 1):
            for what, rx in _BOUNDARY_RULES:
                m = rx.search(line)
                if m:
                    ref = (m.group(1) if m.groups() else m.group(0)).replace("\\", "/")
                    out.append(_finding("DraoiTests", "test.path-literal",
                                        f"Draoi test code/data names {what} (Draoi must not know CoW)",
                                        rel, i, ref))
                    break
    return out
