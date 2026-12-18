"""Tests for `dia docs rename` matching, move planning and a small end-to-end run."""
from __future__ import annotations

import json
import shutil
import subprocess

import pytest

from dia_cli.commands.docs.rename_cmd import (
    apply_cleanup,
    build_matcher,
    path_tokens_from_moves,
    plan_moves,
    run_rename,
)

NAMES = [
    {"from": "S-3.5 World Sim", "to": "FullWorldTestbed"},
    {"from": "S-3.5", "to": "FullWorldTestbed"},
    {"from": "S-3", "to": "EcologyTestbed"},
    {"from": "T-1", "to": "HexWorldInspector"},
    {"from": "A4 Weather", "to": "DraoiHexWorldWeather"},
    {"from": "A4", "to": "DraoiHexWorldWeather", "guard_before": "[A-Z]{2}-"},
    {"from": "HexWorldMap", "to": "HexWorldRenderer3D"},
    {"regex": r"(?<![A-Za-z0-9])S26(?=[A-Z])", "to": "HydrologyTestbed"},
]


def _apply(text, names=NAMES, tokens=()):
    counts = {}
    return build_matcher(list(tokens), names).apply(text, names=True, counts=counts), counts


def test_longest_literal_wins_and_no_chaining():
    out, _ = _apply("S-3.5 World Sim and S-3.5 and S-3")
    assert out == "FullWorldTestbed and FullWorldTestbed and EcologyTestbed"


def test_digit_suffix_guards():
    out, _ = _apply("T-10 T-13 T-1. S-3.5x")
    # T-10/T-13 are other ids; S-3.5x is neither S-3.5 (alnum after) nor S-3 (.5 after).
    assert out == "T-10 T-13 HexWorldInspector. S-3.5x"


def test_ids_and_gdd_filenames_untouched():
    out, _ = _apply("CH-A5 AC-A4 PARK-A4 A4_TechnicalSpec.md AA4 A4a real-A4 A4-owned A4's")
    assert out == ("CH-A5 AC-A4 PARK-A4 A4_TechnicalSpec.md AA4 A4a "
                   "real-DraoiHexWorldWeather DraoiHexWorldWeather-owned DraoiHexWorldWeather's")


def test_word_boundary_keeps_longer_identifiers():
    out, _ = _apply("HexWorldMap HexWorldMapView HexWorldMap::Draw")
    assert out == "HexWorldRenderer3D HexWorldMapView HexWorldRenderer3D::Draw"


def test_regex_rule_and_counts():
    out, counts = _apply("S26RunParams SLOW_S26Verdict XS26Foo")
    assert out == "HydrologyTestbedRunParams SLOW_HydrologyTestbedVerdict XS26Foo"
    assert sum(counts.values()) == 2


def test_path_tokens_first_and_stem_implied():
    moves = [
        {"from": "docs/c/a4-weather", "to": "docs/c/draoihexworldweather"},
        {"from": "docs/c/a4-weather/a4-weather.md", "to": "docs/c/draoihexworldweather/draoihexworldweather.md"},
        {"from": "docs/c/s1/s1-editor-mockup.html", "to": "docs/c/s1/worldgeneration-editor-mockup.html"},
    ]
    tokens = path_tokens_from_moves(moves)
    assert ("a4-weather.md", "draoihexworldweather.md") not in tokens
    assert ("s1-editor-mockup.html", "worldgeneration-editor-mockup.html") in tokens
    out, _ = _apply("see @docs/c/a4-weather/a4-weather.md and xa4-weather", tokens=tokens)
    assert out == "see @docs/c/draoihexworldweather/draoihexworldweather.md and xa4-weather"


def test_paths_only_mode_skips_names():
    m = build_matcher([("a4-weather", "draoihexworldweather")], NAMES)
    counts = {}
    assert m.apply("A4 in a4-weather/", names=False, counts=counts) == "A4 in draoihexworldweather/"


def test_plan_moves_file_inside_moved_dir():
    moves = [
        {"from": "d/old", "to": "d/new"},
        {"from": "d/old/old.md", "to": "d/new/new.md"},
    ]
    planned = plan_moves(["d/old/old.md", "d/old/f.md", "d/other.md"], moves)
    assert planned == {"d/old/old.md": "d/new/new.md", "d/old/f.md": "d/new/f.md"}


def test_cleanup_collapses_double_testbed():
    counts = {}
    out = apply_cleanup("the EcologyTestbed testbed and EcologyTestbed Testbed",
                        [{"regex": r"(\w+Testbed) [Tt]estbed\b", "to": r"\1"}], counts)
    assert out == "the EcologyTestbed and EcologyTestbed"


@pytest.mark.skipif(shutil.which("git") is None, reason="git not available")
def test_end_to_end_apply_is_idempotent(tmp_path):
    root = tmp_path
    (root / "docs/c/a4-weather").mkdir(parents=True)
    (root / "docs/c/a4-weather/a4-weather.md").write_bytes(b"A4 spec\r\nsee ../s3/x.md\r\n")
    (root / "docs/research").mkdir(parents=True)
    (root / "docs/research/r.md").write_text("A4 at docs/c/a4-weather/a4-weather.md\n", encoding="utf-8")
    (root / "code.h").write_text("// docs/c/a4-weather/a4-weather.md\n", encoding="utf-8")
    subprocess.run(["git", "init", "-q"], cwd=root, check=True)
    subprocess.run(["git", "add", "-A"], cwd=root, check=True)
    spec = {
        "path_scope": ["docs/*"],
        "name_scope": ["docs/*"],
        "name_exclude": ["docs/research/*"],
        "moves": [
            {"from": "docs/c/a4-weather", "to": "docs/c/draoihexworldweather"},
            {"from": "docs/c/a4-weather/a4-weather.md",
             "to": "docs/c/draoihexworldweather/draoihexworldweather.md"},
        ],
        "names": [{"from": "A4", "to": "DraoiHexWorldWeather"}],
        "flag": ["S-1"],
        "report_scope": ["*.h"],
    }
    dry = run_rename(root, spec, apply=False)
    assert (root / "docs/c/a4-weather/a4-weather.md").exists()  # dry run touches nothing
    assert dry.moves == {"docs/c/a4-weather/a4-weather.md":
                         "docs/c/draoihexworldweather/draoihexworldweather.md"}
    assert [f for f, _, _ in dry.out_of_scope] == ["code.h"]

    run_rename(root, spec, apply=True)
    moved = root / "docs/c/draoihexworldweather/draoihexworldweather.md"
    assert moved.read_bytes() == b"DraoiHexWorldWeather spec\r\nsee ../s3/x.md\r\n"  # CRLF kept
    assert not (root / "docs/c/a4-weather").exists()
    research = (root / "docs/research/r.md").read_text(encoding="utf-8")
    assert research == "A4 at docs/c/draoihexworldweather/draoihexworldweather.md\n"  # path yes, name no

    again = run_rename(root, spec, apply=True)
    assert again.file_counts == {} and again.moves == {} and again.leftovers == []
