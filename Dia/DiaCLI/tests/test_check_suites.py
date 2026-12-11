"""DiaTestSuites Feature 1, Task 5: check sanitizer / spec-sync / debugger-contract read the suite table."""
import textwrap
from pathlib import Path
from types import SimpleNamespace
from unittest.mock import patch

import pytest
from click.testing import CliRunner

from dia_cli.cli import check as check_mod

GT_PASS = "[==========] 5 tests from 1 test suite ran.\n[  PASSED  ] 5 tests.\n"
GT_ZERO = "[==========] 0 tests from 0 test suites ran.\n[  PASSED  ] 0 tests.\n"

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
    [targets.googletest.suites.CoWTests]
    project = "Cluiche/CoW/Tests/CoWTests.vcxproj"
    exe = "Cluiche/bin/CoWTests/{config}/x64/CoWTests.exe"
    layers = ["cow"]
    tests_dir = "Cluiche/CoW/Tests"
    owns = ["Cluiche/CoW"]
"""


@pytest.fixture
def repo(tmp_path):
    (tmp_path / "pipeline.toml").write_text(textwrap.dedent(TOML), encoding="utf-8")
    for n in ("DiaTests", "DraoiTests", "CoWTests"):
        exe = tmp_path / "Cluiche" / "bin" / n / "Debug-Asan" / "x64" / f"{n}.exe"
        exe.parent.mkdir(parents=True)
        exe.write_bytes(b"")
    return tmp_path


def _invoke(repo, per_exe, args=None):
    """per_exe: {exe stem: (returncode, stdout, stderr)}; returns (result, recorded commands)."""
    calls = []

    def fake_run(cmd, **kw):
        calls.append(list(cmd))
        if cmd[0] == "dia":
            return SimpleNamespace(returncode=0)
        if Path(cmd[0]).stem not in per_exe:  # helper tools (vswhere for the ASan runtime lookup)
            return SimpleNamespace(returncode=1, stdout="", stderr="")
        rc, out, err = per_exe[Path(cmd[0]).stem]
        return SimpleNamespace(returncode=rc, stdout=out, stderr=err)

    with patch.object(check_mod, "find_repo_root", return_value=repo), \
         patch.object(check_mod.subprocess, "run", side_effect=fake_run):
        res = CliRunner().invoke(check_mod.cli, ["sanitizer"] + (args or []))
    return res, calls


def _exes(calls):
    return [Path(c[0]).stem for c in calls if c[0].endswith(".exe") and Path(c[0]).stem.endswith("Tests")]


# --- sanitizer ---------------------------------------------------------------

def test_sanitizer_runs_every_suite_when_no_layer(repo):
    ok = (0, GT_PASS, "")
    res, calls = _invoke(repo, {"DiaTests": ok, "DraoiTests": ok, "CoWTests": ok})
    assert res.exit_code == 0, res.output
    assert _exes(calls) == ["DiaTests", "DraoiTests", "CoWTests"]
    assert "No sanitizer findings detected." in res.output


def test_sanitizer_layer_selects_suites_and_is_forwarded_to_the_build(repo):
    ok = (0, GT_PASS, "")
    res, calls = _invoke(repo, {"DraoiTests": ok}, ["--layer", "draoi"])
    assert res.exit_code == 0, res.output
    assert _exes(calls) == ["DraoiTests"]
    build = [c for c in calls if c[0] == "dia"][0]
    assert build[:3] == ["dia", "run", "googletest"] and "--build-only" in build
    assert "--layer" in build and "draoi" in build


def test_sanitizer_bogus_layer_is_a_usage_error_before_building(repo):
    res, calls = _invoke(repo, {}, ["--layer", "bogus"])
    assert res.exit_code == 2
    assert calls == []


def test_sanitizer_finding_in_one_suite_fails_the_run_but_the_rest_still_run(repo):
    err = "==1==ERROR: AddressSanitizer: heap-buffer-overflow on address 0x1\n"
    ok = (0, GT_PASS, "")
    res, calls = _invoke(repo, {"DiaTests": ok, "DraoiTests": (1, "", err), "CoWTests": ok})
    assert res.exit_code != 0
    assert _exes(calls) == ["DiaTests", "DraoiTests", "CoWTests"]
    assert "DraoiTests" in res.output and "heap-buffer-overflow" in res.output


def test_sanitizer_filter_skips_suites_with_no_matching_tests(repo):
    ok = (0, GT_PASS, "")
    zero = (0, GT_ZERO, "")
    res, _ = _invoke(repo, {"DiaTests": zero, "DraoiTests": ok, "CoWTests": zero}, ["--filter", "Weather*"])
    assert res.exit_code == 0, res.output
    assert res.output.count("skipped (no matching tests)") == 2


def test_sanitizer_filter_matching_nothing_anywhere_is_not_a_clean_pass(repo):
    zero = (0, GT_ZERO, "")
    res, _ = _invoke(repo, {"DiaTests": zero, "DraoiTests": zero, "CoWTests": zero}, ["--filter", "Nope*"])
    assert res.exit_code != 0
    assert "No sanitizer findings detected." not in res.output


def test_sanitizer_writes_the_combined_file_and_one_file_per_suite(repo):
    ok = (0, GT_PASS, "")
    _invoke(repo, {"DiaTests": ok, "DraoiTests": ok, "CoWTests": ok})
    out = repo / "Cluiche" / "out" / "check"
    combined = (out / "sanitizer-asan.txt").read_text()
    assert "DiaTests" in combined and "DraoiTests" in combined and "CoWTests" in combined
    for n in ("DiaTests", "DraoiTests", "CoWTests"):
        assert (out / f"sanitizer-asan.{n}.txt").exists()


def test_sanitizer_missing_exe_names_the_suite(repo):
    (repo / "Cluiche" / "bin" / "DraoiTests" / "Debug-Asan" / "x64" / "DraoiTests.exe").unlink()
    ok = (0, GT_PASS, "")
    res, _ = _invoke(repo, {"DiaTests": ok, "DraoiTests": ok, "CoWTests": ok})
    assert res.exit_code != 0
    assert "DraoiTests" in res.output


# --- spec-sync ---------------------------------------------------------------

def test_googletests_spec_source_dirs_come_from_the_suites(repo):
    with patch.object(check_mod, "find_repo_root", return_value=repo):
        dirs = check_mod._source_dirs_for("googletests")
    for d in ("Dia/Tests/DiaTests", "Draoi/Tests/DraoiTests", "Cluiche/CoW/Tests", "Draoi", "Dia"):
        assert d in dirs
    assert len(dirs) == len(set(dirs))


def test_googletests_spec_source_dirs_fall_back_without_a_pipeline_toml(tmp_path):
    with patch.object(check_mod, "find_repo_root", return_value=tmp_path):
        dirs = check_mod._source_dirs_for("googletests")
    assert "Cluiche/Tests" in dirs and "Draoi" in dirs and "Dia" in dirs


def test_other_apps_source_dirs_unchanged():
    assert check_mod._source_dirs_for("cow") == ["Cluiche/CoW", "Draoi", "Dia"]
    assert check_mod._source_dirs_for("nope") == ["Dia", "Draoi", "Cluiche"]


# --- debugger-contract -------------------------------------------------------

def test_debugger_contract_finds_tests_in_any_suite_tests_dir(tmp_path):
    mod = tmp_path / "Dia" / "DiaXVisualDebugger"
    mod.mkdir(parents=True)
    root_a = tmp_path / "Dia" / "Tests" / "DiaTests"
    root_b = tmp_path / "Draoi" / "Tests" / "DraoiTests"
    (root_b / "DiaXVisualDebugger").mkdir(parents=True)
    (root_b / "DiaXVisualDebugger" / "TestThing.cpp").write_text("x")
    r = check_mod._check_debugger_module("DiaXVisualDebugger", mod, None, False, [root_a, root_b], tmp_path)
    assert r["ac13"] == "PASS"


def test_debugger_contract_single_root_still_accepted(tmp_path):
    mod = tmp_path / "DiaXVisualDebugger"
    mod.mkdir()
    root = tmp_path / "tests"
    (root / "DiaXVisualDebugger").mkdir(parents=True)
    (root / "DiaXVisualDebugger" / "TestThing.cpp").write_text("x")
    r = check_mod._check_debugger_module("DiaXVisualDebugger", mod, None, False, root, tmp_path)
    assert r["ac13"] == "PASS"


def test_debugger_contract_no_tests_anywhere_fails_ac13(tmp_path):
    mod = tmp_path / "DiaXVisualDebugger"
    mod.mkdir()
    r = check_mod._check_debugger_module("DiaXVisualDebugger", mod, None, False, [tmp_path / "a", tmp_path / "b"], tmp_path)
    assert r["ac13"] == "FAIL"
