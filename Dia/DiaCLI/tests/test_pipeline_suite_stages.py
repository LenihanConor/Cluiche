"""DiaTestSuites Feature 1, Task 3: compile-code and deploy stages loop over the selected suites."""
import textwrap
from pathlib import Path
from types import SimpleNamespace

import pytest

from dia_cli.commands.pipeline import pipeline_config as pc
from dia_cli.commands.pipeline.stages import compile_code_stage, package_stage

TOML = """
    [targets.googletest]
    stages = ["compile-code", "deploy"]

    [targets.googletest.suites.DiaTests]
    project = "Dia/Tests/DiaTests/DiaTests.vcxproj"
    exe = "Cluiche/bin/DiaTests/{config}/x64/DiaTests.exe"
    layers = ["dia"]
    [targets.googletest.suites.DiaTests.deploy]
    files = [ { src = "Dia/Tests/a.txt", dest = "$(OutDir)Data/" } ]

    [targets.googletest.suites.DraoiTests]
    project = "Draoi/Tests/DraoiTests/DraoiTests.vcxproj"
    exe = "Cluiche/bin/DraoiTests/{config}/x64/DraoiTests.exe"
    layers = ["draoi"]
    [targets.googletest.suites.DraoiTests.deploy]
    files = [ { src = "Draoi/Tests/b.txt", dest = "$(OutDir)Data/" } ]

    [targets.googletest.suites.CoWTests]
    project = "Cluiche/CoW/Tests/CoWTests.vcxproj"
    exe = "Cluiche/bin/CoWTests/{config}/x64/CoWTests.exe"
    layers = ["cow"]

    [targets.legacy]
    project = "Cluiche/Legacy/Legacy.vcxproj"
    exe = "Cluiche/bin/Legacy/{config}/x64/Legacy.exe"
    stages = ["compile-code", "deploy"]
    [targets.legacy.deploy]
    files = [ { src = "Legacy/c.txt", dest = "$(OutDir)" } ]
"""


@pytest.fixture
def repo(tmp_path):
    (tmp_path / "pipeline.toml").write_text(textwrap.dedent(TOML), encoding="utf-8")
    for rel in ("Dia/Tests/DiaTests/DiaTests.vcxproj", "Draoi/Tests/DraoiTests/DraoiTests.vcxproj",
                "Cluiche/CoW/Tests/CoWTests.vcxproj", "Cluiche/Legacy/Legacy.vcxproj",
                "Dia/Tests/a.txt", "Draoi/Tests/b.txt", "Legacy/c.txt"):
        p = tmp_path / rel
        p.parent.mkdir(parents=True, exist_ok=True)
        p.write_text("x")
    return tmp_path


@pytest.fixture
def cfg(repo):
    return pc.load_pipeline_config(repo)


@pytest.fixture
def fake_msbuild(monkeypatch):
    calls = []
    fail_on = {"project": None}

    def fake_run(cmd, **kw):
        calls.append(Path(cmd[1]).name)
        bad = fail_on["project"] and Path(cmd[1]).name == fail_on["project"]
        return SimpleNamespace(returncode=1 if bad else 0, stdout="", stderr="")

    monkeypatch.setattr(compile_code_stage, "_find_msbuild", lambda override: Path("msbuild.exe"))
    monkeypatch.setattr(compile_code_stage.subprocess, "run", fake_run)
    return SimpleNamespace(calls=calls, fail_on=fail_on)


def _compile(cfg, repo, target="googletest"):
    return compile_code_stage.run(config=cfg, target=target, build_config="Debug", force=False, repo_root=repo)


# --- select_layers ----------------------------------------------------------

def test_select_layers_narrows_only_that_target(cfg):
    narrowed = cfg.select_layers("googletest", {"draoi", "cow"})
    assert [s.name for s in narrowed.targets["googletest"].suites] == ["DraoiTests", "CoWTests"]
    assert [s.name for s in cfg.targets["googletest"].suites] == ["DiaTests", "DraoiTests", "CoWTests"]  # original intact
    assert narrowed.targets["legacy"] is cfg.targets["legacy"]


def test_select_layers_none_keeps_everything(cfg):
    assert cfg.select_layers("googletest", None) is cfg


def test_select_layers_matching_nothing_is_an_error(cfg):
    with pytest.raises(pc.PipelineConfigError, match="cluiche"):
        cfg.select_layers("googletest", {"cluiche"})


def test_select_layers_on_target_without_suites_is_an_error(cfg):
    with pytest.raises(pc.PipelineConfigError, match="legacy.*suites|suites.*legacy"):
        cfg.select_layers("legacy", {"dia"})


# --- compile-code -----------------------------------------------------------

def test_compile_builds_every_suite_project_in_declaration_order(cfg, repo, fake_msbuild):
    assert _compile(cfg, repo) == 0
    assert fake_msbuild.calls == ["DiaTests.vcxproj", "DraoiTests.vcxproj", "CoWTests.vcxproj"]


def test_compile_builds_only_the_selected_suites(cfg, repo, fake_msbuild):
    assert _compile(cfg.select_layers("googletest", {"draoi"}), repo) == 0
    assert fake_msbuild.calls == ["DraoiTests.vcxproj"]


def test_compile_stops_at_first_failure_and_names_the_suite(cfg, repo, fake_msbuild, capsys, caplog):
    fake_msbuild.fail_on["project"] = "DraoiTests.vcxproj"
    rc = _compile(cfg, repo)
    assert rc != 0
    assert fake_msbuild.calls == ["DiaTests.vcxproj", "DraoiTests.vcxproj"]  # CoWTests never built
    assert "DraoiTests" in capsys.readouterr().out + caplog.text


def test_compile_target_without_suites_builds_its_one_project(cfg, repo, fake_msbuild):
    assert _compile(cfg, repo, "legacy") == 0
    assert fake_msbuild.calls == ["Legacy.vcxproj"]


def test_compile_missing_suite_project_fails_before_building_it(cfg, repo, fake_msbuild):
    (repo / "Draoi/Tests/DraoiTests/DraoiTests.vcxproj").unlink()
    assert _compile(cfg, repo) != 0
    assert "CoWTests.vcxproj" not in fake_msbuild.calls


# --- deploy (pipeline stage: $(OutDir) resolved per suite) -------------------

def _deploy(cfg, repo, target="googletest", force=True):
    return package_stage.run(config=cfg, target=target, build_config="Debug", force=force, repo_root=repo)


def _bin(repo, name):
    return repo / "Cluiche" / "bin" / name / "Debug" / "x64"


def test_deploy_copies_each_suites_files_to_its_own_out_dir(cfg, repo):
    assert _deploy(cfg, repo) == 0
    assert (_bin(repo, "DiaTests") / "Data" / "a.txt").exists()
    assert (_bin(repo, "DraoiTests") / "Data" / "b.txt").exists()
    assert not (_bin(repo, "DiaTests") / "Data" / "b.txt").exists()
    assert not (_bin(repo, "DraoiTests") / "Data" / "a.txt").exists()


def test_deploy_only_the_selected_suites(cfg, repo):
    assert _deploy(cfg.select_layers("googletest", {"draoi"}), repo) == 0
    assert (_bin(repo, "DraoiTests") / "Data" / "b.txt").exists()
    assert not _bin(repo, "DiaTests").exists()


def test_deploy_target_without_suites_unchanged(cfg, repo):
    assert _deploy(cfg, repo, "legacy") == 0
    assert (_bin(repo, "Legacy") / "c.txt").exists()


# --- deploy (MSBuild post-build: out dir supplied, suite found from it) ------

def _post_build(cfg, repo, out_dir, target="googletest"):
    return package_stage.run_deploy(config=cfg, target=target, build_config="Debug", force=True,
                                    out_dir=out_dir, repo_root=repo)


def test_post_build_deploy_picks_the_suite_from_the_out_dir(cfg, repo):
    out = _bin(repo, "DraoiTests")
    assert _post_build(cfg, repo, out) == 0
    assert (out / "Data" / "b.txt").exists()
    assert not (out / "Data" / "a.txt").exists()


def test_post_build_deploy_out_dir_matching_no_suite_fails_and_lists_suites(cfg, repo, capsys, caplog):
    rc = _post_build(cfg, repo, repo / "Cluiche" / "bin" / "Elsewhere" / "Debug" / "x64")
    assert rc != 0
    text = capsys.readouterr().out + caplog.text
    assert "DiaTests" in text and "DraoiTests" in text


def test_post_build_deploy_suite_without_deploy_rules_is_a_no_op(cfg, repo):
    assert _post_build(cfg, repo, _bin(repo, "CoWTests")) == 0


def test_post_build_deploy_target_without_suites_unchanged(cfg, repo):
    out = _bin(repo, "Legacy")
    assert _post_build(cfg, repo, out, "legacy") == 0
    assert (out / "c.txt").exists()
