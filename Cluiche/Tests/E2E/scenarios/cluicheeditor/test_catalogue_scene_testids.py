"""Contract check: every data-testid the AssetCatalogue and Scene Editor journeys use exists in the page source.

Listed in each module's "## UI contract (EditorAutomation F7)" section (dia.assetcatalogueeditor / dia.sceneeditor).
The EntityTemplate editor is a vite UI; its ids are enforced by Vitest in Dia/DiaEntityTemplateEditor/UI/src."""
from pathlib import Path

import pytest

DIA = Path(__file__).resolve().parents[5] / "Dia"
CATALOGUE = (DIA / "DiaAssetCatalogueEditor/UI/index.html").read_text(encoding="utf-8")
SCENE = (DIA / "DiaSceneEditor/UI/index.html").read_text(encoding="utf-8")


@pytest.mark.parametrize("testid", ["ac-root", "ac-delete", "ac-delete-confirm"])
def test_catalogue_static_testid_present(testid):
    assert f'data-testid="{testid}"' in CATALOGUE


def test_catalogue_row_testid_prefix_present():
    assert 'data-testid="ac-row-\' + escHtml(r.id)' in CATALOGUE


def test_scene_root_testid_present():
    assert 'data-testid="se-root"' in SCENE


def test_scene_item_testid_prefix_and_aria_selected_present():
    assert "'data-testid', 'se-item-' + item._type + '-' + item.id" in SCENE
    assert "'aria-selected', isSel" in SCENE
