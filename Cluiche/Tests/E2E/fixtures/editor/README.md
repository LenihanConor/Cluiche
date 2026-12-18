# Editor journey fixtures

Three checked-in editor projects (each a `.cluicheproj` + `.diagame` + content). Journeys never open these
directly: `editor_fixtures.prepare_fixture(name, run_dir)` copies one into the run folder first.

| Fixture | Content |
|---|---|
| `empty_project` | No assets, one boot stage |
| `small_project` | 10 catalogue entries (incl. one entity template and one scene), 2 stages (alpha has a scene with one entity) |
| `large_project` | 120 catalogue entries (generated) |

## Large fixture size

Measured 2026-12-15: `Cluiche/Assets/CoW/assets.catalogue.json` holds **60** entries (45 json, 5 stage, 5 manifest,
2 cow.world_bundle, 2 cow.world, 1 ui). `large_project` is 2x that: **120** entries with the same type mix.

Regenerate with `python make_large.py` (deterministic). `python make_large.py --measure` re-prints the CoW count.
