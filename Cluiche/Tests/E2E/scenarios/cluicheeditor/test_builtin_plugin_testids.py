"""Contract check: every data-testid the Hello, Home and OutputConsole journeys use exists in the page source.

Listed in Dia/DiaEditor/dia.editor.architecture.module.md ("Built-in panel UI contract")."""
from pathlib import Path

import pytest

ASSETS = Path(__file__).resolve().parents[5] / "Dia/DiaEditor/Plugin/Assets"

STATIC_IDS = [
    ("hello", "hello-root"), ("hello", "hello-title"),
    ("home", "home-root"), ("home", "home-title"),
    ("outputconsole", "oc-root"), ("outputconsole", "oc-log"), ("outputconsole", "oc-clear"),
    ("outputconsole", "oc-filter-debug"), ("outputconsole", "oc-filter-info"),
    ("outputconsole", "oc-filter-warning"), ("outputconsole", "oc-filter-error"),
]


@pytest.mark.parametrize("panel,testid", STATIC_IDS)
def test_static_testid_present(panel, testid):
    source = (ASSETS / panel / "index.html").read_text(encoding="utf-8")
    assert f'data-testid="{testid}"' in source


def test_console_entry_testid_prefix_present():
    source = (ASSETS / "outputconsole" / "index.html").read_text(encoding="utf-8")
    assert '"data-testid", "oc-entry-" + ' in source
