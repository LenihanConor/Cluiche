"""DiaTestSuites Feature 5, Task 1: suite-to-exe index (fake exes, fixture index)."""
import json
import os
import sys
import time
from pathlib import Path

import pytest

from dia_cli.commands.pipeline.pipeline_config import TestSuite
from dia_cli.commands.test import suite_index

# Fake exe: argv[1] = suite name, FAKE_LIST = {name: [gtest suite names] | "fail"}.
_FAKE = r'''
import json, os, sys
name = sys.argv[1]
spec = json.loads(os.environ["FAKE_LIST"])[name]
if spec == "fail":
    sys.exit(3)
for s in spec:
    print(s + ".")
    print("  Case1")
sys.exit(0)
'''


def _suite(name):
    return TestSuite(name=name, project=f"{name}.vcxproj",
                     exe=f"Cluiche/bin/{name}/{{config}}/x64/{name}.exe", layers=["dia"])


@pytest.fixture
def env(tmp_path, monkeypatch):
    script = tmp_path / "fake_list.py"
    script.write_text(_FAKE)
    suites = [_suite("DiaTests"), _suite("DraoiTests")]
    for s in suites:
        exe = tmp_path / s.exe.format(config="Debug")
        exe.parent.mkdir(parents=True, exist_ok=True)
        exe.write_text("")

    def launcher(exe_path: Path):
        return [sys.executable, str(script), exe_path.stem]

    def refresh(listing, chosen=None):
        monkeypatch.setenv("FAKE_LIST", json.dumps(listing))
        suite_index.refresh_index(tmp_path, chosen or suites, "Debug", launcher=launcher)

    return tmp_path, suites, refresh


def test_parse_list_tests_takes_unindented_dotted_lines_and_strips_typeparam_comments():
    out = "Running main()\nAlpha.\n  One\n  Two\nTyped/0.  # TypeParam = int\n  Three\nBeta.\n  X\n"
    assert suite_index.parse_list_tests(out) == ["Alpha", "Typed/0", "Beta"]


def test_refresh_writes_each_entry_with_names_and_exe_mtime(env):
    root, suites, refresh = env
    refresh({"DiaTests": ["A", "B"], "DraoiTests": ["C"]})
    index = suite_index.load_index(root)
    assert index["DiaTests"]["suites"] == ["A", "B"]
    assert index["DraoiTests"]["suites"] == ["C"]
    exe = root / suites[0].exe.format(config="Debug")
    assert index["DiaTests"]["exe_mtime"] == exe.stat().st_mtime


def test_entry_is_fresh_until_the_exe_is_rebuilt(env):
    root, suites, refresh = env
    refresh({"DiaTests": ["A"], "DraoiTests": ["C"]})
    exe = root / suites[0].exe.format(config="Debug")
    entry = suite_index.load_index(root)["DiaTests"]
    assert suite_index.entry_is_fresh(entry, exe)
    future = time.time() + 100
    os.utime(exe, (future, future))
    assert not suite_index.entry_is_fresh(entry, exe)


def test_entry_for_a_missing_exe_or_a_malformed_entry_is_not_fresh(env):
    root, suites, refresh = env
    refresh({"DiaTests": ["A"], "DraoiTests": ["C"]})
    entry = suite_index.load_index(root)["DiaTests"]
    assert not suite_index.entry_is_fresh(entry, root / "nope.exe")
    exe = root / suites[0].exe.format(config="Debug")
    assert not suite_index.entry_is_fresh(None, exe)
    assert not suite_index.entry_is_fresh({"exe_mtime": 1}, exe)


def test_failed_listing_keeps_the_old_entry_and_does_not_raise(env, capsys):
    root, suites, refresh = env
    refresh({"DiaTests": ["A"], "DraoiTests": ["C"]})
    refresh({"DiaTests": "fail", "DraoiTests": ["D"]})
    index = suite_index.load_index(root)
    assert index["DiaTests"]["suites"] == ["A"]          # old entry kept
    assert index["DraoiTests"]["suites"] == ["D"]        # the other suite still refreshed
    assert "DiaTests" in capsys.readouterr().err


def test_missing_exe_is_logged_and_skipped(env, capsys):
    root, suites, refresh = env
    (root / suites[1].exe.format(config="Debug")).unlink()
    refresh({"DiaTests": ["A"], "DraoiTests": ["C"]})
    index = suite_index.load_index(root)
    assert "DraoiTests" not in index and "DiaTests" in index
    assert "DraoiTests" in capsys.readouterr().err


def test_refresh_never_raises_even_if_the_launcher_does(env):
    root, suites, _ = env

    def boom(exe_path):
        raise RuntimeError("no launcher")

    suite_index.refresh_index(root, suites, "Debug", launcher=boom)   # must not raise


def test_load_index_tolerates_missing_and_corrupt_files(tmp_path):
    assert suite_index.load_index(tmp_path) == {}
    p = suite_index.index_path(tmp_path)
    p.parent.mkdir(parents=True)
    p.write_text("{not json")
    assert suite_index.load_index(tmp_path) == {}
    p.write_text("[1]")
    assert suite_index.load_index(tmp_path) == {}
