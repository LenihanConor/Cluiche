"""DiaTestSuites Feature 1, Task 1: suite table parsing, layer expansion and selection."""
import textwrap

import pytest

from dia_cli.commands.pipeline.pipeline_config import (
    LAYERS,
    PipelineConfigError,
    expand_layers,
    load_pipeline_config,
    select_suites,
    suite_for_path,
)


def _write(tmp_path, body: str):
    (tmp_path / "pipeline.toml").write_text(textwrap.dedent(body), encoding="utf-8")
    return tmp_path


SUITES_TOML = """
    [global]
    default_target = "googletest"

    [targets.googletest]
    stages = ["compile-code", "deploy"]
    full_suite_config = "Release"

    [targets.googletest.suites.DiaTests]
    project = "Dia/Tests/DiaTests/DiaTests.vcxproj"
    exe = "Cluiche/bin/DiaTests/{config}/x64/DiaTests.exe"
    layers = ["dia"]
    tests_dir = "Dia/Tests/DiaTests"
    owns = ["Dia"]

    [targets.googletest.suites.DiaTests.deploy]
    files = [ { src = "External/Python311/python311.dll", dest = "$(OutDir)" } ]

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
    owns = ["Cluiche/CoW", "Draoi/HexWorldCoW"]
"""

LEGACY_TOML = """
    [targets.googletest]
    project = "Cluiche/Tests/GoogleTests/GoogleTests.vcxproj"
    exe = "Cluiche/bin/GoogleTests/{config}/x64/GoogleTests.exe"
    stages = ["compile-code", "deploy"]

    [targets.googletest.deploy]
    files = [ { src = "a.dll", dest = "$(OutDir)" } ]
"""


# --- parsing ---------------------------------------------------------------

def test_suites_parse_in_declaration_order(tmp_path):
    cfg = load_pipeline_config(_write(tmp_path, SUITES_TOML))
    t = cfg.targets["googletest"]
    assert [s.name for s in t.suites] == ["DiaTests", "DraoiTests", "CoWTests"]
    dia = t.suites[0]
    assert dia.project == "Dia/Tests/DiaTests/DiaTests.vcxproj"
    assert dia.exe.endswith("DiaTests.exe") and "{config}" in dia.exe
    assert dia.layers == ["dia"]
    assert dia.tests_dir == "Dia/Tests/DiaTests"
    assert dia.owns == ["Dia"]
    assert [f.src for f in dia.deploy] == ["External/Python311/python311.dll"]
    assert t.full_suite_config == "Release"


def test_suites_target_does_not_need_top_level_project(tmp_path):
    cfg = load_pipeline_config(_write(tmp_path, SUITES_TOML))
    # Back-compat: code that reads target.project still gets the first suite's project.
    assert cfg.targets["googletest"].project == "Dia/Tests/DiaTests/DiaTests.vcxproj"


def test_legacy_target_has_no_suites_but_one_effective_suite(tmp_path):
    cfg = load_pipeline_config(_write(tmp_path, LEGACY_TOML))
    t = cfg.targets["googletest"]
    assert t.suites == []
    eff = t.effective_suites()
    assert len(eff) == 1
    assert eff[0].name == "GoogleTests"  # named after the exe, like a declared suite
    assert eff[0].project == "Cluiche/Tests/GoogleTests/GoogleTests.vcxproj"
    assert [f.src for f in eff[0].deploy] == ["a.dll"]
    assert t.suites == []  # effective_suites never mutates the target


def test_effective_suites_of_suites_target_is_the_suites(tmp_path):
    t = load_pipeline_config(_write(tmp_path, SUITES_TOML)).targets["googletest"]
    assert t.effective_suites() == t.suites


def test_mixing_suites_with_top_level_project_is_an_error(tmp_path):
    body = SUITES_TOML.replace(
        '[targets.googletest]\n',
        '[targets.googletest]\n    project = "x.vcxproj"\n', 1)
    with pytest.raises(PipelineConfigError, match="googletest.*suites"):
        load_pipeline_config(_write(tmp_path, body))


def test_suite_missing_required_key_is_an_error(tmp_path):
    body = SUITES_TOML.replace('    layers = ["draoi"]\n', "")
    with pytest.raises(PipelineConfigError, match="DraoiTests.*layers"):
        load_pipeline_config(_write(tmp_path, body))


def test_suite_with_unknown_layer_is_an_error(tmp_path):
    body = SUITES_TOML.replace('layers = ["draoi"]', 'layers = ["draoi", "bogus"]')
    with pytest.raises(PipelineConfigError, match="bogus"):
        load_pipeline_config(_write(tmp_path, body))


# --- expand_layers ---------------------------------------------------------

def test_layers_constant_order():
    assert LAYERS == ("dia", "draoi", "cow", "cluiche")


def test_expand_single_and_comma_and_repeat():
    assert expand_layers(["draoi"]) == {"draoi"}
    assert expand_layers(["draoi,cow"]) == {"draoi", "cow"}
    assert expand_layers(["draoi", "cow"]) == {"draoi", "cow"}


def test_expand_dia_is_just_dia():
    assert expand_layers(["dia"]) == {"dia"}


def test_expand_core_is_no_longer_a_layer():
    with pytest.raises(PipelineConfigError, match="core"):
        expand_layers(["core"])


def test_expand_dedupes_and_ignores_blanks_and_case():
    assert expand_layers(["dia,dia", " Draoi ", ""]) == {"dia", "draoi"}


def test_expand_empty_means_no_selection():
    assert expand_layers([]) is None
    assert expand_layers(()) is None


def test_expand_unknown_lists_valid_values():
    with pytest.raises(PipelineConfigError) as e:
        expand_layers(["dia,bogus"])
    msg = str(e.value)
    assert "bogus" in msg
    for layer in LAYERS:
        assert layer in msg


# --- select_suites ---------------------------------------------------------

def _suites(tmp_path):
    return load_pipeline_config(_write(tmp_path, SUITES_TOML)).targets["googletest"].suites


def test_select_none_selects_all(tmp_path):
    s = _suites(tmp_path)
    assert select_suites(s, None) == s


def test_select_by_layer_keeps_declaration_order(tmp_path):
    s = _suites(tmp_path)
    assert [x.name for x in select_suites(s, {"cow", "draoi"})] == ["DraoiTests", "CoWTests"]


def test_select_dia_picks_only_the_dia_suite(tmp_path):
    s = _suites(tmp_path)
    assert [x.name for x in select_suites(s, {"dia"})] == ["DiaTests"]


def test_select_layer_no_suite_has_gives_empty(tmp_path):
    s = _suites(tmp_path)
    assert select_suites(s, {"cluiche"}) == []


# --- suite_for_path --------------------------------------------------------

def test_suite_for_path_longest_prefix_wins(tmp_path):
    s = _suites(tmp_path)
    assert suite_for_path(s, "Draoi/HexWorldCoW/Foo.h").name == "CoWTests"
    assert suite_for_path(s, "Draoi/HexWorldWeather/Foo.h").name == "DraoiTests"


def test_suite_for_path_normalises_slashes_and_case(tmp_path):
    s = _suites(tmp_path)
    assert suite_for_path(s, "dia\\DiaCore\\X.h").name == "DiaTests"
    assert suite_for_path(s, "Cluiche\\CoW\\Modules\\X.h").name == "CoWTests"


def test_suite_for_path_does_not_match_partial_folder_names(tmp_path):
    s = _suites(tmp_path)
    assert suite_for_path(s, "DiaExtra/X.h") is None  # "Dia" must not prefix-match "DiaExtra"


def test_suite_for_path_no_match(tmp_path):
    assert suite_for_path(_suites(tmp_path), "External/x.h") is None
