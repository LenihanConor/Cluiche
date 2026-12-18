"""Regenerate large_project from scratch, deterministically (no clock, no randomness).

    python make_large.py            # rewrite large_project/
    python make_large.py --measure  # print the CoW asset catalogue entry count and the target

The CoW catalogue (Cluiche/Assets/CoW/assets.catalogue.json) had 60 entries when measured; the large fixture
holds TARGET = 2 x that. Entry shapes mirror the real catalogue (types, scopes, tags, references).
"""
import json
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
COW_CATALOGUE = HERE.parents[3] / "Assets" / "CoW" / "assets.catalogue.json"
MEASURED = 60
TARGET = 2 * MEASURED
# Same mix as the CoW catalogue (45 json, 5 stage, 5 manifest, 2 world_bundle, 2 world, 1 ui), scaled x2.
TYPES = (["json"] * 45 + ["stage"] * 5 + ["manifest"] * 5 + ["cow.world_bundle"] * 2 + ["cow.world"] * 2 + ["ui"])
EXT = {"json": ".json", "stage": ".stage.json", "manifest": ".diaapp", "cow.world_bundle": ".bundle", "cow.world": ".world", "ui": ".html"}
TAGS = ["misc", "misc/ApplicationFlow", "world", "ui", "weather", "ecology"]


def entry(i):
    t = TYPES[i % len(TYPES)]
    scope = "global" if i % 3 else "stage"
    e = {
        "content_hash": 0,
        "id": f"{t.replace('.', '_')}.large_{i:04d}",
        "references": [],
        "scope": scope,
        "source_path": f"content/{t.replace('.', '_')}/large_{i:04d}{EXT[t]}",
        "stage_name": "" if scope == "global" else f"Stage{i % 5}",
        "status": "active",
        "tags": [TAGS[i % len(TAGS)]],
        "type": t,
    }
    if i % 5 == 0 and i + 1 < TARGET:
        e["references"].append({"target": f"{TYPES[(i + 1) % len(TYPES)].replace('.', '_')}.large_{i + 1:04d}", "type": "contains"})
    return e


def write(path, obj):
    path.write_text(json.dumps(obj, indent=4, sort_keys=True) + "\n", encoding="utf-8", newline="\n")


def main():
    if "--measure" in sys.argv:
        n = len(json.loads(COW_CATALOGUE.read_text(encoding="utf-8"))["assets"])
        print(f"CoW catalogue entries: {n}; large fixture target: {2 * n}")
        return
    d = HERE / "large_project"
    d.mkdir(exist_ok=True)
    (d / "large_project.cluicheproj").write_text(
        json.dumps({"version": 1, "name": "large_project", "game_roots": ["."]}, indent=4) + "\n", encoding="utf-8", newline="\n")
    write(d / "large_project.diagame", {
        "config": {"name": "large_project", "build": "dev-0.1", "asset_catalogue": "assets.catalogue.json",
                   "path_aliases": {"root": "."}},
        "imports": [{"path": "main.diaapp", "type": "manifest"}],
        "name": "large_project", "version": "0.1"})
    write(d / "main.diaapp", {"version": 3, "stages": [{"name": "Boot", "transitions": [], "auto_advance": False}]})
    write(d / "assets.catalogue.json", {"assets": [entry(i) for i in range(TARGET)]})


if __name__ == "__main__":
    main()
