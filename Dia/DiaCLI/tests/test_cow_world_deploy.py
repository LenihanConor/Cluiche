"""CoW world-layout deploy test (HexWorldAssetBundle deploy-and-aliases AC 8).

A `world`-tagged, global-scope record whose source_path is
`Global/Weather/Packs/fixture.weather.json` must deploy to
`<deployroot>/global/world/Weather/Packs/fixture.weather.json`, which is where
a no-`source` asset resolution (`<deployroot>/global/world/<rel>`) looks.
Uses the real BuildRunner against a scratch asset folder; the path rule itself
is covered by test_layout_world_deploy.py.
"""
from __future__ import annotations

import json
from pathlib import Path

from dia_cli.commands.asset.context import BuildContext
from dia_cli.commands.asset.handlers import register_built_in_handlers
from dia_cli.commands.asset.registry import AssetHandlerRegistry
from dia_cli.commands.asset.runner import BuildRunner
from dia_cli.utils.dia_output import OutputContext

_REL = "Weather/Packs/fixture.weather.json"
_PAYLOAD = b'{"fixture": true}'


def _deploy(tmp_path: Path, tags: list[str]) -> Path:
    source_root = tmp_path / "Assets" / "CoW"
    pack = source_root / "Global" / "Weather" / "Packs"
    pack.mkdir(parents=True)
    (pack / "fixture.weather.json").write_bytes(_PAYLOAD)

    catalogue = {"assets": [{
        "id": "weather.fixture",
        "type": "weather",
        "source_path": "Global/" + _REL,
        "content_hash": 0,
        "status": "active",
        "scope": "global",
        "stage_name": "",
        "author": "game",
        "tags": tags,
        "references": [],
    }]}
    deploy_root = tmp_path / "bin" / "CoW" / "Debug" / "x64" / "assets"
    context = BuildContext(
        catalogue=catalogue, config="Debug", platform="x64", app_name="CoW",
        deploy_root=deploy_root, asset_stages=[],
        output=OutputContext(log_dir=tmp_path / "logs", quiet=True),
        source_root=source_root,
    )
    registry = AssetHandlerRegistry()
    register_built_in_handlers(registry)
    result = BuildRunner(registry, context).run_with_result()
    assert result.exit_code == 0 and result.fail_count == 0
    return deploy_root


def test_world_tagged_record_deploys_to_global_world(tmp_path):
    deploy_root = _deploy(tmp_path, ["world"])
    deployed = deploy_root / "global" / "world" / _REL
    assert deployed.is_file()
    assert deployed.read_bytes() == _PAYLOAD
    # No-`source` resolution: <deployroot>/global/world/<rel>
    assert (deploy_root / "global" / "world" / Path(_REL)).exists()
    # Not left in the category folder
    assert not (deploy_root / "global" / "misc" / "fixture.weather.json").exists()


def test_untagged_record_does_not_land_in_world(tmp_path):
    deploy_root = _deploy(tmp_path, [])
    assert not (deploy_root / "global" / "world" / _REL).exists()
