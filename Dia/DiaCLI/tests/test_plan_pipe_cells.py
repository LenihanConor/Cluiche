import click
import pytest

from dia_cli.commands.docs.plan_cmd import _parse_plan_row, update_plan_task

HDR = "| # | Task | Test | Status | Model | Notes |\n|---|---|---|---|---|---|\n"


def test_backticked_pipes_stay_in_one_cell():
    row = _parse_plan_row("| 3 | Cmds | `set|get|list` | Not Started | sonnet | |")
    assert row["test"] == "`set|get|list`"
    assert row["status"] == "Not Started"


def test_escaped_pipe_stays_in_one_cell():
    row = _parse_plan_row(r"| 3 | Cmds | a\|b | Not Started | sonnet | |")
    assert row["test"] == r"a\|b"
    assert row["status"] == "Not Started"


def test_bare_pipe_row_is_refused_with_row_named(tmp_path):
    p = tmp_path / "x.plan.md"
    p.write_text(HDR + "| 3 | Cmds | set|get | Not Started | sonnet | |\n", encoding="utf-8")
    with pytest.raises(click.ClickException, match="Task #3"):
        update_plan_task(p, "3", "In Progress", None, None, force=True)
    assert "set|get" in p.read_text(encoding="utf-8")


def test_update_with_backticked_pipes_writes_correct_cell(tmp_path):
    p = tmp_path / "x.plan.md"
    p.write_text(HDR + "| 3 | Cmds | `set|get|list` | Not Started | sonnet | |\n", encoding="utf-8")
    update_plan_task(p, "3", "In Progress", None, None)
    assert "| `set|get|list` | In Progress | sonnet |" in p.read_text(encoding="utf-8")
