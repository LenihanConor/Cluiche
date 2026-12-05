"""DiaTestSuites Feature 1, Task 4: `--layer` wiring on run / launch / test googletest."""
import textwrap
from pathlib import Path

import click
import pytest
from click.testing import CliRunner

TOML = """
    [targets.googletest]
    stages = ["compile-code", "deploy"]
    full_suite_config = "Release"

    [targets.googletest.suites.DiaTests]
    project = "Dia/Tests/DiaTests/DiaTests.vcxproj"
    exe = "Cluiche/bin/DiaTests/{config}/x64/DiaTests.exe"
    layers = ["dia"]

    [targets.googletest.suites.DraoiTests]
    project = "Draoi/Tests/DraoiTests/DraoiTests.vcxproj"
    exe = "Cluiche/bin/DraoiTests/{config}/x64/DraoiTests.exe"
    layers = ["draoi"]

    [targets.googletest.suites.CoWTests]
    project = "Cluiche/CoW/Tests/CoWTests.vcxproj"
    exe = "Cluiche/bin/CoWTests/{config}/x64/CoWTests.exe"
    layers = ["cow"]

    [targets.cluicheeditor]
    project = "Cluiche/CluicheEditor/CluicheEditor.vcxproj"
    exe = "Cluiche/bin/CluicheEditor/{config}/x64/CluicheEditor.exe"
    stages = ["compile-code"]
"""

LEGACY = """
    [targets.googletest]
    project = "Cluiche/Tests/GoogleTests/GoogleTests.vcxproj"
    exe = "Cluiche/bin/GoogleTests/{config}/x64/GoogleTests.exe"
    stages = ["compile-code"]
"""


@pytest.fixture
def make_repo(tmp_path, monkeypatch):
    from dia_cli.cli import launch, run as run_mod

    def _make(toml):
        (tmp_path / "pipeline.toml").write_text(textwrap.dedent(toml), encoding="utf-8")
        monkeypatch.setattr(launch, "find_repo_root", lambda _a: tmp_path)
        monkeypatch.setattr(run_mod, "find_repo_root", lambda _a: tmp_path)
        return tmp_path
    return _make


@pytest.fixture
def spy(monkeypatch):
    """Replace run_suites so nothing executes; record how it was called."""
    from dia_cli.commands.test import googletest_runner
    calls = []

    def fake(repo_root, suites, config, **kw):
        calls.append(dict(suites=[s.name for s in suites], config=config, **kw))
        return 0

    monkeypatch.setattr(googletest_runner, "run_suites", fake)
    return calls


# --- parse_layers ------------------------------------------------------------

def test_parse_layers_none_means_all():
    from dia_cli.cli.launch import parse_layers
    assert parse_layers(()) is None


def test_parse_layers_comma_and_repeat():
    from dia_cli.cli.launch import parse_layers
    assert parse_layers(("draoi,cow", "dia")) == {"dia", "draoi", "cow"}


def test_parse_layers_bogus_is_a_usage_error_listing_valid_values():
    from dia_cli.cli.launch import parse_layers
    with pytest.raises(click.UsageError) as e:
        parse_layers(("bogus",))
    for layer in ("dia", "draoi", "cow", "cluiche"):
        assert layer in str(e.value)


# --- launch_target -----------------------------------------------------------

def test_launch_with_layer_runs_only_those_suites(make_repo, spy):
    from dia_cli.cli import launch
    make_repo(TOML)
    assert launch.launch_target("googletest", "Debug", layers={"draoi", "cow"}, shards=2,
                                filter_pattern="W*", run_all=True, verbose=True) == 0
    c = spy[0]
    assert c["suites"] == ["DraoiTests", "CoWTests"]
    assert (c["shards"], c["filter_pattern"], c["run_all"], c["verbose"], c["implicit"]) == (2, "W*", True, True, False)


def test_launch_without_layer_runs_every_suite(make_repo, spy):
    from dia_cli.cli import launch
    make_repo(TOML)
    launch.launch_target("googletest", "Debug")
    assert spy[0]["suites"] == ["DiaTests", "DraoiTests", "CoWTests"]


def test_launch_does_not_require_the_python_dll(make_repo, spy):
    from dia_cli.cli import launch
    make_repo(TOML)
    launch.launch_target("googletest", "Debug")
    assert spy[0]["check_runtime"] is False


def test_launch_passes_the_timeout_through(make_repo, spy):
    from dia_cli.cli import launch
    make_repo(TOML)
    launch.launch_target("googletest", "Debug", timeout=42)
    assert spy[0]["timeout_s"] == 42


def test_launch_layer_on_a_non_suite_target_is_an_error(make_repo, spy, capsys):
    from dia_cli.cli import launch
    make_repo(TOML)
    assert launch.launch_target("cluicheeditor", "Debug", layers={"dia"}) == 2
    assert "--layer" in capsys.readouterr().err
    assert spy == []


def test_launch_layer_matching_no_suite_is_an_error(make_repo, spy, capsys):
    from dia_cli.cli import launch
    make_repo(TOML)
    assert launch.launch_target("googletest", "Debug", layers={"cluiche"}) == 2
    assert "cluiche" in capsys.readouterr().err
    assert spy == []


def test_launch_legacy_googletest_without_suites_runs_one_implicit_suite(make_repo, spy):
    from dia_cli.cli import launch
    make_repo(LEGACY)
    launch.launch_target("googletest", "Debug", filter_pattern="X*")
    c = spy[0]
    assert (c["suites"], c["implicit"]) == (["GoogleTests"], True)


def test_launch_legacy_googletest_rejects_layer(make_repo, spy, capsys):
    from dia_cli.cli import launch
    make_repo(LEGACY)
    assert launch.launch_target("googletest", "Debug", layers={"dia"}) == 2
    assert spy == []


# --- command line ------------------------------------------------------------

def test_launch_command_accepts_layer_option(make_repo, spy):
    from dia_cli.cli import launch
    make_repo(TOML)
    r = CliRunner().invoke(launch.cli, ["googletest", "--layer", "draoi", "--layer", "cow"])
    assert r.exit_code == 0, r.output
    assert spy[0]["suites"] == ["DraoiTests", "CoWTests"]


def test_launch_command_bogus_layer_exits_2(make_repo, spy):
    from dia_cli.cli import launch
    make_repo(TOML)
    r = CliRunner().invoke(launch.cli, ["googletest", "--layer", "bogus"])
    assert r.exit_code == 2
    assert "draoi" in r.output
    assert spy == []


def test_run_command_builds_then_launches_only_the_selected_suites(make_repo, spy, monkeypatch):
    from dia_cli.cli import run as run_mod
    from dia_cli.commands.pipeline import pipeline_runner
    make_repo(TOML)
    built = {}

    def fake_pipeline(config, target, stages, build_config, force, output, repo_root):
        built["suites"] = [s.name for s in config.targets[target].suites]
        return 0

    monkeypatch.setattr(pipeline_runner, "run_pipeline", fake_pipeline)
    r = CliRunner().invoke(run_mod.cli, ["googletest", "--layer", "dia,draoi"])
    assert r.exit_code == 0, r.output
    assert built["suites"] == ["DiaTests", "DraoiTests"]       # only these were built...
    assert spy[0]["suites"] == ["DiaTests", "DraoiTests"]      # ...and run


def test_run_command_bogus_layer_fails_before_building(make_repo, spy, monkeypatch):
    from dia_cli.cli import run as run_mod
    from dia_cli.commands.pipeline import pipeline_runner
    make_repo(TOML)
    monkeypatch.setattr(pipeline_runner, "run_pipeline", lambda **kw: pytest.fail("must not build"))
    r = CliRunner().invoke(run_mod.cli, ["googletest", "--layer", "bogus"])
    assert r.exit_code == 2


def test_run_command_layer_on_non_suite_target_fails_before_building(make_repo, spy, monkeypatch):
    from dia_cli.cli import run as run_mod
    from dia_cli.commands.pipeline import pipeline_runner
    make_repo(TOML)
    monkeypatch.setattr(pipeline_runner, "run_pipeline", lambda **kw: pytest.fail("must not build"))
    r = CliRunner().invoke(run_mod.cli, ["cluicheeditor", "--layer", "dia"])
    assert r.exit_code == 2
    assert "--layer" in r.output


def test_run_no_build_skips_the_pipeline_but_still_selects(make_repo, spy, monkeypatch):
    from dia_cli.cli import run as run_mod
    from dia_cli.commands.pipeline import pipeline_runner
    make_repo(TOML)
    monkeypatch.setattr(pipeline_runner, "run_pipeline", lambda **kw: pytest.fail("must not build"))
    r = CliRunner().invoke(run_mod.cli, ["googletest", "--no-build", "--layer", "cow"])
    assert r.exit_code == 0, r.output
    assert spy[0]["suites"] == ["CoWTests"]


def test_test_googletest_command_passes_layers_to_the_runner(monkeypatch):
    from dia_cli.cli import test as test_cli
    from dia_cli.commands.test import googletest_runner
    seen = {}

    def fake_run(**kw):
        seen.update(kw)
        return 0

    monkeypatch.setattr(googletest_runner, "run", fake_run)
    r = CliRunner().invoke(test_cli.cli, ["googletest", "--layer", "draoi", "--filter", "X*"])
    assert r.exit_code == 0, r.output
    assert seen["layers"] == {"draoi"} and seen["filter_pattern"] == "X*"


# --- the legacy `dia test googletest` runner builds its suite list from config --

def test_runner_run_uses_the_config_suites(make_repo, spy):
    from dia_cli.commands.test import googletest_runner
    root = make_repo(TOML)
    googletest_runner.run(repo_root=root, config="Debug", filter_pattern=None, verbose=False,
                          docker=False, layers={"dia"})
    c = spy[0]
    assert (c["suites"], c["implicit"], c["check_runtime"], c["timeout_s"]) == (["DiaTests"], False, True, 300)


def test_runner_run_without_pipeline_toml_falls_back_to_the_single_exe(tmp_path, spy):
    from dia_cli.commands.test import googletest_runner
    googletest_runner.run(repo_root=tmp_path, config="Debug", filter_pattern=None, verbose=False, docker=False)
    c = spy[0]
    assert (c["suites"], c["implicit"]) == (["GoogleTests"], True)


# --- Task 7 edges ---------------------------------------------------------------

def test_parse_layers_dedupes_repeated_layers():
    from dia_cli.cli.launch import parse_layers
    assert parse_layers(("dia,dia", "dia")) == {"dia"}


def test_run_all_with_layer_uses_release_full_suite_config(make_repo, spy, monkeypatch):
    from dia_cli.cli import run as run_mod
    from dia_cli.commands.pipeline import pipeline_runner
    make_repo(TOML)
    seen = {}

    def fake_pipeline(config, target, stages, build_config, force, output, repo_root):
        seen["build"] = build_config
        return 0

    monkeypatch.setattr(pipeline_runner, "run_pipeline", fake_pipeline)
    r = CliRunner().invoke(run_mod.cli, ["googletest", "--all", "--layer", "dia"])
    assert r.exit_code == 0, r.output
    assert seen["build"] == "Release" and spy[0]["config"] == "Release"
    assert spy[0]["run_all"] is True and spy[0]["suites"] == ["DiaTests"]

