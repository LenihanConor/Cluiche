from click.testing import CliRunner

from dia_cli.cli_main import cli

_HEADER = """#pragma once
namespace Draoi {
namespace HexWorld {
class WidgetThing {
public:
    int Count() const;
    void Reset();
};
}
}
"""


def _repo(tmp_path, monkeypatch):
    (tmp_path / "Cluiche").mkdir()
    (tmp_path / "Cluiche" / "Cluiche.sln").write_text("", encoding="utf-8")
    monkeypatch.setattr("dia_cli.commands.docs.test_scaffold_cmd.find_repo_root", lambda _f: tmp_path)


_SUITES_TOML = """
[targets.googletest]
stages = ["compile-code"]
[targets.googletest.suites.DiaTests]
project = "Dia/Tests/DiaTests/DiaTests.vcxproj"
exe = "Cluiche/bin/DiaTests/{config}/x64/DiaTests.exe"
layers = ["dia"]
tests_dir = "Dia/Tests/DiaTests"
owns = ["Dia"]
[targets.googletest.suites.DraoiTests]
project = "Draoi/Tests/DraoiTests/DraoiTests.vcxproj"
exe = "Cluiche/bin/DraoiTests/{config}/x64/DraoiTests.exe"
layers = ["draoi"]
tests_dir = "Draoi/Tests/DraoiTests"
owns = ["Draoi"]
"""


def _draoi_header(tmp_path):
    h = tmp_path / "Draoi" / "DraoiHexWorld" / "WidgetThing.h"
    h.parent.mkdir(parents=True)
    h.write_text(_HEADER, encoding="utf-8")
    return h


def test_draoi_header_scaffolds_into_draoi_suite(tmp_path, monkeypatch):
    _repo(tmp_path, monkeypatch)
    (tmp_path / "pipeline.toml").write_text(_SUITES_TOML, encoding="utf-8")
    h = _draoi_header(tmp_path)
    r = CliRunner().invoke(cli, ["docs", "test-scaffold", str(h)])
    assert r.exit_code == 0, r.output
    out = tmp_path / "Draoi" / "Tests" / "DraoiTests" / "DraoiHexWorld" / "TestWidgetThing.cpp"
    text = out.read_text(encoding="utf-8")
    assert "#include <DraoiHexWorld/WidgetThing.h>" in text
    assert "Draoi::HexWorld" in text
    assert "vcxproj-add DraoiTests" in r.output


def test_draoi_header_without_suites_uses_legacy_layout(tmp_path, monkeypatch):
    _repo(tmp_path, monkeypatch)
    h = _draoi_header(tmp_path)
    r = CliRunner().invoke(cli, ["docs", "test-scaffold", str(h)])
    assert r.exit_code == 0, r.output
    out = tmp_path / "Dia" / "Tests" / "DiaTests" / "Draoi" / "TestWidgetThing.cpp"
    assert "Draoi::HexWorld" in out.read_text(encoding="utf-8")


def test_dia_header_unchanged(tmp_path, monkeypatch):
    _repo(tmp_path, monkeypatch)
    h = tmp_path / "Dia" / "DiaFoo" / "Foo.h"
    h.parent.mkdir(parents=True)
    h.write_text("namespace Dia { class Foo { public: void Go(); }; }\n", encoding="utf-8")
    r = CliRunner().invoke(cli, ["docs", "test-scaffold", str(h), "--dry-run"])
    assert r.exit_code == 0, r.output
    assert "#include <DiaFoo/Foo.h>" in r.output


def test_header_outside_library_roots_is_a_clear_error(tmp_path, monkeypatch):
    _repo(tmp_path, monkeypatch)
    h = tmp_path / "Cluiche" / "CoW" / "X.h"
    h.parent.mkdir(parents=True)
    h.write_text("class X {};\n", encoding="utf-8")
    r = CliRunner().invoke(cli, ["docs", "test-scaffold", str(h), "--dry-run"])
    assert r.exit_code != 0
    assert "library root" in r.output
