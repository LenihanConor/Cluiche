"""DiaTestSuites Feature 1, Task 2: multi-suite runner with fake gtest exes."""
import json
import sys
import xml.etree.ElementTree as ET
from pathlib import Path

import pytest

from dia_cli.commands.pipeline.pipeline_config import DeployFile, TestSuite
from dia_cli.commands.test.googletest_runner import SuiteResult, merge_results, run_suites

# Fake gtest exe. argv[1] = suite name; behaviour comes from FAKE_SUITES = {name: [mode, count]}.
_FAKE = r'''
import json, os, sys, time
name = sys.argv[1]
mode, count = json.loads(os.environ["FAKE_SUITES"])[name]
xml = [a.split(":", 1)[1] for a in sys.argv[2:] if a.startswith("--gtest_output=xml:")][0]
shard = int(os.environ.get("GTEST_SHARD_INDEX", "0"))
total = int(os.environ.get("GTEST_TOTAL_SHARDS", "1"))
if mode == "hang":
    time.sleep(60)
if mode == "die":
    print("[ RUN      ] Boom.Test", flush=True); os._exit(-0x7FFFFFFD)
mine = [i for i in range(count) if i % total == shard]
cases = []
failed = []
for i in mine:
    bad = mode == "fail" and i == 0
    cases.append('<testcase name="T%d" classname="%sSuite"%s</testcase>' % (
        i, name, '><failure message="x"/>' if bad else '>'))
    print("[ RUN      ] %sSuite.T%d" % (name, i))
    if bad:
        print("[  FAILED  ] %sSuite.T%d (1 ms)" % (name, i)); failed.append(i)
    else:
        print("[       OK ] %sSuite.T%d (1 ms)" % (name, i))
print("[==========] %d tests from 1 test suites ran. (1 ms total)" % len(mine))
print("[  PASSED  ] %d tests." % (len(mine) - len(failed)))
if failed:
    print("[  FAILED  ] %d tests, listed below:" % len(failed))
    for i in failed: print("[  FAILED  ] %sSuite.T%d" % (name, i))
if mode != "noxml":
    open(xml, "w").write('<testsuites tests="%d"><testsuite name="%sSuite" tests="%d" time="0.01">%s</testsuite></testsuites>'
                         % (len(mine), name, len(mine), "".join(cases)))
sys.exit(1 if failed else 0)
'''


def _suite(name, layers):
    return TestSuite(name=name, project=f"{name}.vcxproj", exe=f"Cluiche/bin/{name}/{{config}}/x64/{name}.exe",
                     layers=layers, deploy=[])


@pytest.fixture
def env(tmp_path, monkeypatch):
    script = tmp_path / "fake_gtest.py"
    script.write_text(_FAKE)
    suites = [_suite("DiaTests", ["core", "dia"]), _suite("DraoiTests", ["draoi"]), _suite("CoWTests", ["cow"])]
    for s in suites:
        exe = tmp_path / s.exe.format(config="Debug")
        exe.parent.mkdir(parents=True, exist_ok=True)
        exe.write_text("")
        (exe.parent / "python311.dll").write_text("")

    def launcher(exe_path: Path):
        return [sys.executable, str(script), exe_path.stem]

    def go(modes, **kw):
        monkeypatch.setenv("FAKE_SUITES", json.dumps(modes))
        chosen = kw.pop("suites", suites)
        return run_suites(repo_root=tmp_path, suites=chosen, config="Debug", launcher=launcher, **kw)

    return tmp_path, suites, go


def _out(root, *parts):
    return root.joinpath("Cluiche", "out", "GoogleTests", *parts)


def test_all_pass_runs_every_suite_in_order_and_writes_per_suite_and_merged_xml(env, capsys):
    root, suites, go = env
    rc = go({"DiaTests": ["pass", 3], "DraoiTests": ["pass", 2], "CoWTests": ["pass", 1]})
    out = capsys.readouterr().out
    assert rc == 0
    assert out.index("DiaTests") < out.index("DraoiTests") < out.index("CoWTests")
    for name, n in (("DiaTests", 3), ("DraoiTests", 2), ("CoWTests", 1)):
        assert int(ET.parse(_out(root, name, "last_run.xml")).getroot().get("tests")) == n
    merged = ET.parse(_out(root, "last_run.xml")).getroot()
    assert merged.tag == "testsuites"
    assert int(merged.get("tests")) == 6
    assert [ts.get("exe") for ts in merged.iter("testsuite")] == ["DiaTests", "DraoiTests", "CoWTests"]
    assert "[dia] googletest: PASSED" in out


def test_failure_is_prefixed_with_exe_and_fails_run(env, capsys):
    root, _, go = env
    rc = go({"DiaTests": ["pass", 1], "DraoiTests": ["fail", 2], "CoWTests": ["pass", 1]})
    out = capsys.readouterr().out
    assert rc != 0
    assert "DraoiTests: DraoiTestsSuite.T0" in out
    assert "FAILED" in out
    assert "CoWTests" in out  # later suites still run after a failure


def test_crashed_suite_is_reported_and_fails_run(env, capsys):
    _, _, go = env
    rc = go({"DiaTests": ["pass", 1], "DraoiTests": ["die", 1], "CoWTests": ["pass", 1]})
    out = capsys.readouterr().out
    assert rc != 0
    assert "DraoiTests" in out and "CRASHED" in out


def test_missing_xml_after_clean_exit_counts_as_crashed(env, capsys):
    _, _, go = env
    rc = go({"DiaTests": ["noxml", 1], "DraoiTests": ["pass", 1], "CoWTests": ["pass", 1]})
    assert rc != 0
    assert "CRASHED" in capsys.readouterr().out


def test_suite_with_zero_matching_tests_is_skipped_not_failed(env, capsys):
    _, _, go = env
    rc = go({"DiaTests": ["pass", 0], "DraoiTests": ["pass", 2], "CoWTests": ["pass", 0]}, filter_pattern="Draoi*")
    out = capsys.readouterr().out
    assert rc == 0
    assert out.count("skipped (no matching tests)") == 2


def test_all_suites_zero_tests_with_filter_fails(env, capsys):
    _, _, go = env
    rc = go({"DiaTests": ["pass", 0], "DraoiTests": ["pass", 0], "CoWTests": ["pass", 0]}, filter_pattern="Nope*")
    assert rc != 0
    assert "filter matched no tests" in capsys.readouterr().out


def test_timeout_names_the_exe_and_fails(env, capsys):
    _, _, go = env
    rc = go({"DiaTests": ["pass", 1], "DraoiTests": ["hang", 1], "CoWTests": ["pass", 1]}, timeout_s=2)
    out = capsys.readouterr().out
    assert rc != 0
    assert "DraoiTests" in out and "TIMED OUT" in out
    assert "CoWTests" in out  # the run continues past a timed-out suite


def test_missing_exe_fails_with_path_and_layer_hint(env, capsys):
    root, suites, go = env
    (root / suites[1].exe.format(config="Debug")).unlink()
    rc = go({"DiaTests": ["pass", 1], "DraoiTests": ["pass", 1], "CoWTests": ["pass", 1]})
    out = capsys.readouterr().out
    assert rc != 0
    assert "DraoiTests.exe" in out and "--layer draoi" in out


def test_missing_runtime_dll_fails_with_deploy_hint(env, capsys):
    root, suites, go = env
    (root / suites[0].exe.format(config="Debug")).parent.joinpath("python311.dll").unlink()
    rc = go({"DiaTests": ["pass", 1], "DraoiTests": ["pass", 1], "CoWTests": ["pass", 1]})
    assert rc != 0
    assert "deploy" in capsys.readouterr().out.lower()


def test_sharded_suites_write_per_suite_shard_folders_and_count_tests(env, capsys):
    root, _, go = env
    rc = go({"DiaTests": ["pass", 4], "DraoiTests": ["pass", 4], "CoWTests": ["pass", 2]}, shards=2)
    assert rc == 0
    for name in ("DiaTests", "DraoiTests", "CoWTests"):
        assert _out(root, name, "shard_0.xml").exists()
        assert _out(root, name, "shard_1.xml").exists()
        assert _out(root, name, "shard_0.log").exists()
    assert int(ET.parse(_out(root, "last_run.xml")).getroot().get("tests")) == 10


def test_two_runs_on_different_layers_do_not_overwrite_each_other(env):
    root, suites, go = env
    modes = {"DiaTests": ["pass", 3], "DraoiTests": ["pass", 5], "CoWTests": ["pass", 1]}
    assert go(modes, suites=[suites[0]]) == 0
    assert go(modes, suites=[suites[1]]) == 0
    assert int(ET.parse(_out(root, "DiaTests", "last_run.xml")).getroot().get("tests")) == 3
    assert int(ET.parse(_out(root, "DraoiTests", "last_run.xml")).getroot().get("tests")) == 5


def test_stale_result_xml_cannot_mask_a_crash(env):
    root, suites, go = env
    modes = {"DiaTests": ["pass", 1], "DraoiTests": ["pass", 1], "CoWTests": ["pass", 1]}
    assert go(modes) == 0
    modes["DraoiTests"] = ["die", 1]
    assert go(modes) != 0


def test_merge_results_sums_counts_and_tags_exe(tmp_path):
    a = tmp_path / "a.xml"
    b = tmp_path / "b.xml"
    a.write_text('<testsuites tests="2" failures="1" time="0.5"><testsuite name="S1" tests="2"/></testsuites>')
    b.write_text('<testsuites tests="3" failures="0" time="0.25"><testsuite name="S2" tests="3"/></testsuites>')
    out = tmp_path / "m.xml"
    merge_results([SuiteResult(name="A", result_xml=a), SuiteResult(name="B", result_xml=b),
                   SuiteResult(name="C", result_xml=tmp_path / "missing.xml")], out)
    root = ET.parse(out).getroot()
    assert (root.get("tests"), root.get("failures")) == ("5", "1")
    assert float(root.get("time")) == pytest.approx(0.75)
    assert [(t.get("name"), t.get("exe")) for t in root.iter("testsuite")] == [("S1", "A"), ("S2", "B")]


def test_implicit_single_suite_keeps_legacy_paths_and_zero_match_exit(tmp_path, monkeypatch):
    """A target without suites must behave exactly as before: results straight in out/GoogleTests/."""
    script = tmp_path / "fake_gtest.py"
    script.write_text(_FAKE)
    s = _suite("GoogleTests", ["core", "dia", "draoi", "cow", "cluiche"])
    exe = tmp_path / s.exe.format(config="Debug")
    exe.parent.mkdir(parents=True)
    exe.write_text("")
    (exe.parent / "python311.dll").write_text("")
    monkeypatch.setenv("FAKE_SUITES", json.dumps({"GoogleTests": ["pass", 0]}))
    rc = run_suites(repo_root=tmp_path, suites=[s], config="Debug", filter_pattern="Nope*",
                    launcher=lambda p: [sys.executable, str(script), p.stem], implicit=True)
    assert rc == 0  # today a zero-match filter on the single exe is not a failure
    assert _out(tmp_path, "last_run.xml").exists()
    assert not _out(tmp_path, "GoogleTests").exists()


def test_sharded_run_with_no_explicit_timeout_uses_the_default(env):
    """`dia run googletest --shards N` passes timeout_s=None; must fall back to the shard default."""
    root, _, go = env
    assert go({"DiaTests": ["pass", 2], "DraoiTests": ["pass", 2], "CoWTests": ["pass", 2]},
              shards=2, timeout_s=None) == 0
