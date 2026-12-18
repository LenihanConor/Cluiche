"""DiaTestSuites Feature 5, Task 3 (Python): filter auto-routing wired into run / launch / test."""
import os
import textwrap
import time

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
"""

LEGACY = """
    [targets.googletest]
    project = "Cluiche/Tests/GoogleTests/GoogleTests.vcxproj"
    exe = "Cluiche/bin/GoogleTests/{config}/x64/GoogleTests.exe"
    stages = ["compile-code"]
"""

ALL = ["DiaTests", "DraoiTests", "CoWTests"]
LISTING = {"DiaTests": ["FixedDrawLayer"], "DraoiTests": ["WeatherPipeline", "HexGrid"],
           "CoWTests": ["DragonAnim"]}


@pytest.fixture
def make_repo(tmp_path, monkeypatch):
    from dia_cli.cli import launch, run as run_mod

    def _make(toml=TOML, index=True):
        (tmp_path / "pipeline.toml").write_text(textwrap.dedent(toml), encoding="utf-8")
        monkeypatch.setattr(launch, "find_repo_root", lambda _a: tmp_path)
        monkeypatch.setattr(run_mod, "find_repo_root", lambda _a: tmp_path)
        from dia_cli.commands.test import googletest_runner, suite_index
        monkeypatch.setattr(googletest_runner, "_REPO_ROOT", tmp_path)
        idx = {}
        for name in ALL:
            exe = tmp_path / f"Cluiche/bin/{name}/Debug/x64/{name}.exe"
            exe.parent.mkdir(parents=True, exist_ok=True)
            exe.write_text("")
            idx[name] = {"exe_mtime": exe.stat().st_mtime, "suites": LISTING[name]}
        if index:
            suite_index.save_index(tmp_path, idx)
        return tmp_path
    return _make


@pytest.fixture
def spy(monkeypatch):
    from dia_cli.commands.test import googletest_runner
    calls = []

    def fake(repo_root, suites, config, **kw):
        calls.append(dict(suites=[s.name for s in suites], config=config, **kw))
        return 0

    monkeypatch.setattr(googletest_runner, "run_suites", fake)
    return calls


@pytest.fixture
def refreshes(monkeypatch):
    from dia_cli.commands.test import suite_index
    calls = []
    monkeypatch.setattr(suite_index, "refresh_index",
                        lambda root, suites, config, **kw: calls.append([s.name for s in suites]))
    return calls


@pytest.fixture
def pipeline(monkeypatch):
    from dia_cli.commands.pipeline import pipeline_runner
    class Built(list):
        rc = [0]

    built = Built()
    built.rc = [0]

    def fake(config, target, stages, build_config, force, output, repo_root):
        built.append([s.name for s in config.targets[target].suites])
        return built.rc[0]

    monkeypatch.setattr(pipeline_runner, "run_pipeline", fake)
    return built


def _launch(*a, **kw):
    from dia_cli.cli import launch
    return launch.launch_target("googletest", "Debug", *a, **kw)


# --- launch (no build) -------------------------------------------------------

def test_ac1_fresh_index_narrows_a_filtered_launch_to_one_exe_and_prints_the_line(make_repo, spy, refreshes, capsys):
    make_repo()
    assert _launch(filter_pattern="WeatherPipeline*") == 0
    assert spy[0]["suites"] == ["DraoiTests"]
    assert spy[0]["filter_pattern"] == "WeatherPipeline*"
    assert "routed: DraoiTests (index)" in capsys.readouterr().out
    assert refreshes == []


def test_ac2_two_suites_in_different_exes_select_exactly_those(make_repo, spy, refreshes):
    make_repo()
    _launch(filter_pattern="FixedDrawLayer.*:DragonAnim.*")
    assert spy[0]["suites"] == ["DiaTests", "CoWTests"]


def test_ac3_unknown_pattern_runs_all_prints_it_and_refreshes_after(make_repo, spy, refreshes, capsys):
    make_repo()
    _launch(filter_pattern="NewThing*")
    assert spy[0]["suites"] == ALL
    assert "unknown pattern 'NewThing*'" in capsys.readouterr().out
    assert refreshes == [ALL]


@pytest.mark.parametrize("flt", ["-HexGrid.*", "*Weather*"])
def test_ac4_negative_only_and_leading_wildcard_select_all(make_repo, spy, refreshes, flt):
    make_repo()
    _launch(filter_pattern=flt)
    assert spy[0]["suites"] == ALL


def test_ac4_missing_index_selects_all_and_refreshes(make_repo, spy, refreshes):
    make_repo(index=False)
    _launch(filter_pattern="HexGrid*")
    assert spy[0]["suites"] == ALL
    assert refreshes == [ALL]


def test_ac4_stale_index_selects_all_and_refreshes(make_repo, spy, refreshes):
    root = make_repo()
    future = time.time() + 100
    for n in ALL:
        p = root / f"Cluiche/bin/{n}/Debug/x64/{n}.exe"
        os.utime(p, (future, future))
    _launch(filter_pattern="HexGrid*")
    assert spy[0]["suites"] == ALL
    assert refreshes == [ALL]


def test_no_filter_does_not_consult_the_index(make_repo, spy, refreshes, capsys, monkeypatch):
    make_repo()
    from dia_cli.commands.test import suite_router
    monkeypatch.setattr(suite_router, "route_and_report", lambda *a, **k: pytest.fail("no filter: no routing"))
    _launch()
    assert spy[0]["suites"] == ALL
    assert "routed" not in capsys.readouterr().out


def test_ac5_layer_wins_and_the_index_is_not_consulted(make_repo, spy, refreshes, capsys, monkeypatch):
    make_repo()
    from dia_cli.commands.test import suite_router
    monkeypatch.setattr(suite_router, "route_and_report", lambda *a, **k: pytest.fail("--layer: no routing"))
    _launch(filter_pattern="WeatherPipeline*", layers={"cow"})
    assert spy[0]["suites"] == ["CoWTests"]
    assert spy[0]["filter_pattern"] == "WeatherPipeline*"
    assert "routed" not in capsys.readouterr().out
    assert refreshes == []


def test_legacy_single_exe_target_is_unaffected(make_repo, spy, refreshes, capsys):
    make_repo(LEGACY)
    _launch(filter_pattern="Anything*")
    assert spy[0]["implicit"] is True
    assert "routed" not in capsys.readouterr().out
    assert refreshes == []


def test_ac6_a_failing_refresh_never_fails_the_launch(make_repo, spy, monkeypatch):
    make_repo(index=False)           # real refresh_index runs; the exes are empty files that cannot list
    assert _launch(filter_pattern="HexGrid*") == 0


# --- run (build + launch) ----------------------------------------------------

def _run(args):
    from dia_cli.cli import run as run_mod
    return CliRunner().invoke(run_mod.cli, ["googletest", *args])


def test_ac1_run_builds_only_the_routed_exe_then_runs_it_once_routed(make_repo, spy, refreshes, pipeline):
    make_repo()
    r = _run(["--filter", "WeatherPipeline*"])
    assert r.exit_code == 0, r.output
    assert pipeline == [["DraoiTests"]]
    assert spy[0]["suites"] == ["DraoiTests"]
    assert r.output.count("routed:") == 1
    assert r.output.index("routed:") >= 0
    assert refreshes == [["DraoiTests"]]          # refreshed after the build, not again after the run


def test_ac3_run_with_unknown_pattern_builds_everything_and_refreshes_after_the_build(
        make_repo, spy, refreshes, pipeline):
    make_repo()
    r = _run(["--filter", "NewThing*"])
    assert r.exit_code == 0, r.output
    assert pipeline == [ALL] and spy[0]["suites"] == ALL
    assert "unknown pattern 'NewThing*'" in r.output
    assert refreshes == [ALL]


def test_run_ac5_layer_ignores_the_index_for_selection(make_repo, spy, refreshes, pipeline):
    make_repo()
    r = _run(["--filter", "WeatherPipeline*", "--layer", "cow"])
    assert r.exit_code == 0, r.output
    assert pipeline == [["CoWTests"]] and spy[0]["suites"] == ["CoWTests"]
    assert "routed" not in r.output
    assert refreshes == [["CoWTests"]]            # the build still refreshes what it built


def test_ac6_build_only_refreshes_the_built_suites_and_does_not_run(make_repo, spy, refreshes, pipeline):
    make_repo()
    r = _run(["--filter", "HexGrid*", "--build-only"])
    assert r.exit_code == 0, r.output
    assert pipeline == [["DraoiTests"]] and spy == []
    assert refreshes == [["DraoiTests"]]


def test_run_without_a_filter_builds_everything_and_still_refreshes(make_repo, spy, refreshes, pipeline):
    make_repo()
    r = _run([])
    assert r.exit_code == 0, r.output
    assert pipeline == [ALL] and "routed" not in r.output
    assert refreshes == [ALL]


def test_a_failed_build_does_not_refresh_or_run(make_repo, spy, refreshes, pipeline):
    make_repo()
    pipeline.rc[0] = 1
    r = _run(["--filter", "HexGrid*"])
    assert r.exit_code == 1
    assert refreshes == [] and spy == []


def test_run_no_build_routes_in_launch(make_repo, spy, refreshes, pipeline):
    make_repo()
    r = _run(["--no-build", "--filter", "HexGrid*"])
    assert r.exit_code == 0, r.output
    assert pipeline == [] and spy[0]["suites"] == ["DraoiTests"]


def test_run_on_a_legacy_target_is_unaffected(make_repo, spy, refreshes, pipeline):
    make_repo(LEGACY)
    r = _run(["--filter", "Anything*"])
    assert r.exit_code == 0, r.output
    assert "routed" not in r.output and refreshes == []


# --- dia test googletest -----------------------------------------------------

def test_test_googletest_runner_routes_a_filter(make_repo, spy, refreshes, capsys):
    from dia_cli.commands.test import googletest_runner
    root = make_repo()
    googletest_runner.run(repo_root=root, config="Debug", filter_pattern="HexGrid*", verbose=False,
                          docker=False)
    assert spy[0]["suites"] == ["DraoiTests"]
    assert "routed: DraoiTests (index)" in capsys.readouterr().out


def test_test_googletest_runner_layer_wins(make_repo, spy, refreshes, capsys):
    from dia_cli.commands.test import googletest_runner
    root = make_repo()
    googletest_runner.run(repo_root=root, config="Debug", filter_pattern="HexGrid*", verbose=False,
                          docker=False, layers={"dia"})
    assert spy[0]["suites"] == ["DiaTests"]
    assert "routed" not in capsys.readouterr().out


def test_test_googletest_runner_unknown_pattern_refreshes_after_the_run(make_repo, spy, refreshes):
    from dia_cli.commands.test import googletest_runner
    root = make_repo()
    googletest_runner.run(repo_root=root, config="Debug", filter_pattern="NewThing*", verbose=False,
                          docker=False)
    assert spy[0]["suites"] == ALL and refreshes == [ALL]
