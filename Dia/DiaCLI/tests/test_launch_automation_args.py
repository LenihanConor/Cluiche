"""dia launch --automation port/cache options for cluicheeditor (pure arg building + early CLI rejection)."""
from __future__ import annotations

import click
import pytest
from click.testing import CliRunner

from dia_cli.cli import launch


def test_editor_automation_builds_all_flags():
    assert launch.automation_args("cluicheeditor", True, 9100, 9222, "C:/tmp/cef") == [
        "--automation", "--gateway-port=9100", "--devtools-port=9222", "--cef-cache=C:/tmp/cef"]


def test_editor_automation_without_options_is_just_automation():
    assert launch.automation_args("cluicheeditor", True) == ["--automation"]


def test_no_flags_when_not_automation():
    assert launch.automation_args("cluicheeditor", False) == []
    assert launch.automation_args("cluichetest", False) == []


def test_cluichetest_automation_unchanged():
    assert launch.automation_args("cluichetest", True) == ["--automation"]


def test_editor_is_automation_target():
    assert launch.supports_automation("cluicheeditor")


@pytest.mark.parametrize("kw", [{"gateway_port": 1}, {"devtools_port": 1}, {"cef_cache": "x"}])
def test_unsupported_target_errors(kw):
    with pytest.raises(click.UsageError, match="not supported for this target"):
        launch.automation_args("cluichetest", True, **kw)


@pytest.mark.parametrize("kw", [{"gateway_port": 1}, {"devtools_port": 1}, {"cef_cache": "x"}])
def test_editor_options_without_automation_error(kw):
    with pytest.raises(click.UsageError, match="requires --automation"):
        launch.automation_args("cluicheeditor", False, **kw)


@pytest.mark.parametrize("port", [0, -1, 65536, 100000])
def test_port_out_of_range(port):
    with pytest.raises(click.BadParameter):
        launch.automation_args("cluicheeditor", True, gateway_port=port)
    with pytest.raises(click.BadParameter):
        launch.automation_args("cluicheeditor", True, devtools_port=port)


@pytest.mark.parametrize("port", [1, 65535])
def test_port_range_edges_ok(port):
    assert f"--gateway-port={port}" in launch.automation_args("cluicheeditor", True, gateway_port=port)


def test_cli_rejects_gateway_port_for_cluichetest():
    result = CliRunner().invoke(launch.cli, ["cluichetest", "--gateway-port=1"])
    assert result.exit_code == 2
    assert "--gateway-port" in result.output and "not supported for this target" in result.output
    assert "cluichetest" in result.output


def test_launch_target_returns_2_before_exe_lookup():
    assert launch.launch_target("cluichetest", "Debug", gateway_port=1) == 2
    assert launch.launch_target("cluicheeditor", "Debug", devtools_port=9222) == 2


def test_editor_ready_file_flag_is_passed_through():
    assert launch.automation_args("cluicheeditor", True, ready_file="C:/tmp/ready.txt") == [
        "--automation", "--ready-file=C:/tmp/ready.txt"]


def test_ready_file_unsupported_target_errors():
    with pytest.raises(click.UsageError, match="not supported for this target"):
        launch.automation_args("cluichetest", True, ready_file="x")


def test_ready_file_without_automation_errors():
    with pytest.raises(click.UsageError, match="requires --automation"):
        launch.automation_args("cluicheeditor", False, ready_file="x")


def test_cli_rejects_ready_file_for_cluichetest():
    result = CliRunner().invoke(launch.cli, ["cluichetest", "--ready-file=x"])
    assert result.exit_code == 2
    assert "--ready-file" in result.output and "not supported for this target" in result.output


# --- --project / --cluicheproj (journey-checks-and-evidence task 9) ---

def test_project_args_none_is_empty():
    assert launch.project_args("cluicheeditor", None, None) == []
    assert launch.project_args("cluichetest", None, None) == []


def test_project_args_builds_flag_and_bare_path():
    assert launch.project_args("cluicheeditor", "C:/p/a.diagame", "C:/p/a.cluicheproj") == [
        "--project=C:/p/a.diagame", "C:/p/a.cluicheproj"]
    assert launch.project_args("cluicheeditor", "C:/p/a.diagame", None) == ["--project=C:/p/a.diagame"]
    assert launch.project_args("cluicheeditor", None, "C:/p/a.cluicheproj") == ["C:/p/a.cluicheproj"]


@pytest.mark.parametrize("kw,flag", [({"project": "x"}, "--project"), ({"cluicheproj": "x"}, "--cluicheproj")])
def test_project_args_rejected_for_other_targets(kw, flag):
    with pytest.raises(click.UsageError, match=f"option {flag} not supported"):
        launch.project_args("cluichetest", kw.get("project"), kw.get("cluicheproj"))


def test_launch_target_rejects_project_for_cluichetest():
    assert launch.launch_target("cluichetest", "Debug", project="x") == 2


def test_cli_forwards_project_options_to_launch_target(monkeypatch):
    seen = {}
    monkeypatch.setattr(launch, "launch_target", lambda **kw: seen.update(kw) or 0)
    result = CliRunner().invoke(launch.cli, ["cluicheeditor", "--automation",
                                             "--project=C:/p/a.diagame", "--cluicheproj=C:/p/a.cluicheproj"])
    assert result.exit_code == 0, result.output
    assert seen["project"] == "C:/p/a.diagame"
    assert seen["cluicheproj"] == "C:/p/a.cluicheproj"


def test_cli_project_defaults_to_none(monkeypatch):
    seen = {}
    monkeypatch.setattr(launch, "launch_target", lambda **kw: seen.update(kw) or 0)
    CliRunner().invoke(launch.cli, ["cluicheeditor"])
    assert seen["project"] is None and seen["cluicheproj"] is None


def test_launch_target_appends_project_args_to_command(monkeypatch, tmp_path):
    import subprocess
    from types import SimpleNamespace
    exe = tmp_path / "Editor.exe"
    exe.write_text("")
    cfg = SimpleNamespace(targets={"cluicheeditor": SimpleNamespace(suites=None, launchable=True, exe="x", app_name=None)})
    monkeypatch.setattr(launch, "find_repo_root", lambda _f: tmp_path)
    monkeypatch.setattr(launch, "load_pipeline_config", lambda _r: cfg)
    monkeypatch.setattr(launch, "resolve_target_exe", lambda _t: "Editor.exe")
    monkeypatch.setattr(launch, "_resolve_dev_aliases", lambda _t, _r: [])
    captured = {}
    monkeypatch.setattr(subprocess, "run",
                        lambda cmd, **kw: captured.update(cmd=cmd) or subprocess.CompletedProcess(cmd, 0))
    code = launch.launch_target("cluicheeditor", "Debug", automation=True,
                                project="C:/p/a.diagame", cluicheproj="C:/p/a.cluicheproj")
    assert code == 0
    assert captured["cmd"][1:] == ["--automation", "--project=C:/p/a.diagame", "C:/p/a.cluicheproj"]
