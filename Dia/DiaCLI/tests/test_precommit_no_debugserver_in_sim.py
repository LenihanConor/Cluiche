"""A SimPU baseline module must not reach the DebugServer: SimPU data goes out over the InspectorPublish stream
(DiaInspectorDataContract). Main/Render-PU host modules are allow-listed in the rule."""
from pathlib import Path

from dia_cli.commands.docs.precommit_cmd import _check_forbidden_patterns

MODULES = "Cluiche/CluicheGameBaseline/Modules/"


def _f(tmp_path, rel, body):
    p = tmp_path / rel
    p.parent.mkdir(parents=True, exist_ok=True)
    p.write_text(body, encoding="utf-8")
    return p


def _hits(issues):
    return [i for i in issues if "DebugServer" in i[1] and "InspectorPublish" in i[1]]


def test_flags_a_debugserver_pointer_in_a_sim_module(tmp_path):
    p = _f(tmp_path, MODULES + "FooInspectorModule.h", "Dia::DebugServer::DebugServer* mDebugServer = nullptr;\n")
    hits = _hits(_check_forbidden_patterns([p]))
    assert len(hits) == 1 and hits[0][0] == "FooInspectorModule.h:1" and hits[0][2] is True


def test_flags_the_service_stream_lookup(tmp_path):
    a = _f(tmp_path, MODULES + "A.cpp", 'app->FindStream(Dia::Core::StringCRC("DebugServerService"));\n')
    b = _f(tmp_path, MODULES + "B.cpp", "FindStream(DebugServerHostModule::kServiceStreamId);\n")
    c = _f(tmp_path, MODULES + "C.cpp", '#include "Modules/DebugServerHostModule.h"\n')
    assert len(_hits(_check_forbidden_patterns([a, b, c]))) == 3


def test_allows_the_main_and_render_pu_host_modules(tmp_path):
    names = ["DebugServerHostModule", "DebugPanelPageModule", "InspectorSourcesModule",
             "StageCatalogueModule", "BootMenuModule", "ValueSchemaModule"]
    files = [_f(tmp_path, MODULES + n + ".cpp", "Dia::DebugServer::DebugServer* s;\n") for n in names]
    assert _hits(_check_forbidden_patterns(files)) == []


def test_allows_main_pu_sources_dir_and_other_projects(tmp_path):
    a = _f(tmp_path, MODULES + "InspectorSources/XSource.cpp", "Dia::DebugServer::DebugServer* s;\n")
    b = _f(tmp_path, "Cluiche/CluicheTest/Modules/Y.cpp", "Dia::DebugServer::DebugServer* s;\n")
    assert _hits(_check_forbidden_patterns([a, b])) == []


def test_the_current_baseline_tree_is_clean():
    root = Path(__file__).resolve().parents[3]
    files = [p for p in (root / "Cluiche/CluicheGameBaseline/Modules").glob("*.*") if p.suffix in (".h", ".cpp")]
    assert files, "no baseline modules found"
    assert _hits(_check_forbidden_patterns(files)) == []
