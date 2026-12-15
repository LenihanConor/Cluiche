"""no_mutation journey (journey-checks-and-evidence AC1): browsing the Plugin Browser (selecting a row, reading the
detail pane) must not change native plug-in state or the project fixture copy."""
import pytest

import editor_checks

PLUGIN = "DiaEntityTemplateEditor"

pytestmark = [pytest.mark.journey(plugin="pluginbrowser", checks=["no_mutation"], fixture="small_project"),
              pytest.mark.allow_log_errors]   # implicit scan reads the newest session log, which carries an unrelated EmitPythonStubs error


def _loaded(reply):
    return sorted((p["typeId"], p["loaded"]) for p in reply["plugins"])


def test_browsing_plugins_does_not_mutate_state_or_project(editor_app, editor_client, editor_ui):
    pb = editor_ui.plugin("pluginbrowser")
    pb.wait_for("pb-list", timeout=30)
    fixture_dir = editor_app.workdir / "fixtures" / "small_project"

    with editor_checks.no_mutation(editor_client, "plugin_browser.get_available", fixture_dir, project=_loaded):
        pb.wait_for(f"pb-row-{PLUGIN}")
        pb.click(f"pb-row-{PLUGIN}")
        pb.wait_until(lambda: pb.text("pb-detail-badge") != "")
