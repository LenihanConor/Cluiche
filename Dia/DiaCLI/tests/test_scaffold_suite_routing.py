"""DiaTestSuites Feature 1, Task 6: path consumers read the suite table."""
import textwrap

import pytest
from click.testing import CliRunner

from dia_cli.cli_main import cli

TOML = """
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


@pytest.fixture
def repo(tmp_path, monkeypatch):
    (tmp_path / "Cluiche").mkdir()
    (tmp_path / "pipeline.toml").write_text(textwrap.dedent(TOML), encoding="utf-8")
    monkeypatch.setattr("dia_cli.commands.docs.test_scaffold_cmd.find_repo_root", lambda _f: tmp_path)
    return tmp_path


def _header(repo, rel, body):
    h = repo / rel
    h.parent.mkdir(parents=True, exist_ok=True)
    h.write_text(body, encoding="utf-8")
    return h


def test_dia_header_goes_to_the_dia_suite_dir_with_vcxproj_hint(repo):
    h = _header(repo, "Dia/DiaFoo/Foo.h", "namespace Dia { class Foo { public: void Go(); }; }\n")
    r = CliRunner().invoke(cli, ["docs", "test-scaffold", str(h)])
    assert r.exit_code == 0, r.output
    assert (repo / "Dia/Tests/DiaTests/DiaFoo/TestFoo.cpp").exists()
    assert "dia docs vcxproj-add DiaTests" in r.output


def test_draoi_header_goes_to_the_draoi_suite_dir(repo):
    h = _header(repo, "Draoi/DraoiHexWorld/W.h", "namespace Draoi { class W { public: void Go(); }; }\n")
    r = CliRunner().invoke(cli, ["docs", "test-scaffold", str(h)])
    assert r.exit_code == 0, r.output
    assert (repo / "Draoi/Tests/DraoiTests/DraoiHexWorld/TestW.cpp").exists()
    assert "dia docs vcxproj-add DraoiTests" in r.output


def test_diagnose_app_out_names_come_from_suite_exes(repo):
    from dia_cli.cli import diagnose
    assert diagnose.googletest_out_names(repo) == ["DiaTests", "DraoiTests"]


def test_diagnose_googletest_out_names_fall_back_without_toml(tmp_path):
    from dia_cli.cli import diagnose
    assert diagnose.googletest_out_names(tmp_path) == ["GoogleTests"]
