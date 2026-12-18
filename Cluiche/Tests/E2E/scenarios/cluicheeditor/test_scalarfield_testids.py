"""Contract check: every data-testid the ScalarField inspector journey uses exists in the page source.

Listed in Dia/DiaScalarFieldInspector/Docs/dia.diascalarfieldinspector.architecture.module.md ("UI contract
(EditorAutomation F7)"). The UI is a single plain HTML file, so the ids are checked against its source."""
from pathlib import Path

import pytest

HTML = (Path(__file__).resolve().parents[5] / "Dia/DiaScalarFieldInspector/UI/index.html").read_text(encoding="utf-8")


@pytest.mark.parametrize("testid", ["sf-root", "sf-conn-badge", "sf-field-list", "sf-placeholder"])
def test_scalarfield_testid_present(testid):
    assert f'data-testid="{testid}"' in HTML


def test_conn_badge_publishes_data_state():
    assert "setAttribute('data-state', 'connected')" in HTML
    assert "setAttribute('data-state', 'disconnected')" in HTML
