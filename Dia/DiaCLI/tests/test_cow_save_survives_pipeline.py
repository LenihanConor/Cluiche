"""CoW save-as survives a pipeline run (HexWorldAssetBundle save-as AC 16, pipeline half).

Saves run in the C++ game, so they cannot be driven from Python. This test builds a catalogue shaped
exactly like the C++ writer's `author: game` records (see CatalogueFile::Upsert), puts a hand-authored
record beside them, runs the real BuildRunner on a scratch folder, and asserts that
  - every game record's file deploys to `global/world/<path below Global/>`,
  - the source catalogue file is byte-identical afterwards (the pipeline never prunes or rewrites it),
  - the manifest validator (`dia validate manifest`'s .diagame check) passes with no world-record warning.
The C++ half (two saves with a catalogue rewrite between) is TestSaveSurvivesCatalogueRewrite.
"""
from __future__ import annotations

import json
from pathlib import Path

from dia_cli.cli.cli_validate import _validate_diagame
from dia_cli.commands.asset.context import BuildContext
from dia_cli.commands.asset.handlers import register_built_in_handlers
from dia_cli.commands.asset.registry import AssetHandlerRegistry
from dia_cli.commands.asset.runner import BuildRunner
from dia_cli.utils.dia_output import OutputContext


def _game(rid: str, rtype: str, source_path: str, **extra) -> dict:
    rec = {
        "author": "game",
        "content_hash": 0,
        "id": rid,
        "references": [],
        "scope": "global",
        "source_path": source_path,
        "stage_name": "",
        "status": "active",
        "tags": ["world"],
        "type": rtype,
    }
    rec.update(extra)
    return rec


_FILES = {
    "Global/Weather/Packs/lush.weather.json": b'{"pack": "lush"}\n',
    "Global/Bundles/start.bundle.json": b'{"bundle": "start"}\n',
    "Global/Worlds/island.world.json": b'{"world": "island"}\n',
    "Global/Weather/Packs/hand.weather.json": b'{"pack": "hand"}\n',
}


def _records() -> list[dict]:
    return [
        _game("cow.weather_params_lush", "cow.weather_params", "Global/Weather/Packs/lush.weather.json"),
        _game("cow.bundle_start", "cow.bundle", "Global/Bundles/start.bundle.json",
              display_name="Start",
              references=[{"target": "cow.weather_params_lush", "type": "contains"}]),
        _game("cow.world_island", "cow.world", "Global/Worlds/island.world.json",
              display_name="Island", validated=True, terrain_hash="12345678901234567890"),
        # Hand-authored: no `author` key.
        {"id": "weather.hand", "type": "weather", "source_path": "Global/Weather/Packs/hand.weather.json",
         "content_hash": 0, "status": "active", "scope": "global", "stage_name": "",
         "tags": ["world"], "references": []},
    ]


def _scratch(tmp_path: Path) -> tuple[Path, Path, Path, dict]:
    source_root = tmp_path / "Assets" / "CoW"
    for rel, payload in _FILES.items():
        p = source_root / rel
        p.parent.mkdir(parents=True, exist_ok=True)
        p.write_bytes(payload)
    catalogue = {"assets": _records()}
    cat_path = source_root / "assets.catalogue.json"
    cat_path.write_bytes((json.dumps(catalogue, indent=4, sort_keys=True) + "\n").encode("utf-8"))
    diagame = source_root / "cow.diagame"
    diagame.write_text(json.dumps({
        "name": "CoW", "version": 1, "imports": [],
        "config": {"name": "CoW", "window": {"title": "CoW"}, "asset_catalogue": "assets.catalogue.json"},
    }), encoding="utf-8")
    return source_root, cat_path, diagame, catalogue


def _run_pipeline(tmp_path: Path, source_root: Path, catalogue: dict) -> Path:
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


def test_game_records_survive_pipeline(tmp_path):
    source_root, cat_path, diagame, catalogue = _scratch(tmp_path)
    before = cat_path.read_bytes()

    deploy_root = _run_pipeline(tmp_path, source_root, catalogue)

    for rec in catalogue["assets"]:
        rel = rec["source_path"][len("Global/"):]
        deployed = deploy_root / "global" / "world" / rel
        assert deployed.is_file(), rec["id"]
        assert deployed.read_bytes() == _FILES[rec["source_path"]], rec["id"]

    # The pipeline never prunes or rewrites the source catalogue.
    assert cat_path.read_bytes() == before
    reread = json.loads(cat_path.read_text(encoding="utf-8"))["assets"]
    assert sum(1 for r in reread if r.get("author") == "game") == 3
    assert {r["id"] for r in reread} == {r["id"] for r in catalogue["assets"]}
    by_id = {r["id"]: r for r in reread}
    assert by_id["cow.world_island"]["terrain_hash"] == "12345678901234567890"
    assert by_id["cow.world_island"]["validated"] is True
    assert by_id["cow.bundle_start"]["references"] == [{"target": "cow.weather_params_lush", "type": "contains"}]


def test_manifest_validates_with_game_records(tmp_path):
    source_root, cat_path, diagame, catalogue = _scratch(tmp_path)
    _run_pipeline(tmp_path, source_root, catalogue)
    errors, warnings = _validate_diagame(json.loads(diagame.read_text(encoding="utf-8")), diagame)
    assert errors == []
    assert not [w for w in warnings if "catalogue record" in w], warnings


def test_second_save_between_pipeline_runs_keeps_records(tmp_path):
    """Save A, pipeline, save B (a new game record appended), pipeline again: nothing lost."""
    source_root, cat_path, diagame, catalogue = _scratch(tmp_path)
    _run_pipeline(tmp_path, source_root, catalogue)

    extra_rel = "Global/Weather/Packs/dry.weather.json"
    (source_root / extra_rel).write_bytes(b'{"pack": "dry"}\n')
    on_disk = json.loads(cat_path.read_text(encoding="utf-8"))
    on_disk["assets"].append(_game("cow.weather_params_dry", "cow.weather_params", extra_rel))
    cat_path.write_bytes((json.dumps(on_disk, indent=4, sort_keys=True) + "\n").encode("utf-8"))

    deploy_root = _run_pipeline(tmp_path, source_root, json.loads(cat_path.read_text(encoding="utf-8")))
    ids = {r["id"] for r in json.loads(cat_path.read_text(encoding="utf-8"))["assets"]}
    assert {"cow.weather_params_lush", "cow.bundle_start", "cow.world_island",
            "weather.hand", "cow.weather_params_dry"} <= ids
    assert (deploy_root / "global" / "world" / "Weather" / "Packs" / "dry.weather.json").is_file()
    assert (deploy_root / "global" / "world" / "Weather" / "Packs" / "lush.weather.json").is_file()
