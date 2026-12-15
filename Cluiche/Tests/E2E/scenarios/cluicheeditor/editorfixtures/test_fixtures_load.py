"""journey-checks-and-evidence Task 2, AC2: each checked-in project fixture loads in the real editor.

The editor is launched on a run-folder copy (prepare_fixture), then project.get_state (native gateway) must name it.
"""
import pytest

from client import DiaClient
from editor_fixtures import prepare_fixture, project_files, snapshot_tree, fixture_source
from editor_native import wait_native

# The implicit log-error scan reads the newest CluicheEditor session log, which pre-exists these tests and carries an unrelated
# EmitPythonStubs error (same for pluginbrowser journeys); these tests assert on native state instead.
pytestmark = pytest.mark.allow_log_errors

NAMES = ["empty_project", "small_project", "large_project"]


@pytest.mark.parametrize("name", NAMES)
def test_fixture_loads_in_editor(editors, tmp_path, name):
    checked_in = snapshot_tree(fixture_source(name))
    cluicheproj, diagame = project_files(prepare_fixture(name, tmp_path))
    ed = editors(workdir=tmp_path / "run", project=diagame, cluicheproj=cluicheproj).start()
    ed.wait_ready(timeout=90)
    client = DiaClient(port=ed.gateway_port)
    client.connect(timeout=30.0)
    try:
        state = wait_native(client, "project.get_state", lambda r: r.get("name") == name,
                            timeout=30)
        assert state["name"] == name
        assert state["diagamePath"].replace("\\", "/").endswith(f"{name}/{diagame.name}"), state
    finally:
        client.disconnect()
        ed.quit()
    assert snapshot_tree(fixture_source(name)) == checked_in
