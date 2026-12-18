"""AC5 fixture: a correct journey whose FIRST editor launch is forced to miss readiness (env var
DIA_E2E_FORCE_UNREADY_ONCE=<flag file>, consumed by plugin._launch_editor). Without --retries it ends inconclusive;
with --retries 1 the second launch is normal and the journey passes, i.e. flaky. Only the forced suite lists it."""
import pytest

from editor_native import wait_native

pytestmark = [pytest.mark.journey(plugin="projectcontext", checks=["no_mutation"], fixture="small_project"),
              pytest.mark.allow_log_errors]


def test_forced_env_failure(editor_client):
    state = wait_native(editor_client, "project.get_state", lambda r: r.get("name") == "small_project", timeout=30)
    assert state["name"] == "small_project"
