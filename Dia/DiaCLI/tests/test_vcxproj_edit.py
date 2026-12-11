"""Structure-safety tests for .vcxproj / .vcxproj.filters insertion.

Regression: ``dia scaffold stage`` anchored its filters insertion on the line holding an
existing item's opening tag, so the new multi-line item landed INSIDE that element.
"""
from __future__ import annotations

import xml.etree.ElementTree as ET
from pathlib import Path

import click
import pytest

from dia_cli.commands.docs.vcxproj_cmd import add_to_filters, add_to_vcxproj
from dia_cli.commands.scaffold import module_cmd, stage_cmd
from dia_cli.utils.vcxproj_edit import edit_project_file, insert_items, validate_project_xml

NS = "{http://schemas.microsoft.com/developer/msbuild/2003}"
BOM = "﻿"

FILTERS = (
    '<?xml version="1.0" encoding="utf-8"?>\n'
    '<Project ToolsVersion="4.0" xmlns="http://schemas.microsoft.com/developer/msbuild/2003">\n'
    '  <ItemGroup>\n'
    '    <Filter Include="ApplicationFlow\\Modules\\TestStages">\n'
    '      <UniqueIdentifier>{a1b2c3d4-e5f6-7890-abcd-ef1234567890}</UniqueIdentifier>\n'
    '    </Filter>\n'
    '  </ItemGroup>\n'
    '  <ItemGroup>\n'
    '    <ClCompile Include="Main.cpp" />\n'
    '    <ClCompile Include="Modules\\TestStages\\TestStageHUDModule.cpp">\n'
    '      <Filter>ApplicationFlow\\Modules\\TestStages</Filter>\n'
    '    </ClCompile>\n'
    '  </ItemGroup>\n'
    '  <ItemGroup>\n'
    '    <ClInclude Include="Modules\\TestStages\\TestStageHUDModule.h">\n'
    '      <Filter>ApplicationFlow\\Modules\\TestStages</Filter>\n'
    '    </ClInclude>\n'
    '  </ItemGroup>\n'
    '</Project>\n'
)


def _write(path: Path, text: str, *, crlf: bool, bom: bool) -> bytes:
    if crlf:
        text = text.replace("\n", "\r\n")
    if bom:
        text = BOM + text
    data = text.encode("utf-8")
    path.write_bytes(data)
    return data


def _items_not_in_itemgroup(root: ET.Element) -> list:
    bad = []
    # An item element must be a direct child of an ItemGroup, never of another item.
    parents = {child: parent for parent in root.iter() for child in parent}
    for el in root.iter():
        if el.get("Include") and el.tag in (NS + "ClCompile", NS + "ClInclude"):
            if parents[el].tag != NS + "ItemGroup":
                bad.append(el.get("Include"))
    return bad


@pytest.mark.parametrize("crlf", [False, True])
@pytest.mark.parametrize("bom", [False, True])
def test_stage_filters_insert_is_structurally_safe_and_byte_exact(tmp_path, crlf, bom):
    p = tmp_path / "CluicheTest.vcxproj.filters"
    before = _write(p, FILTERS, crlf=crlf, bom=bom)

    stage_cmd._update_vcxproj_filters(p, "FooTestStageModule")

    after = p.read_bytes()
    root = ET.fromstring(after)
    assert _items_not_in_itemgroup(root) == []
    items = {el.get("Include"): el for el in root.iter() if el.get("Include")}
    for ext, tag in (("cpp", "ClCompile"), ("h", "ClInclude")):
        el = items[f"Modules\\TestStages\\FooTestStageModule.{ext}"]
        assert el.tag == NS + tag
        assert el.find(NS + "Filter").text == "ApplicationFlow\\Modules\\TestStages"
    # The pre-existing multi-line HUD items are untouched: still hold only their Filter.
    hud = items["Modules\\TestStages\\TestStageHUDModule.cpp"]
    assert [c.tag for c in hud] == [NS + "Filter"]
    # Byte-exact except the inserted lines: BOM and newline style preserved.
    assert after.startswith(b"\xef\xbb\xbf") == bom
    nl = b"\r\n" if crlf else b"\n"
    assert (b"\r\n" in after) == crlf
    assert after.count(b"\n") == after.count(nl)
    # Deleting exactly the 6 inserted lines must restore the original bytes.
    lines = after.split(nl)
    idx = [i for i, ln in enumerate(lines) if b"FooTestStageModule" in ln]
    drop = set()
    for i in idx:
        drop.update(range(i, i + (3 if ln_is_open(lines[i]) else 1)))
    assert len(drop) == 6
    assert nl.join(ln for i, ln in enumerate(lines) if i not in drop) == before


def ln_is_open(line: bytes) -> bool:
    return not line.rstrip().endswith(b"/>")


def test_old_anchor_shape_last_item_multiline_does_not_nest(tmp_path):
    """The exact shape that broke: the last item of the group is a multi-line element."""
    p = tmp_path / "x.vcxproj.filters"
    _write(p, FILTERS, crlf=True, bom=False)
    stage_cmd._update_vcxproj_filters(p, "BarTestStageModule")
    root = ET.fromstring(p.read_bytes())
    hud = [e for e in root.iter(NS + "ClCompile") if e.get("Include", "").endswith("TestStageHUDModule.cpp")][0]
    assert [c.tag for c in hud] == [NS + "Filter"]
    assert _items_not_in_itemgroup(root) == []


def test_vcxproj_add_filters_multiline_last_entry(tmp_path):
    p = tmp_path / "P.vcxproj.filters"
    _write(p, FILTERS, crlf=True, bom=True)
    assert add_to_filters(p, "Modules\\TestStages\\Baz.cpp", False, "ApplicationFlow\\Modules\\TestStages")
    assert add_to_filters(p, "Modules\\TestStages\\Baz.h", True, "ApplicationFlow\\Modules\\TestStages")
    root = ET.fromstring(p.read_bytes())
    assert _items_not_in_itemgroup(root) == []
    inc = {e.get("Include") for e in root.iter() if e.get("Include")}
    assert {"Modules\\TestStages\\Baz.cpp", "Modules\\TestStages\\Baz.h"} <= inc


def test_vcxproj_add_new_filter_declaration_in_filter_group(tmp_path):
    p = tmp_path / "P.vcxproj.filters"
    _write(p, FILTERS, crlf=False, bom=False)
    add_to_filters(p, "New\\Thing.cpp", False, "New")
    root = ET.fromstring(p.read_bytes())
    groups = [g for g in root if g.tag == NS + "ItemGroup"]
    decl = [f for f in groups[0] if f.tag == NS + "Filter"]
    assert [f.get("Include") for f in decl] == ["ApplicationFlow\\Modules\\TestStages", "New"]
    assert decl[1].find(NS + "UniqueIdentifier").text.startswith("{")


def test_vcxproj_add_preserves_crlf_bom(tmp_path):
    proj = (
        '<?xml version="1.0" encoding="utf-8"?>\n'
        '<Project xmlns="http://schemas.microsoft.com/developer/msbuild/2003">\n'
        '  <ItemGroup>\n    <ClCompile Include="a.cpp" />\n  </ItemGroup>\n</Project>\n'
    )
    p = tmp_path / "P.vcxproj"
    before = _write(p, proj, crlf=True, bom=True)
    assert add_to_vcxproj(p, "b.cpp", False)
    after = p.read_bytes()
    assert after == before.replace(
        b'a.cpp" />\r\n', b'a.cpp" />\r\n    <ClCompile Include="b.cpp" />\r\n'
    )


def test_module_scaffold_filters_multiline_last_entry(tmp_path):
    p = tmp_path / "DiaCore.vcxproj.filters"
    _write(p, FILTERS, crlf=False, bom=False)
    module_cmd._update_vcxproj_filters(p, "Widget")
    root = ET.fromstring(p.read_bytes())
    assert _items_not_in_itemgroup(root) == []
    inc = {e.get("Include") for e in root.iter() if e.get("Include")}
    assert {"Widget\\Widget.cpp", "Widget\\Widget.h"} <= inc


def test_ill_formed_input_aborts_without_writing(tmp_path):
    broken = FILTERS.replace("    </ClCompile>\n  </ItemGroup>", "  </ItemGroup>", 1)  # unclosed element
    p = tmp_path / "bad.vcxproj.filters"
    before = _write(p, broken, crlf=False, bom=False)
    with pytest.raises(click.ClickException, match="not well-formed"):
        stage_cmd._update_vcxproj_filters(p, "FooTestStageModule")
    assert p.read_bytes() == before


def test_no_itemgroup_for_tag_aborts(tmp_path):
    p = tmp_path / "e.vcxproj"
    before = _write(p, '<Project>\n  <ItemGroup>\n    <None Include="x" />\n  </ItemGroup>\n</Project>\n',
                    crlf=False, bom=False)
    with pytest.raises(click.ClickException, match="ItemGroup"):
        edit_project_file(p, [("ClCompile", '    <ClCompile Include="a.cpp" />')])
    assert p.read_bytes() == before


def test_validate_rejects_item_nested_in_item():
    nested = (
        '<Project><ItemGroup>\n<ClCompile Include="a.cpp">\n'
        '<ClCompile Include="new.cpp" />\n<Filter>F</Filter>\n</ClCompile>\n</ItemGroup></Project>'
    )
    with pytest.raises(click.ClickException, match="direct children"):
        validate_project_xml(nested, ["new.cpp"])


def test_insert_items_empty_group_line_style():
    text = '<Project>\n  <ItemGroup>\n    <ClCompile Include="a.cpp" />\n  </ItemGroup>\n</Project>\n'
    out = insert_items(text, [("ClCompile", '    <ClCompile Include="b.cpp" />')])
    assert out == text.replace('a.cpp" />\n', 'a.cpp" />\n    <ClCompile Include="b.cpp" />\n')


def test_committed_cluichetest_filters_items_are_direct_children():
    root_dir = Path(__file__).resolve().parents[3]
    f = root_dir / "Cluiche" / "CluicheTest" / "CluicheTest.vcxproj.filters"
    if not f.is_file():
        pytest.skip("repo file not available")
    root = ET.fromstring(f.read_bytes())
    assert _items_not_in_itemgroup(root) == []


# --- nested-item detection and repair -------------------------------------

NESTED = (
    '<?xml version="1.0" encoding="utf-8"?>\r\n'
    '<Project ToolsVersion="4.0" xmlns="http://schemas.microsoft.com/developer/msbuild/2003">\r\n'
    '  <ItemGroup>\r\n'
    '    <ClInclude Include="A.h">\r\n'
    '    <ClInclude Include="B.h" />\r\n'
    '    <ClInclude Include="C.h">\r\n'
    '      <Filter>Health</Filter>\r\n'
    '    </ClInclude>\r\n'
    '      <Filter>Testing</Filter>\r\n'
    '    </ClInclude>\r\n'
    '  </ItemGroup>\r\n'
    '</Project>\r\n'
)


def test_find_nested_items_reports_includes():
    from dia_cli.utils.vcxproj_edit import find_nested_items
    assert find_nested_items(NESTED) == ["B.h", "C.h"]


def test_find_nested_items_clean_file_is_empty():
    from dia_cli.utils.vcxproj_edit import find_nested_items
    assert find_nested_items('<Project><ItemGroup><ClInclude Include="A.h" /></ItemGroup></Project>') == []


def test_repair_flattens_and_keeps_every_include_and_filter():
    import xml.etree.ElementTree as ET
    from dia_cli.utils.vcxproj_edit import find_nested_items, repair_nested_items
    fixed = repair_nested_items(NESTED)
    assert find_nested_items(fixed) == []
    root = ET.fromstring(fixed.encode("utf-8"))
    group = next(iter(root))
    got = {i.get("Include"): (i.findtext("{*}Filter")) for i in group}
    assert got == {"A.h": "Testing", "B.h": None, "C.h": "Health"}
    assert "\r\n" in fixed and "\n" not in fixed.replace("\r\n", "")


def test_repair_is_noop_on_clean_text():
    from dia_cli.utils.vcxproj_edit import repair_nested_items
    clean = repair_nested_items(NESTED)
    assert repair_nested_items(clean) == clean


def test_precommit_flags_nested_project_items(tmp_path):
    from dia_cli.commands.docs.precommit_cmd import _check_nested_project_items
    bad = tmp_path / "X.vcxproj.filters"
    bad.write_bytes(NESTED.encode("utf-8"))
    good = tmp_path / "Y.vcxproj.filters"
    good.write_bytes(NESTED.replace('    <ClInclude Include="B.h" />\r\n', "").replace(
        '    <ClInclude Include="C.h">\r\n      <Filter>Health</Filter>\r\n    </ClInclude>\r\n', "").encode("utf-8"))
    problems = _check_nested_project_items([bad, good])
    assert len(problems) == 1 and "X.vcxproj.filters" in problems[0]


def test_repair_command_applies_and_reports(tmp_path, monkeypatch):
    import subprocess
    from click.testing import CliRunner
    from dia_cli.cli_main import cli
    subprocess.run(["git", "init", "-q"], cwd=tmp_path, check=True)
    f = tmp_path / "P.vcxproj.filters"
    f.write_bytes(NESTED.encode("utf-8"))
    subprocess.run(["git", "add", "."], cwd=tmp_path, check=True)
    monkeypatch.setattr("dia_cli.commands.docs.vcxproj_cmd.find_repo_root", lambda _f: tmp_path)
    r = CliRunner().invoke(cli, ["docs", "vcxproj-repair"])
    assert r.exit_code == 1 and "NESTED" in r.output
    r = CliRunner().invoke(cli, ["docs", "vcxproj-repair", "--apply"])
    assert r.exit_code == 0 and "FIXED" in r.output
    r = CliRunner().invoke(cli, ["docs", "vcxproj-repair"])
    assert r.exit_code == 0
