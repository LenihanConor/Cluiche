"""journey-checks-and-evidence Task 2: prepare_fixture / snapshot_tree unit tests (no editor)."""
import sys
from pathlib import Path

import pytest

E2E_DIR = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(E2E_DIR))

import editor_fixtures  # noqa: E402

NAMES = ["empty_project", "small_project", "large_project"]


@pytest.mark.parametrize("name", NAMES)
def test_checked_in_fixture_has_project_files(name):
    src = editor_fixtures.fixture_source(name)
    assert len(list(src.glob("*.cluicheproj"))) == 1
    assert len(list(src.glob("*.diagame"))) == 1
    assert (src / "assets.catalogue.json").is_file()


def test_prepare_fixture_copy_is_independent(tmp_path):
    before = editor_fixtures.snapshot_tree(editor_fixtures.fixture_source("small_project"))
    copy = editor_fixtures.prepare_fixture("small_project", tmp_path)
    assert copy.is_relative_to(tmp_path)
    assert editor_fixtures.snapshot_tree(copy) == before

    cat = copy / "assets.catalogue.json"
    cat.write_text("mutated", encoding="utf-8")
    (copy / "new_file.txt").write_text("x", encoding="utf-8")

    assert editor_fixtures.snapshot_tree(editor_fixtures.fixture_source("small_project")) == before
    assert editor_fixtures.snapshot_tree(copy) != before


def test_prepare_fixture_is_fresh_each_call(tmp_path):
    first = editor_fixtures.prepare_fixture("empty_project", tmp_path)
    (first / "junk.txt").write_text("x", encoding="utf-8")
    second = editor_fixtures.prepare_fixture("empty_project", tmp_path)
    assert second == first
    assert not (second / "junk.txt").exists()


def test_unknown_fixture_raises(tmp_path):
    with pytest.raises(FileNotFoundError):
        editor_fixtures.prepare_fixture("nope_project", tmp_path)


def test_snapshot_tree_detects_edit_add_and_remove(tmp_path):
    (tmp_path / "a").mkdir()
    (tmp_path / "a" / "f.txt").write_text("1", encoding="utf-8")
    base = editor_fixtures.snapshot_tree(tmp_path)
    assert list(base) == ["a/f.txt"]
    assert editor_fixtures.snapshot_tree(tmp_path) == base
    (tmp_path / "a" / "f.txt").write_text("2", encoding="utf-8")
    assert editor_fixtures.snapshot_tree(tmp_path) != base
    (tmp_path / "a" / "f.txt").write_text("1", encoding="utf-8")
    assert editor_fixtures.snapshot_tree(tmp_path) == base
    (tmp_path / "g.txt").write_text("", encoding="utf-8")
    assert editor_fixtures.snapshot_tree(tmp_path) != base
