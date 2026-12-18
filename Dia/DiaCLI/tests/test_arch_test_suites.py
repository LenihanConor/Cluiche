"""DiaTestSuites Feature 4: test.* rules of `dia check arch` (fixtures built in tmp_path)."""
from pathlib import Path

from dia_cli.commands.check.arch_checker import format_violations, run_arch_check
from dia_cli.commands.check.arch_tower import build_tower_data, render_tower_html

_DIR = {"DiaTests": "Dia/Tests/DiaTests", "DraoiTests": "Draoi/Tests/DraoiTests",
        "CoWTests": "Cluiche/CoW/Tests", "CluicheTests": "Cluiche/CluicheTest/Tests",
        "GoogleTests": "Cluiche/Tests/GoogleTests"}
_LAYERS = {"DiaTests": ["dia"], "DraoiTests": ["draoi"], "CoWTests": ["cow"],
           "CluicheTests": ["cluiche"], "GoogleTests": ["dia", "cluiche"]}


def _suite(repo: Path, name: str, refs=(), sources=(), incdirs="$(ProjectDir);$(RepoRoot)Dia;$(RepoRoot)External\\x",
           files=None, deploy=()) -> None:
    """Write one suite: a vcxproj, optional source files (rel to the suite dir) and a toml entry."""
    d = _DIR[name]
    (repo / d).mkdir(parents=True, exist_ok=True)
    items = "".join(f'<ProjectReference Include="{r}"/>' for r in refs)
    items += "".join(f'<ClCompile Include="{s}"/>' for s in sources)
    (repo / d / f"{name}.vcxproj").write_text(
        f"<Project><ItemDefinitionGroup><ClCompile><AdditionalIncludeDirectories>{incdirs};"
        f"%(AdditionalIncludeDirectories)</AdditionalIncludeDirectories></ClCompile></ItemDefinitionGroup>"
        f"<ItemGroup>{items}</ItemGroup></Project>", encoding="utf-8")
    for rel, text in (files or {}).items():
        (repo / d / rel).parent.mkdir(parents=True, exist_ok=True)
        (repo / d / rel).write_text(text, encoding="utf-8")
    layers = ", ".join(f'"{x}"' for x in _LAYERS[name])
    toml = (f'\n[targets.googletest.suites.{name}]\nproject = "{d}/{name}.vcxproj"\n'
            f'exe = "x/{name}.exe"\nlayers = [{layers}]\ntests_dir = "{d}"\n')
    if deploy:
        toml += f"[targets.googletest.suites.{name}.deploy]\nfiles = [" + ", ".join(
            f'{{ src = "{s}", dest = "$(OutDir)" }}' for s in deploy) + "]\n"
    p = repo / "pipeline.toml"
    if not p.exists():
        p.write_text('[targets.googletest]\nstages = ["compile-code"]\n', encoding="utf-8")
    p.write_text(p.read_text(encoding="utf-8") + toml, encoding="utf-8")


def _rules(repo: Path) -> list:
    return [v for v in run_arch_check(repo)[0] if v.kind == "test"]


def _one(repo: Path, rule: str):
    found = [v for v in _rules(repo) if v.rule.startswith(rule)]
    assert len(found) == 1, [(v.rule, v.include_path) for v in _rules(repo)]
    return found[0]


def test_clean_fixture_has_no_findings(tmp_path):
    _suite(tmp_path, "DiaTests", refs=["..\\..\\DiaCore\\DiaCore.vcxproj"], sources=["A.cpp"],
           files={"A.cpp": '#include <DiaCore/X.h>\n// Cluiche/Assets/x\nconst char* p = "Cluiche/out/x";\n'},
           deploy=["External/Python311/python311.dll"])
    _suite(tmp_path, "CoWTests", refs=["..\\..\\..\\Draoi\\D.vcxproj", "..\\..\\CluicheGameBaseline\\B.vcxproj"],
           files={"A.cpp": "#include <CoW/X.h>\n#include <DraoiHexWorld/Y.h>\n#include <CluicheGameBaseline/Z.h>\n"})
    assert _rules(tmp_path) == []


def test_project_ref_dia_to_draoi_fails(tmp_path):
    _suite(tmp_path, "DiaTests", refs=["..\\..\\..\\Draoi\\Tests\\DraoiTests\\DraoiTests.vcxproj"])
    v = _one(tmp_path, "test.project-ref")
    assert v.from_module == "DiaTests" and v.source_file.endswith("DiaTests.vcxproj")
    assert "DraoiTests.vcxproj" in v.include_path
    assert run_arch_check(tmp_path)[2] == 1


def test_project_ref_cow_and_cluiche_may_not_see_each_other(tmp_path):
    _suite(tmp_path, "CoWTests", refs=["..\\..\\CluicheTest\\CluicheTest.vcxproj"])
    _suite(tmp_path, "CluicheTests", refs=["..\\..\\CoW\\CoW.vcxproj"])
    found = [v for v in _rules(tmp_path) if v.rule.startswith("test.project-ref")]
    assert sorted(v.from_module for v in found) == ["CluicheTests", "CoWTests"]


def test_source_root_fires(tmp_path):
    _suite(tmp_path, "DraoiTests", sources=["..\\..\\..\\Cluiche\\CoW\\Foo.cpp", "Ok.cpp"])
    assert "CoW" in _one(tmp_path, "test.source-root").include_path


def test_include_dir_fires_but_external_and_macros_ok(tmp_path):
    _suite(tmp_path, "DiaTests", incdirs="$(ProjectDir);$(RepoRoot)Draoi;$(RepoRoot)External\\a;$(Foo)")
    assert _one(tmp_path, "test.include-dir").include_path == "$(RepoRoot)Draoi"


def test_include_cow_in_dia_source_fails(tmp_path):
    _suite(tmp_path, "DiaTests", files={"A.cpp": '#include <DiaCore/X.h>\n#include <CoW/Foo.h>\n'})
    v = _one(tmp_path, "test.include")
    assert (v.source_file, v.lineno, v.include_path) == ("Dia/Tests/DiaTests/A.cpp", 2, "CoW/Foo.h")


def test_include_prefix_rules_by_layer(tmp_path):
    _suite(tmp_path, "DraoiTests", files={"A.cpp": "#include <DraoiX/a.h>\n#include <CluicheTest/a.h>\n"})
    _suite(tmp_path, "CoWTests", files={"A.cpp": "#include <CluicheEditor/a.h>\n#include <Cluiche/CluicheTest/b.h>\n"})
    found = {(v.from_module, v.include_path) for v in _rules(tmp_path)}
    assert found == {("DraoiTests", "CluicheTest/a.h"), ("CoWTests", "CluicheEditor/a.h"),
                     ("CoWTests", "Cluiche/CluicheTest/b.h")}


def test_deploy_src_fires(tmp_path):
    _suite(tmp_path, "DraoiTests", deploy=["Cluiche/Assets/x.json", "External/Python311/python311.dll"])
    v = _one(tmp_path, "test.deploy-src")
    assert v.source_file == "pipeline.toml" and v.include_path == "Cluiche/Assets/x.json"


def test_path_literal_fires_in_string_not_comment_or_out(tmp_path):
    _suite(tmp_path, "DiaTests", files={"A.cpp": (
        '// Cluiche/Assets/comment.json\n/* Cluiche/CoW/block */\n'
        'auto a = "Cluiche/out/x";\nauto b = "Cluiche/bin/y";\nauto c = "Cluiche/Assets/x.json";\n')})
    v = _one(tmp_path, "test.path-literal")
    assert v.lineno == 5 and v.include_path == "Cluiche/Assets/x.json"


def test_path_literal_not_checked_in_app_suites(tmp_path):
    _suite(tmp_path, "CoWTests", files={"A.cpp": 'auto c = "Cluiche/Assets/x.json";\n'})
    assert _rules(tmp_path) == []


def test_spanning_google_tests_has_no_findings(tmp_path):
    _suite(tmp_path, "GoogleTests", refs=["..\\..\\..\\Draoi\\D.vcxproj", "..\\..\\CoW\\C.vcxproj"],
           files={"A.cpp": '#include <CoW/a.h>\nauto c = "Cluiche/Assets/x";\n'}, deploy=["Cluiche/Assets/x"])
    assert _rules(tmp_path) == []


def test_missing_pipeline_toml_or_vcxproj_is_not_an_error(tmp_path):
    assert _rules(tmp_path) == []
    (tmp_path / "pipeline.toml").write_text(
        '[targets.googletest.suites.DiaTests]\nproject = "nope.vcxproj"\nexe = "e"\nlayers = ["dia"]\n', encoding="utf-8")
    assert _rules(tmp_path) == []


def test_output_names_suite_file_and_reference(tmp_path):
    _suite(tmp_path, "DiaTests", files={"A.cpp": "#include <CoW/Foo.h>\n"})
    text = format_violations(*run_arch_check(tmp_path)[:2])
    assert "DiaTests" in text and "A.cpp:1" in text and "CoW/Foo.h" in text and "test.include" in text


def test_tower_html_shows_suite_and_finding(tmp_path):
    _suite(tmp_path, "DiaTests", files={"A.cpp": "#include <CoW/Foo.h>\n"})
    _suite(tmp_path, "CoWTests")
    violations = run_arch_check(tmp_path)[0]
    data = build_tower_data(tmp_path, violations)
    assert {s["name"] for s in data["suites"]} == {"DiaTests", "CoWTests"}
    assert any(o["kind"] == "test" and o["f"] == "DiaTests" for o in data["other"])
    html = render_tower_html(data)
    assert "DiaTests" in html and "CoW/Foo.h" in html and "test.include" in html


# --- DraoiTestDatasets Feature 4: Draoi test code and data must not name CoW ---------------------------------

def _draoi_file(repo: Path, rel: str, text: str) -> None:
    p = repo / "Draoi" / rel
    p.parent.mkdir(parents=True, exist_ok=True)
    p.write_text(text, encoding="utf-8")


def _guard(repo: Path) -> list:
    return [v for v in _rules(repo) if v.rule.startswith("test.path-literal") and "Draoi test" in v.rule]


def test_guard_flags_cluiche_path_literal_in_testing_folder(tmp_path):
    _draoi_file(tmp_path, "DraoiX/Testing/Helper.h", 'int a;\nauto p = "Cluiche/Assets/x.json";\n')
    (v,) = _guard(tmp_path)
    assert v.source_file == "Draoi/DraoiX/Testing/Helper.h" and v.lineno == 2
    assert v.include_path == "Cluiche/" and "CoW" in v.rule


def test_guard_flags_cow_include_identifier_and_shipped_names(tmp_path):
    _draoi_file(tmp_path, "Tests/DraoiTests/A.cpp", "#include <Shared/CoWThing.h>\n")
    _draoi_file(tmp_path, "Tests/DraoiTests/B.cpp", "#include <CoW/Thing.h>\n")
    _draoi_file(tmp_path, "Tests/DraoiTests/C.cpp", "auto id = CoW::Node::Corridor;\n")
    for i, name in enumerate(("Hearth", "Nexus", "Throne", "FirstShores", "WildReaches", "AncientInteriors")):
        _draoi_file(tmp_path, f"DraoiX/Testing/N{i}.json", f'{{"name": "{name}"}}\n')
    found = {Path(v.source_file).name for v in _guard(tmp_path)}
    assert found == {"A.cpp", "B.cpp", "C.cpp"} | {f"N{i}.json" for i in range(6)}


def test_guard_allows_format_ids_spec_paths_filters_and_production_code(tmp_path):
    _draoi_file(tmp_path, "DraoiX/Testing/Data/biomes.json", '{"format": "cow.biomes", "x": "Biome.Forest"}\n')
    _draoi_file(tmp_path, "DraoiX/Testing/H.h", "// Spec: docs/specs/applications/cow/systems/x.md\n")
    _draoi_file(tmp_path, "Tests/DraoiTests/DraoiTests.vcxproj.filters", '<Filter Include="CoW"/>\n')
    _draoi_file(tmp_path, "Tests/DraoiTests/DraoiTests.vcxproj", '<Cl Include="Cluiche/CoW/x.cpp"/>\n')
    _draoi_file(tmp_path, "DraoiX/Production.cpp", 'const char* kLog = "CoW";\n')
    _draoi_file(tmp_path, "DraoiX/Testing/out/Gen.txt", "CoW\n")
    assert _guard(tmp_path) == []


def test_guard_runs_without_pipeline_toml_and_names_file_line_in_output(tmp_path):
    _draoi_file(tmp_path, "DraoiX/Testing/Helper.h", "// ok\n// CoW leak\n")
    text = format_violations(*run_arch_check(tmp_path)[:2])
    assert "Helper.h:2" in text and "test.path-literal" in text and "CoW" in text
