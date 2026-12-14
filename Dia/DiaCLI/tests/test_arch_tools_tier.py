"""dia check arch: the tools tier (level 4) is parsed and checked; unparsed layer tags warn."""
from pathlib import Path

import pytest

from dia_cli.commands.check.arch_checker import run_arch_check
from dia_cli.commands.check.arch_layer_rules import check_layer_violation, parse_layer


def _module(repo: Path, name: str, module_id: str, layer: str, source: str = "") -> None:
    mod_dir = repo / "Dia" / name
    mod_dir.mkdir(parents=True, exist_ok=True)
    (mod_dir / f"dia.{module_id.split('.', 1)[1]}.architecture.module.md").write_text(
        f"---\nschema: dia.module.v1\nmodule_id: {module_id}\nname: {name}\n"
        f"path: Dia/{name}\nlayer: {layer}\n---\n",
        encoding="utf-8",
    )
    if source:
        (mod_dir / "A.cpp").write_text(source, encoding="utf-8")


@pytest.mark.parametrize("layer, expected", [
    ("tools/editor", (4, 0, "editor", "")),
    ("tools/inspector", (4, 0, "inspector", "")),
    ("4.0", (4, 0, "visualdebugger", "")),
    ("4.1-Gameplay", (4, 1, "visualdebugger", "gameplay")),
    ("4.1-Services", (4, 1, "visualdebugger", "services")),
])
def test_tools_tier_parses_as_level_4(layer, expected):
    assert parse_layer(layer) == expected


@pytest.mark.parametrize("layer", ["4.1-Nonsense", "4.2-Gameplay", "tools/other", "platform", "foundation/assets"])
def test_unknown_tags_do_not_parse(layer):
    assert parse_layer(layer) is None


def test_tools_tier_sits_above_domains_and_below_draoi():
    assert check_layer_violation("domain/gameplay/core", "tools/editor") is not None
    assert check_layer_violation("foundation/core", "4.1-Gameplay") is not None
    assert check_layer_violation("tools/inspector", "domain/visual/core") is None
    assert check_layer_violation("4.1-Physics", "domain/physics/core") is None
    assert check_layer_violation("draoi", "4.0") is None


def test_visual_debugger_base_may_not_use_domain_debuggers():
    assert check_layer_violation("4.0", "4.1-Gameplay") is not None
    assert check_layer_violation("4.1-Gameplay", "4.0") is None
    assert check_layer_violation("tools/editor", "tools/inspector") is None


def test_domain_module_including_a_tool_is_a_layer_violation(tmp_path):
    _module(tmp_path, "DiaEd", "dia.ed", "tools/editor")
    _module(tmp_path, "DiaG", "dia.g", "domain/gameplay/core", '#include <DiaEd/Foo.h>\n')
    violations, _, code = run_arch_check(tmp_path)
    assert code == 1
    assert [(v.from_module, v.to_module, v.kind) for v in violations] == [("dia.g", "dia.ed", "layer")]


def test_unparsed_layer_tag_is_a_loud_warning(tmp_path):
    _module(tmp_path, "DiaX", "dia.x", "4.1-Nonsense")
    _module(tmp_path, "DiaOk", "dia.ok", "tools/editor")
    _, warnings, _ = run_arch_check(tmp_path)
    unparsed = [w for w in warnings if "unrecognised layer" in w]
    assert len(unparsed) == 1
    assert "dia.x" in unparsed[0] and "4.1-Nonsense" in unparsed[0]
