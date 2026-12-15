"""edit_undo_redo journey (journey-checks-and-evidence AC1) on the Application Flow Editor's manifest model.

Real native state: manifest.apply_command (AddStage) changes the loaded manifest, history.undo restores it,
history.redo reapplies it. The edit is driven through the plug-in's DiaAPI commands (the same commands its UI sends);
the panel itself has no test IDs yet, so the UI is not clicked here (known gap).
Compared state is (stage names count, isDirty): the stage name text itself is not compared because AddStage currently
stores a dangling name string (state replies show garbage text), a product bug found by this journey.
"""
import pytest

import editor_checks
from editor_native import wait_native

PLUGIN = "DiaApplicationFlowEditor"
ADD_STAGE = {"commandType": "AddStage", "name": "Gamma", "manifestPath": "stages/gamma.diastage"}

pytestmark = [pytest.mark.journey(plugin="applicationfloweditor", checks=["edit_undo_redo"], fixture="small_project"),
              pytest.mark.allow_log_errors]   # implicit scan reads the newest session log, which carries an unrelated EmitPythonStubs error


def _stages_and_dirty(reply):
    state = reply["state"]
    stages = state["manifest"]["stages"]
    return (tuple(st.get("name") for st in stages), tuple(st.get("manifestPath") for st in stages), state["isDirty"])


def test_add_stage_undo_redo(editor_client):
    c = editor_client
    c.send_command("plugin_browser.load", {"typeId": PLUGIN})
    wait_native(c, "manifest.get_state", lambda r: r["state"]["hasManifest"], timeout=30)

    def edit(_plugin):
        assert c.send_command("manifest.apply_command", ADD_STAGE)["ok"]

    editor_checks.edit_undo_redo(plugin=None, client=c, edit=edit, undo="history.undo", redo="history.redo",
                                 get_state_cmd="manifest.get_state", project=_stages_and_dirty)
