# CoW (Crucible of Wings)

Game built on Dia + Draoi + CluicheGameBaseline. Sibling application to CluicheTest/CluicheEditor — see [docs/specs/applications/cow/cow.md](../../docs/specs/applications/cow/cow.md).

One folder per system. Each system folder holds its module (wiring, commands, debug domain) and its plain code side by side, with test doubles in a `Testing/` subfolder. Includes are relative to this folder (`#include <World/Weather/WeatherModule.h>`).

| Folder | What lives there |
|---|---|
| `Shared/` | CoW-specific code reused by more than one CoW system (tier 3 of the four-tier model in the app spec): calendar, node kinds, step seed names, world-sim names, `Debug/` command helpers. Code used by one system stays in that system's folder. |
| `Game/` | Game shell: `FrontEnd`, `GameSpeed`, `Plumbing` (random streams, save/load). |
| `World/` | World-sim systems: `AssetBundle` (HexWorldAssetBundleModule), `WorldGen`, `Weather` (+ `Weather/Debug`), `WorldStep`, `History`. |
| `Testbeds/` | One folder per testbed stage: `WeatherTestbed` (module + its checks), `WorldGenTestbed`, `F2Harness`. `dia scaffold stage <Name> --app CoW` creates `Testbeds/<Name>/`. |
| `Debug/` | In-game debug tooling: `DebugSections`, `BusTools`. |
| `Editor/` | CoWEditor project. |
| `Tests/` | CoWTests (GoogleTest suite for this layer). |

Reusable gameplay libraries (hex world, terrain, weather, hydrology, asset bundle format) live in Draoi under `Draoi/HexWorld/`, not here.
