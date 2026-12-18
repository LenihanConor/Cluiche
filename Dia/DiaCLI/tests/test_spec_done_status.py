"""spec-done status parsing: the value may carry a date or note after it."""
from __future__ import annotations

import pytest
import click

from dia_cli.commands.docs.spec_done_cmd import _update_spec_status


@pytest.mark.parametrize(
    "line",
    [
        "**Status:** `Approved`",
        "**Status:** Approved",
        "**Status:** `Approved` (2026-12-06)",
        "**Status:** Approved (2026-11-16)",
        "**Status:** Approved — amended 2026-12-04",
    ],
)
def test_status_with_suffix_is_rewritten(tmp_path, line):
    spec = tmp_path / "s.md"
    spec.write_text(f"# Spec\n\n{line}\n\nBody.\n", encoding="utf-8")
    assert _update_spec_status(spec) == "Approved → Done"
    text = spec.read_text(encoding="utf-8")
    assert "Done" in text and "Approved" not in text.split("\n\n")[1]


def test_suffix_is_preserved(tmp_path):
    spec = tmp_path / "s.md"
    spec.write_text("**Status:** `Approved` (2026-12-06)\n", encoding="utf-8")
    _update_spec_status(spec)
    assert spec.read_text(encoding="utf-8") == "**Status:** `Done` (2026-12-06)\n"


def test_status_heading_with_suffix(tmp_path):
    spec = tmp_path / "s.md"
    spec.write_text("## Status\n\n`Approved` (2026-10-20). Plan: x.plan.md.\n", encoding="utf-8")
    assert _update_spec_status(spec) == "Approved → Done"
    assert "`Done` (2026-10-20)" in spec.read_text(encoding="utf-8")


def test_non_approved_is_refused(tmp_path):
    spec = tmp_path / "s.md"
    spec.write_text("**Status:** `Draft` (2026-12-06)\n", encoding="utf-8")
    with pytest.raises(click.ClickException):
        _update_spec_status(spec)


def test_missing_status_is_an_error(tmp_path):
    spec = tmp_path / "s.md"
    spec.write_text("# nothing here\n", encoding="utf-8")
    with pytest.raises(click.ClickException):
        _update_spec_status(spec)


def test_dry_run_validates_without_writing(tmp_path):
    spec = tmp_path / "s.md"
    spec.write_text("**Status:** `Approved` (2026-12-06)\n", encoding="utf-8")
    assert _update_spec_status(spec, write=False) == "Approved → Done"
    assert "Approved" in spec.read_text(encoding="utf-8")


def test_dry_run_fails_like_the_real_run(tmp_path):
    spec = tmp_path / "s.md"
    spec.write_text("**Status:** `Draft` (2026-12-06)\n", encoding="utf-8")
    with pytest.raises(click.ClickException):
        _update_spec_status(spec, write=False)


from dia_cli.commands.docs.spec_done_cmd import _update_plan_header


def test_plan_header_does_not_swallow_the_next_paragraph(tmp_path):
    plan = tmp_path / "s.plan.md"
    plan.write_text("**Spec:** @x.md\n**Status:** In Progress\n\nAdds to `Foo/`: files.\n", encoding="utf-8")
    _update_plan_header(plan)
    assert plan.read_text(encoding="utf-8") == "**Spec:** @x.md\n**Status:** Done\n\nAdds to `Foo/`: files.\n"


def test_plan_header_keeps_trailing_note_on_the_same_line(tmp_path):
    plan = tmp_path / "s.plan.md"
    plan.write_text("**Status:** In Progress (rows 0 and 2 Done)\n\nBody.\n", encoding="utf-8")
    _update_plan_header(plan)
    assert plan.read_text(encoding="utf-8").startswith("**Status:** Done (rows 0 and 2 Done)\n\nBody.")
