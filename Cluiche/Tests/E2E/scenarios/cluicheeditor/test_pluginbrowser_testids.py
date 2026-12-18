"""Contract check: every data-testid the Plugin Browser journeys use exists in the page source."""
from pathlib import Path

import pytest

PAGE = Path(__file__).resolve().parents[5] / "Dia/DiaEditor/Plugin/Assets/pluginbrowser/index.html"

# Static IDs, plus the prefixes of per-plug-in IDs (suffix is the plug-in typeId, built in script).
STATIC_IDS = ["pb-search", "pb-chip-all", "pb-chip-loaded", "pb-chip-available", "pb-list",
              "pb-detail-badge", "pb-error"]
DYNAMIC_PREFIXES = ["pb-row-", "pb-load-", "pb-unload-"]


@pytest.fixture(scope="module")
def source():
    return PAGE.read_text(encoding="utf-8")


@pytest.mark.parametrize("testid", STATIC_IDS)
def test_static_testid_present(source, testid):
    assert f'data-testid="{testid}"' in source


@pytest.mark.parametrize("prefix", DYNAMIC_PREFIXES)
def test_dynamic_testid_prefix_present(source, prefix):
    assert f'"data-testid", "{prefix}" + ' in source
