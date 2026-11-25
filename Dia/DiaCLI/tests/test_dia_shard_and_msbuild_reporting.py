"""Tests for MSBuild error extraction and crashed-shard reporting."""
import json
import sys
from pathlib import Path

from dia_cli.commands.pipeline.msbuild_errors import parse_msbuild_errors, summarise_errors
from dia_cli.commands.test.shard_runner import (
    ShardResult, format_exit_code, parse_shard_output, run_shards, summarize_all, summarize_shard,
)

# ---------------------------------------------------------------------------
# MSBuild error parsing
# ---------------------------------------------------------------------------

def test_parses_file_line_col_error():
    text = "[08:20:16]   a\\b.cpp(12,5): error C2059: syntax error: ';' [C:\\p\\x.vcxproj]"
    assert parse_msbuild_errors(text) == ["a\\b.cpp(12): error C2059: syntax error: ';'"]


def test_message_on_next_line_is_appended():
    text = "[08:20:16]   \\CoW\\Shared\\X.cpp(1,1): error \n'/CoW/Shared/Y.h': no such file\nother info"
    assert parse_msbuild_errors(text) == ["\\CoW\\Shared\\X.cpp(1): error: '/CoW/Shared/Y.h': no such file"]


def test_fatal_error_with_code():
    text = "x.cpp(3): fatal error C1083: Cannot open include file: 'q.h'"
    assert parse_msbuild_errors(text) == ["x.cpp(3): error C1083: Cannot open include file: 'q.h'"]


def test_duplicates_removed_keep_order():
    block = "a.cpp(1,2): error C1: one [C:\\p.vcxproj]\nb.cpp(3,4): error C2: two [C:\\p.vcxproj]"
    summary = "Build FAILED.\na.cpp(1,2): error C1: one [C:\\p.vcxproj]\nb.cpp(3,4): error C2: two [C:\\p.vcxproj]"
    out = parse_msbuild_errors(block + "\n" + block + "\n" + summary)
    assert out == ["a.cpp(1): error C1: one", "b.cpp(3): error C2: two"]


def test_linker_and_msbuild_errors():
    text = ("LINK : fatal error LNK1104: cannot open file 'x.lib' [C:\\p.vcxproj]\n"
            "MSBUILD : error MSB1009: Project file does not exist.")
    assert parse_msbuild_errors(text) == [
        "LINK: error LNK1104: cannot open file 'x.lib'",
        "MSBUILD: error MSB1009: Project file does not exist.",
    ]


def test_error_without_line():
    assert parse_msbuild_errors("foo.vcxproj : error MSB4019: bad import") == [
        "foo.vcxproj: error MSB4019: bad import"]


def test_warnings_not_reported():
    text = "a.cpp(1,1): warning C4100: 'x': unreferenced parameter\n0 Warning(s)\n0 Error(s)"
    assert parse_msbuild_errors(text) == []


def test_cap_adds_more_line():
    errs = [f"f{i}.cpp(1): error C1: m" for i in range(35)]
    out = summarise_errors(errs, cap=30)
    assert len(out) == 31 and out[-1] == "... and 5 more"
    assert summarise_errors(errs[:3]) == errs[:3]


# ---------------------------------------------------------------------------
# Shard output parsing / summary
# ---------------------------------------------------------------------------

def test_format_exit_code():
    assert format_exit_code(0) == "0"
    assert format_exit_code(1) == "1"
    assert format_exit_code(0x80000003) == "0x80000003"
    assert format_exit_code(-1073741819) == "0xC0000005"


def test_parse_shard_output_counts_and_failures():
    lines = ["[ RUN      ] A.B", "[       OK ] A.B (0 ms)", "[ RUN      ] A.C",
             "[  FAILED  ] A.C (1 ms)", "[==========] 2 tests from 1 test suites ran. (3 ms total)",
             "[  PASSED  ] 1 tests.", "[  FAILED  ] 1 tests, listed below:", "[  FAILED  ] A.C"]
    info = parse_shard_output(lines)
    assert (info["ran"], info["passed"], info["failed_tests"], info["last_running"]) == (2, 1, ["A.C"], None)


def test_parse_shard_output_last_running_without_ok():
    info = parse_shard_output(["[ RUN      ] A.B", "[       OK ] A.B (0 ms)", "[ RUN      ] X.Y"])
    assert info["last_running"] == "X.Y"


def test_summary_lines():
    ok = ShardResult(0, 0, ran=11, passed=11)
    assert summarize_shard(ok) == "[dia] shard 0: 11 ran, 11 passed, 0 failed (exit 0)"
    died = ShardResult(1, 0x80000003, xml_ok=False, last_running="W.T")
    assert summarize_shard(died) == "[dia] shard 1: DIED exit 0x80000003 - last running test: W.T (no OK)"
    assert "total" in summarize_all([ok, died])[-1]


# ---------------------------------------------------------------------------
# Runner with a fake gtest binary
# ---------------------------------------------------------------------------

_FAKE = r'''
import json, os, sys
mode = json.loads(os.environ["FAKE_MODES"])[int(os.environ["GTEST_SHARD_INDEX"])]
xml = [a.split(":", 1)[1] for a in sys.argv[1:] if a.startswith("--gtest_output=xml:")][0]
def write_xml():
    open(xml, "w").write('<testsuites tests="1"></testsuites>')
if mode == "pass":
    print("[ RUN      ] A.B"); print("[       OK ] A.B (0 ms)")
    print("[==========] 1 tests from 1 test suites ran. (1 ms total)"); print("[  PASSED  ] 1 tests.")
    write_xml()
elif mode == "die":
    print("[ RUN      ] A.B", flush=True); os._exit(-0x7FFFFFFD)
elif mode == "fail":
    print("[ RUN      ] A.C"); print("[  FAILED  ] A.C (1 ms)")
    print("[==========] 1 tests from 1 test suites ran. (1 ms total)")
    print("[  PASSED  ] 0 tests."); print("[  FAILED  ] 1 tests, listed below:"); print("[  FAILED  ] A.C")
    write_xml(); sys.exit(1)
elif mode == "empty":
    print("[==========] 0 tests from 0 test suites ran. (0 ms total)"); print("[  PASSED  ] 0 tests.")
    write_xml()
elif mode == "noxml":
    print("[==========] 1 tests from 1 test suites ran. (1 ms total)"); print("[  PASSED  ] 1 tests.")
'''


def _run(tmp_path, monkeypatch, capsys, modes):
    script = tmp_path / "fake_gtest.py"
    script.write_text(_FAKE)
    monkeypatch.setenv("FAKE_MODES", json.dumps(modes))
    rc = run_shards(binary=Path("unused"), out_dir=tmp_path, repo_root=tmp_path, num_shards=len(modes),
                    filter_pattern="X*", run_all=False, verbose=False,
                    cmd_prefix=[sys.executable, str(script)])
    return rc, capsys.readouterr().out


def test_all_shards_pass(tmp_path, monkeypatch, capsys):
    rc, out = _run(tmp_path, monkeypatch, capsys, ["pass", "pass"])
    assert rc == 0
    assert "[dia] shard 0: 1 ran, 1 passed, 0 failed (exit 0)" in out
    assert "[s1] [ RUN      ] A.B" in out
    assert (tmp_path / "Cluiche/out/GoogleTests/shard_1.log").read_text().startswith("[ RUN")
    assert (tmp_path / "Cluiche/out/GoogleTests/merged.xml").exists()


def test_crashed_shard_is_named(tmp_path, monkeypatch, capsys):
    rc, out = _run(tmp_path, monkeypatch, capsys, ["pass", "die"])
    assert rc == 1
    assert "[dia] shard 1: DIED exit 0x80000003 - last running test: A.B (no OK)" in out


def test_failing_test_fails_run(tmp_path, monkeypatch, capsys):
    rc, out = _run(tmp_path, monkeypatch, capsys, ["pass", "fail"])
    assert rc == 1
    assert "1 failed (exit 1) - failed: A.C" in out


def test_zero_test_shard_with_xml_is_fine(tmp_path, monkeypatch, capsys):
    rc, out = _run(tmp_path, monkeypatch, capsys, ["pass", "empty"])
    assert rc == 0
    assert "shard 1: 0 ran, 0 passed, 0 failed (exit 0)" in out


def test_missing_xml_fails_run(tmp_path, monkeypatch, capsys):
    rc, out = _run(tmp_path, monkeypatch, capsys, ["pass", "noxml"])
    assert rc == 1
    assert "XML result file missing" in out
