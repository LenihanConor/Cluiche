"""DiaTestSuites Feature 5, Task 2: pure filter router (AC 1-4)."""
import os
import time

import pytest

from dia_cli.commands.pipeline.pipeline_config import TestSuite
from dia_cli.commands.test import suite_router
from dia_cli.commands.test.suite_router import route


def _suite(name):
    return TestSuite(name=name, project=f"{name}.vcxproj",
                     exe=f"Cluiche/bin/{name}/{{config}}/x64/{name}.exe", layers=["dia"])


@pytest.fixture
def env(tmp_path):
    suites = [_suite("DiaTests"), _suite("DraoiTests"), _suite("CoWTests")]
    for s in suites:
        exe = tmp_path / s.exe.format(config="Debug")
        exe.parent.mkdir(parents=True, exist_ok=True)
        exe.write_text("")
    mtime = lambda s: (tmp_path / s.exe.format(config="Debug")).stat().st_mtime
    index = {
        "DiaTests": {"exe_mtime": mtime(suites[0]), "suites": ["FixedDrawLayer", "Maths"]},
        "DraoiTests": {"exe_mtime": mtime(suites[1]), "suites": ["WeatherPipeline", "HexGrid"]},
        "CoWTests": {"exe_mtime": mtime(suites[2]), "suites": ["DragonAnim"]},
    }
    return tmp_path, suites, index


def _names(selected):
    return [s.name for s in selected]


def test_known_suite_narrows_to_its_exe_and_says_so(env):
    root, suites, index = env
    sel, line, refresh = route("WeatherPipeline*", index, suites, root, "Debug")
    assert _names(sel) == ["DraoiTests"]
    assert line == "routed: DraoiTests (index)"
    assert refresh is False


def test_full_test_name_uses_only_the_suite_part(env):
    root, suites, index = env
    sel, _, _ = route("HexGrid.Neighbours", index, suites, root, "Debug")
    assert _names(sel) == ["DraoiTests"]


def test_two_suites_in_different_exes_select_exactly_those_two(env):
    root, suites, index = env
    sel, line, _ = route("Maths.*:DragonAnim.*", index, suites, root, "Debug")
    assert _names(sel) == ["DiaTests", "CoWTests"]
    assert line == "routed: DiaTests, CoWTests (index)"


def test_negatives_after_the_dash_are_ignored_for_routing(env):
    root, suites, index = env
    sel, _, _ = route("HexGrid.*-HexGrid.Slow", index, suites, root, "Debug")
    assert _names(sel) == ["DraoiTests"]


def test_unknown_pattern_selects_all_names_the_pattern_and_asks_for_refresh(env):
    root, suites, index = env
    sel, line, refresh = route("NewThing*", index, suites, root, "Debug")
    assert _names(sel) == ["DiaTests", "DraoiTests", "CoWTests"]
    assert "unknown pattern 'NewThing*'" in line and line.startswith("routed: all suites")
    assert refresh is True


def test_one_unknown_among_known_patterns_selects_all(env):
    root, suites, index = env
    sel, line, refresh = route("HexGrid.*:NewThing.*", index, suites, root, "Debug")
    assert _names(sel) == ["DiaTests", "DraoiTests", "CoWTests"]
    assert "'NewThing.*'" in line and refresh


@pytest.mark.parametrize("flt", ["*Weather*", "?exGrid", "*.Foo", "HexGrid.*:*Bar"])
def test_leading_wildcard_is_unknown_and_selects_all(env, flt):
    root, suites, index = env
    sel, line, refresh = route(flt, index, suites, root, "Debug")
    assert _names(sel) == ["DiaTests", "DraoiTests", "CoWTests"]
    assert "unknown pattern" in line and refresh


@pytest.mark.parametrize("flt", ["-HexGrid.*", "-*Slow*", "", None])
def test_no_positive_pattern_selects_all(env, flt):
    root, suites, index = env
    sel, line, refresh = route(flt, index, suites, root, "Debug")
    assert _names(sel) == ["DiaTests", "DraoiTests", "CoWTests"]
    assert line.startswith("routed: all suites")
    assert refresh is False


def test_missing_index_selects_all_and_asks_for_refresh(env):
    root, suites, _ = env
    sel, line, refresh = route("HexGrid*", {}, suites, root, "Debug")
    assert _names(sel) == ["DiaTests", "DraoiTests", "CoWTests"]
    assert "missing or stale" in line and refresh


def test_all_entries_stale_selects_all(env):
    root, suites, index = env
    future = time.time() + 100
    for s in suites:
        os.utime(root / s.exe.format(config="Debug"), (future, future))
    sel, line, refresh = route("HexGrid*", index, suites, root, "Debug")
    assert _names(sel) == ["DiaTests", "DraoiTests", "CoWTests"]
    assert "missing or stale" in line and refresh


def test_a_stale_entry_does_not_vouch_for_its_suites(env):
    root, suites, index = env
    future = time.time() + 100
    os.utime(root / suites[1].exe.format(config="Debug"), (future, future))   # DraoiTests stale
    sel, line, refresh = route("HexGrid*", index, suites, root, "Debug")
    assert _names(sel) == ["DiaTests", "DraoiTests", "CoWTests"]
    assert "unknown pattern 'HexGrid*'" in line and refresh


def test_wildcards_are_gtest_style_not_regex(env):
    root, suites, index = env
    assert _names(route("Hex?rid.*", index, suites, root, "Debug")[0]) == ["DraoiTests"]
    assert _names(route("Weather*", index, suites, root, "Debug")[0]) == ["DraoiTests"]
    sel, _, refresh = route("Hex.rid", index, suites, root, "Debug")   # '.' is the suite/test separator
    assert refresh and len(sel) == 3


def test_route_only_considers_the_suites_it_is_given(env):
    root, suites, index = env
    sel, _, refresh = route("HexGrid*", index, suites[:1], root, "Debug")   # DraoiTests not in play
    assert _names(sel) == ["DiaTests"] and refresh


def test_route_and_report_prints_the_line_from_the_on_disk_index(env, capsys):
    from dia_cli.commands.test import suite_index
    root, suites, index = env
    suite_index.save_index(root, index)
    sel, refresh = suite_router.route_and_report(root, suites, "Debug", "HexGrid*")
    assert _names(sel) == ["DraoiTests"] and not refresh
    assert "routed: DraoiTests (index)" in capsys.readouterr().out
