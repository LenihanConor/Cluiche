"""AC4 fixture: a journey that fails on purpose with a wrong native value. Intentionally red; only the forced suite
(plans/cluicheeditor/forced.json) lists it, and scripts/check_forced_journeys.py asserts the evidence it produces."""
import pytest

from editor_native import wait_native

pytestmark = [pytest.mark.journey(plugin="projectcontext", checks=["no_mutation"], fixture="small_project"),
              pytest.mark.allow_log_errors]


def test_forced_product_failure(editor_client):
    state = wait_native(editor_client, "project.get_state", lambda r: bool(r.get("name")), timeout=30)
    assert state["name"] == "this_is_not_the_project_name", state
