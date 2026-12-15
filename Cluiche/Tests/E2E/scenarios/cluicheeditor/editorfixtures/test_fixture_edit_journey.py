"""journey-checks-and-evidence Task 2, AC2: a journey that edits leaves the checked-in fixture unchanged.

editor_app opens the marker's fixture (a run-folder copy); the journey edits the copy and reloads the project.
"""
import pytest

from editor_fixtures import fixture_source, project_files, snapshot_tree
from editor_native import wait_native

pytestmark = [pytest.mark.journey(plugin="projectcontext", checks=["no_mutation"], fixture="small_project"),
              pytest.mark.allow_log_errors]   # implicit scan reads the newest session log, which carries an unrelated EmitPythonStubs error


def test_edit_journey_leaves_checked_in_fixture_unchanged(editor_app, editor_client):
    checked_in = snapshot_tree(fixture_source("small_project"))
    copy_dir = editor_app.workdir / "fixtures" / "small_project"
    _, diagame = project_files(copy_dir)

    state = wait_native(editor_client, "project.get_state", lambda r: r.get("name") == "small_project", timeout=30)
    assert state["diagamePath"].replace("\\", "/").endswith("fixtures/small_project/small_project.diagame"), state

    # Edit the copy on disk, then close and reopen the project through the editor.
    (copy_dir / "assets.catalogue.json").write_text('{"assets": []}\n', encoding="utf-8")
    editor_client.send_command("project.close", {}, timeout=10)
    wait_native(editor_client, "project.get_state", lambda r: r.get("name") == "")
    editor_client.send_command("project.open_path", {"path": str(diagame)}, timeout=30)
    wait_native(editor_client, "project.get_state", lambda r: r.get("name") == "small_project")

    assert snapshot_tree(copy_dir) != checked_in           # the copy really changed
    assert snapshot_tree(fixture_source("small_project")) == checked_in
