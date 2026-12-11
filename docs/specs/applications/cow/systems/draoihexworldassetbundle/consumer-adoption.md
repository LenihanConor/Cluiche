# Feature Spec: DraoiHexWorldAssetBundle Consumer Adoption

**Parent:** @docs/specs/applications/cow/systems/draoihexworldassetbundle/draoihexworldassetbundle.md
**Builds on:** @docs/specs/applications/cow/systems/draoihexworldassetbundle/world-assets-module-and-bundle-load.md (Feature 2, the `IWorldAssetParticipant` interface), @docs/specs/applications/cow/systems/draoihexworldassetbundle/save-as.md (Feature 3)
**Amended 2026-12-05 (naming pass + placement, user):** the participant contract (`IWorldAssetParticipant`), the participant registry and the shared contract test move to the Draoi library `DraoiHexWorldAssetBundle` (`Draoi/HexWorld/DraoiHexWorldAssetBundle/`, namespace `Draoi::HexWorld::AssetBundle`). The adapters stay with their owning CoW modules, and registering them is the CoW `HexWorldAssetBundleModule`'s job; the library does not name them. `WorldContentHash(Json)` moves to the Draoi library, which resolves Open item 2 (World Generation links the Draoi library, a build dependency Draoi packages already allow; confirm with the World Generation owner). Only placement changes.
**Amended 2026-11-18 (world-sim review, user decisions):** see "World-sim review amendment" below.

**Amended 2026-12-04 (tool tiers, PD-015):** testbeds load bundles (shared test worlds) and do not author; the EcologyTestbed authoring loop moves to CluicheEditor HexWorldEditor. Audit (amended 2026-12-04, audit): the world-assets status card is retired; any card reference here reads as the `world` section detail (CoWTestbedHost multi-panel-layout-v2.html).

**Gameplay Domains:**
 debug, simulation

## Summary

What World Generation, DraoiHexWorldWeather and DraoiHexWorldEcology must provide so DraoiHexWorldAssetBundle can load, apply and capture their assets, and what the other consumers (DraoiHexWorldEcologySuccession, WeatherTestbed, EcologyTestbed, FullWorldTestbed) need. It fixes one participant contract, replaces the thinner interface that DraoiHexWorldWeather and DraoiHexWorldEcology declared earlier, and records each consumer's adoption as a task in that consumer's own plan, built when its module comes into existence. It also ships a shared contract test that every participant must pass.

The consumer specs are amended in place with this feature (listed under Amendments).

## Problem

The bundle loader, saver and status card are only useful if the systems behind them behave the same way. Today the three participants are described three ways: DraoiHexWorldWeather and DraoiHexWorldEcology declare `Defaults()` by value, a void `Apply` and no readiness; DraoiHexWorldEcology puts two asset kinds on one class, which a single `Kind()` cannot express; World Generation declares no participant at all and has no hash for the start states that key to its worlds; and DraoiHexWorldEcology's "edited cells" is undefined, so a start state saved after loading another one could lose the first one's cells. These need one agreed answer before any module is built.

## Goals

1. **One contract.** A single `IWorldAssetParticipant` (Feature 2), implemented the same way by every system.
2. **No double initialisation.** Each system reads its parameters when it initialises, so a pack applied before terrain is the one it initialises with.
3. **Exact edit sets.** DraoiHexWorldEcology's start-state capture is cumulative, so saving always reproduces the whole edited world.
4. **Terrain that can be keyed.** World Generation provides a stable content hash and says whether its current world is baked, from a preset, or edited.
5. **Proven.** Every participant passes the same contract test.
6. **Timed with the systems.** Each adoption is a task in its consumer's plan; none blocks another.

## Non-Goals

- The DraoiHexWorldAssetBundle module, loader and saver (Features 2 to 4).
- The tuning content of any system (what the parameters mean).
- Species and biome record packs (Feature 1 decision: parameter files only).
- DraoiHexWorldEcologySuccession as a participant: its rules file is a defaults file only in v1.
- Migrating old file formats (none exist yet).

## Architecture

### The participant contract

`Draoi/HexWorld/DraoiHexWorldAssetBundle/IWorldAssetParticipant.h` (Draoi, namespace `Draoi::HexWorld::AssetBundle`; amended 2026-12-05, was CoW-Shared). It is the Feature 2 interface, restated here as the single definition. `EnvelopeSpec` comes from Dia (parent ODQ 4):

```cpp
struct ApplyReport { std::string message; /* set when Apply returns false */ };

class IWorldAssetParticipant {
public:
    virtual ~IWorldAssetParticipant() = default;
    virtual Dia::Core::StringCRC Kind() const = 0;                 // the registration key; CoW registers terrain | weather | ecology | ecology_start | hydro
    virtual bool                 HasDefaults() const = 0;          // true for weather and ecology
    virtual EnvelopeSpec         DefaultsSpec() const = 0;         // format id + current version of the defaults file
    virtual const Json::Value&   Defaults() const = 0;             // the loaded defaults file content
    virtual bool                 Apply(const Json::Value& resolved, ApplyReport&) = 0;
    virtual Json::Value          Capture() const = 0;
    virtual bool                 IsReady(uint32_t worldRevision) const = 0;
};
```

**Rules for every participant:**
1. **One class per kind.** A module owns one small adapter object per kind it provides (`WeatherPackParticipant`, `EcologyPackParticipant`, `EcologyStartStateParticipant`, `TerrainParticipant`) and exposes them by reference to the CoW `HexWorldAssetBundleModule`, which registers them with the library. A module does not inherit the interface itself, so a module with two kinds (DraoiHexWorldEcology) needs no workaround.
2. **Read at initialise.** `Apply` replaces the system's live parameters; the system's `Initialise` (run when `WorldGenerationComplete` arrives) uses those live parameters, never the file again. Hot reload of a defaults file refreshes `Defaults()` and re-applies the currently loaded pack on top.
3. **`Apply` is atomic.** It validates the whole resolved value, then swaps it in. On any problem it returns false with a message and changes nothing.
4. **Effective at the next band.** A live `Apply` after initialisation takes effect at the system's next band or week, the same as its own tuning commands.
5. **`Capture` mirrors `Apply`.** `Apply(x)` then `Capture()` gives `x` (within Feature 1's tolerance), in the shape of the defaults file.
6. **`IsReady` is cheap and monotonic.** It is true when the system has fully initialised for that world revision (including a spin-up), and stays true until a newer revision arrives.
7. **SimPU only.** All calls come from the DraoiHexWorldAssetBundle module on the simulation thread.

### World Generation: `TerrainParticipant` (kind `terrain`)

- `HasDefaults()` is false (`DefaultsSpec` and `Defaults` are unused).
- **`Apply(spec)`** takes the bundle's terrain object:
  - `{ "baked": path }`: read the file through the CoW module's `AssetLocator`, `ImportWorld`, accept it. Opening it **locks** the world (SD-S1-009). A parse or validation failure returns false.
  - `{ "preset": id, "seed", "size" }`: load the preset's `WorldShapeParams`, set the dimensions from `size`, and request a regeneration with that seed.
- **Import publishes `WorldGenerationComplete`.** An imported world now publishes the same message as a generated one (seed taken from the file's provenance, `retryAttempts` 0), so DraoiHexWorldEcology, DraoiHexWorldWeather and the others initialise from it. (World Generation's text already increments the world revision on import; the message was not stated.)
- **`Capture()`** returns the current terrain source: `{ "source": "baked", "id", "hash" }` for a baked or locked-imported world; `{ "source": "preset", "preset", "seed", "size" }` for a generated world whose parameters still equal the preset's; `{ "source": "edited" }` once sliders or placements have changed from either. Bundles save only the first two forms (Feature 3).
- **Content hash.** World Generation exposes `GetWorldContentHash()`: a 64-bit FNV-1a hash of the canonical JSON text of the world's `.wld.json` document (sorted keys, no whitespace), written as 16 lower-case hex digits. The function is `WorldContentHash(Json)` in the Draoi library `DraoiHexWorldAssetBundle`, shared by World Generation, the CoW module and the HexWorldEditor editor so all compute one value (amended 2026-10-20, HexWorldEditor Feature 3). It is what start states record (`world.hash`) and what bundle loading compares. It depends only on the world, not on the file's formatting or location.
- **Bake.** `ITerrainBaker::Bake(absolutePath)` calls `ExportWorld` for Feature 3; after a bake the world counts as baked with that id.
- **`IsReady(rev)`:** `GetWorldRevision() >= rev`.
- **Validate.** `cow.worldgen.validate <file>` reports its result to DraoiHexWorldAssetBundle (`HexWorldAssetBundleModule::SetWorldValidated(relPath, ok)`, by module reference), which updates the record's `validated` flag (Feature 3).

### DraoiHexWorldWeather: `WeatherPackParticipant` (kind `weather`)

- Defaults file `Global/Weather/weather_parameters.json`, format `cow.weather_params`.
- `Apply` validates against DraoiHexWorldWeather's own parameter rules (the 20 constants and their ranges) and swaps `mParams`; it takes effect on the next weekly step. `Capture()` returns `mParams` in the defaults file's shape.
- `IsReady(rev)` is true after `Initialise` **and spin-up** for revision `rev` (spin-up is the 52 steps that run once after `WorldGenerationComplete`).
- The five named presets stay DraoiHexWorldWeather Feature 6's question (packs or scenarios); DraoiHexWorldAssetBundle supports either.

### DraoiHexWorldEcology: two adapters

- **`EcologyPackParticipant` (kind `ecology`):** defaults `Global/Ecology/ecology_parameters.json`, format `cow.ecology_params`. The same rules as DraoiHexWorldWeather's. Species and biome records are **not** part of a pack; their tuning keeps `cow.ecology.tuning.save`.
- **`EcologyStartStateParticipant` (kind `ecology_start`):** no defaults file. `Apply(cells)` runs only after DraoiHexWorldEcology is ready for the current revision; it applies each edited cell through DraoiHexWorldEcology's own edit path (`set_field`, `set_species`, biome paint), so applying a start state and painting by hand are the same code. It returns false if DraoiHexWorldEcology is not ready or a cell or field name is unknown.
- **The edit set is cumulative.** DraoiHexWorldEcology keeps, per cell, the fields whose values differ from the freshly initialised state, including cells set by a loaded start state and any later painting. `Capture()` returns that whole sparse overlay, sorted by row then column, using DraoiHexWorldEcology's `set_field` names. A re-`Initialise` clears it. Saving a start state after loading another and painting three more cells therefore stores the union, never only the three.
- **Unsaved detection.** DraoiHexWorldAssetBundle compares `Capture()` with the loaded start state's cell set to decide whether there are unsaved cell edits (Feature 3's bundle rule).
- `IsReady(rev)` is true after `Initialise` for `rev`.

### DraoiHexWorldEcologySuccession (no participant)

`succession_rules.json` moves to `Global/Succession/` with the envelope `cow.succession_rules` and is a hand-authored defaults file in v1. DraoiHexWorldEcology reads it as it does today; DraoiHexWorldEcologySuccession owns its contents. DraoiHexWorldEcologySuccession gets no participant and no pack until a testbed asks for tunable rules.

### Testbeds

(amended 2026-12-04, PD-015) Testbeds load bundles, usually a shared test world from `Global/Worlds/`; they do not author content. Anything below that says a testbed saves, bakes or paints content now runs in CluicheEditor HexWorldEditor.

WeatherTestbed and EcologyTestbed are specced to read the session hint and `world_bundle` (amended 2026-10-19); neither reads them in code yet, and World Generation's hand-off rejects `world_bundle` until Feature 2 exists. What remains: WeatherTestbed's stage loads a terrain-only bundle without error when no ecology participant exists (Feature 2's missing-participant rule), its scenario files carry the envelope, and EcologyTestbed loads bundles and shows the world-assets status card (Feature 5, now the `world` section detail). The authoring loop is in CluicheEditor HexWorldEditor (amended 2026-12-04, PD-015). FullWorldTestbed consumes everything above and is amended only where it names commands.

### The shared contract test

`Draoi/HexWorld/DraoiHexWorldAssetBundle/Testing/ParticipantContractTests.h` is a GoogleTest fixture parameterised by a factory that builds a participant with a small fixture world. Every adapter passes the same cases:
- `Apply(Defaults())` changes nothing observable.
- `Apply(x)` then `Capture()` equals `x`.
- A bad value makes `Apply` return false with a message and leaves `Capture()` unchanged.
- `IsReady(rev)` is false before initialisation for `rev`, true after, and stays true.
- A second `Apply` replaces the first completely.
- (Terrain) `Capture()` reports `baked`, `preset` or `edited` correctly after import, generate and slider change, and `GetWorldContentHash()` is identical for the same world exported twice and different after a one-cell change.
- (Ecology start state) apply, paint, `Capture()` returns the union; re-initialise clears it.

## Acceptance Criteria

1. `IWorldAssetParticipant` exists once, in the Draoi library `DraoiHexWorldAssetBundle`, with the members above; DraoiHexWorldWeather's and DraoiHexWorldEcology's earlier declarations are replaced and no module inherits the interface directly.
2. Each of World Generation, DraoiHexWorldWeather and DraoiHexWorldEcology provides its adapter objects, and DraoiHexWorldEcology provides two with distinct kinds.
3. Each participant passes the shared contract test with its own factory.
4. A pack applied before terrain is the one DraoiHexWorldWeather and DraoiHexWorldEcology initialise with; neither re-reads its defaults file at initialise.
5. `Apply` is atomic and returns false with a message on an invalid value for all four parameter and cell participants.
6. World Generation's import publishes `WorldGenerationComplete`, and DraoiHexWorldEcology and DraoiHexWorldWeather initialise from an imported world exactly as from a generated one.
7. World Generation reports the terrain source as `baked`, `preset` or `edited` correctly, locks an imported world, and exposes `GetWorldContentHash()` with the stability properties above.
8. `cow.worldgen.validate` updates the world record's `validated` flag through DraoiHexWorldAssetBundle.
9. DraoiHexWorldEcology's edit set is cumulative: loading a start state then painting returns the union; a re-initialise clears it; `Capture()` is sorted and uses `set_field` names.
10. `EcologyStartStateParticipant::Apply` refuses before readiness and on unknown names, changing nothing.
11. `IsReady` for DraoiHexWorldWeather includes the spin-up, and for DraoiHexWorldEcology includes `Initialise`.
12. The consumer specs carry the amendments listed below.

**Amended 2026-12-07 (build of the terrain and weather halves, user):**
- The weather parameter format id is `draoi.weather_params` (the shipped sidecar's `for`; `ApplyPack` requires a pack's `format` to equal it). Read every `cow.weather_params` above as `draoi.weather_params`.
- Weather packs are cumulative: a later `Apply` overrides only the keys it names (`ApplyPack` semantics), and an envelope-only pack changes nothing. This takes precedence over the contract-test line "a second `Apply` replaces the first completely" for weather, whose test values set the same key.
- `IWorldAssetParticipant` has no `HasDefaults`/`DefaultsSpec`/`Defaults` (parameter kinds use the sidecar); it has `Kind`, `PackFormat`, `Apply`, `Capture`, `IsReady`.
- The loader hands the terrain participant the baked world document, not a path; `TerrainParticipant::Apply` accepts `{baked: path}`, `{preset, seed, size}` or a world document. `baked` plus any other key is refused. A document import has an empty baked `id` in `Capture()`.
- Weather `IsReady(rev)` is true only for the exact spun-up revision; terrain `IsReady(rev)` is `>=`.

## Amendments (applied with this spec)

- **World Generation** (`worldgenerationpipeline.md`): the terrain participant, import publishes `WorldGenerationComplete`, `GetWorldContentHash()`, terrain source states, validate hook, Bake interface.
- **DraoiHexWorldWeather** (`draoihexworldweather.md`): `WeatherPackParticipant` replaces the inherited declaration; read-at-initialise; `IsReady` includes spin-up.
- **DraoiHexWorldEcology** (`draoihexworldecology.md`): two adapters replace the inherited declaration; cumulative edit set; read-at-initialise; species and biome tuning stays `tuning.save`.
- **DraoiHexWorldEcologySuccession** (`draoihexworldecologysuccession.md`): the rules file moves to `Global/Succession/` with its envelope; no participant in v1.
- **WeatherTestbed, EcologyTestbed, FullWorldTestbed:** no further change beyond what their 2026-10-19 and 2026-10-20 amendments state.

## World Generation seams moved here (2026-11-16)

Two World Generation seams were specced in `consumer-amendments.md` (amendments 4 and 5) and **moved into this feature** on 2026-11-16, because nothing calls them until DraoiHexWorldAssetBundle exists and building an interface ahead of its consumer is what caused the drift the World Generation amendments were cleaning up. They are built as the first tasks of this feature's plan, before the terrain participant. Both add seams **beside** the built name-only surface, which stays unchanged (three specs and a shipped test suite depend on it).

**A. A path-accepting export/import seam** (serves `ITerrainBaker::Bake(absolutePath)` and `Apply({"baked": path})`).

- DraoiHexWorldEcology. A path-accepting export writes a byte-identical `.wld.json` to an arbitrary absolute path, outside `out_worlds_dir`.
- A2. A path-accepting import reads such a file and behaves exactly as the name-based import (same locked state, same `WorldGenerationComplete`).
- DraoiHexWorldEcologySuccession. The name-only surface is unchanged: `cow.worldgen.export {name}` still refuses path separators.
- DraoiHexWorldWeather. Path traversal outside the caller-supplied root is refused and logged.

**B. `cow.worldgen.validate {file}`** (serves DraoiHexWorldAssetBundle Features 3 and 6, HexWorldEditor Feature 4, FullWorldTestbed Author mode's "run Validate in game" lock).

- B1. It loads a `.wld.json`, runs the guarantee validators against it and reports the result **without** changing the loaded world or its revision.
- B2. With no argument it behaves exactly as today (current world only; `WorldGenSession::Validate` refuses with "no world generated yet" when none exists).
- B3. The reply carries the validated file's path relative to its root, so `SetWorldValidated(relPath, ok)` can key a catalogue record.
- B4. A missing, malformed or dimension-invalid file is a clean failure reply, not a crash or a world change.

Code facts for the build: the no-arg validate is registered with `nullptr, 0` params in `WorldGenerationModule.cpp` (~`:608` before the 2026-11-16 edits).

**Open items for this feature's plan** (carried from World Generation amendment 6, AC 26):

1. **`GetWorldContentHash()`** is specified above as FNV-1a 64 over canonical export text. The only hashes in code today are the per-layer debug `LayerHash` and test-only helpers; neither is a document hash and neither is stable across formatting. It must be built, not assumed.
2. **Where `WorldContentHash(Json)` lives.** This spec placed it in `CoWWorldAssetsCore` (dropped 2026-12-05), which would have made World Generation link a CoW asset library, a build dependency World Generation's spec never agreed to. Amended 2026-12-05: it lives in the Draoi library `DraoiHexWorldAssetBundle`. Decide at the start of this feature: World Generation links that library, or World Generation owns its own copy and the two are pinned equal by a test.

## Test Strategy

- **GoogleTests:** the shared contract suite run once per participant (terrain, weather, ecology, ecology start) with fixture worlds at Small size; World Generation's content-hash tests; DraoiHexWorldEcology's edit-set tests (load, paint, union, reinitialise); the import-publishes-completion test (DraoiHexWorldEcology and DraoiHexWorldWeather fakes initialise on it); the validate-hook test.
- **Integration (after the modules exist):** load the same bundle twice at Small and Large and compare the DraoiHexWorldEcology state hash after the start state (FullWorldTestbed's R-checks); a pack applied before terrain produces one initialisation per system (count `Initialise` calls).
- No UI tests here.

## Binding Decisions

| Source | Decision | How this feature complies |
|---|---|---|
| PD-011 to PD-014, `draoi.md` | Draoi libraries are plain; wiring stays in the application | The interface, registry and contract test are in the Draoi library; each adapter sits with its CoW module; the CoW module registers them (amended 2026-12-05, was AD-002 CoW-Shared) |
| No singletons without sign-off | Use module references | DraoiHexWorldAssetBundle gets adapters by reference; World Generation reaches DraoiHexWorldAssetBundle by module reference for validate |
| Game logic on SimPU | Participants on SimPU | Rule 7 |
| Parent version table / Feature 1 | Load and warn; packs are parameter files only | DraoiHexWorldEcology's species and biome tuning stays out of packs |
| SD-S1-009 | Imported worlds open locked | The terrain adapter locks on import |
| SD-S1-011 | Presets are authored assets | Presets load through the locator |
| CH-FullWorldTestbed-02 / CH-FullWorldTestbed-04 | Saves are self-contained; a hash mismatch refuses the start state | The content hash is the value compared |

No conflicts.

## Dependencies

| Dependency | Use | Status |
|---|---|---|
| Features 1 to 4 | Contract, loader, saver, locator | Approved |
| World Generation Feature 4 (JSON export/import) and preset support | Import, presets | Built. The path-accepting export/import and the content hash are not; they are built first in this feature (see World Generation seams moved here) |
| DraoiHexWorldWeather Feature 3 (WeatherModule) | The weather adapter | Specced, not built |
| DraoiHexWorldEcology Features 2 and 7 (cell state, EcologyModule) | The ecology adapters and edit set | Specced, not built |
| DraoiHexWorldEcologySuccession Feature 1 | Creates the rules file at its new path | Specced, not built |

## Resolved Decisions

1. **Adapter objects, not inheritance** (2026-10-20). A module with two kinds cannot implement one `Kind()`; one adapter per kind also keeps each kind's tests separate.
2. **The edit set is cumulative** (2026-10-20), so a start state saved after loading another keeps the first one's cells. The alternative (edits since load) would silently lose them.
3. **Import publishes `WorldGenerationComplete`** (2026-10-20), so everything that initialises on it works for imported worlds without a second code path.
4. **The content hash is FNV-1a 64 over canonical export text** (2026-10-20): stable across machines, independent of file formatting, and cheap enough to compute at bake and at load.
5. **DraoiHexWorldEcologySuccession has no participant in v1** (2026-10-20); its rules file is a defaults file, not a tuning surface.

## Open Design Questions

_None remaining._

## World-sim review amendment (2026-11-18)

**Each item supersedes any contradicting text in this spec.** System list: @docs/specs/applications/cow/systems/draoihexworldassetbundle/draoihexworldassetbundle.md.

| # | Item | Supersedes |
|---|---|---|
| 1 | **`HydrologyPackParticipant` (kind `hydro`)** is added. It binds DraoiHexWorldHydrology's `ParameterFile`: `Apply(pack)` calls `ApplyPack` through DraoiHexWorldHydrology's mutation queue (effective at the next `Capture`); `Capture()` returns `ToJson(Diff)`; `IsReady(rev)` is true after DraoiHexWorldHydrology's `InitialiseSim` and spin-up for `rev`. Sidecar `Global/Hydrology/hydro_parameters.schema.json` (format `cow.hydro_params`); packs `Global/Hydrology/Packs/<id>.hydro.json` | New. Fills the gap behind DraoiHexWorldHydrology's reference to "DraoiHexWorldAssetBundle hydrology packs" |
| 2 | `WeatherPackParticipant` and `EcologyPackParticipant` lose their defaults file (`weather_parameters.json`, `ecology_parameters.json`). `Apply` uses `ApplyPack` (lenient, atomic) instead of "DraoiHexWorldWeather's own parameter rules ... swaps `mParams`"; `Capture()` returns `ToJson(Diff)` instead of "`mParams` in the defaults file's shape" | "DraoiHexWorldWeather: `WeatherPackParticipant`" bullets 1-2; "DraoiHexWorldEcology: two adapters" first bullet |
| 3 | `BuildPack` for parameter-file kinds writes `ParameterFile::ToJson(Diff)` (envelope plus the values that differ from their defaults, maps nested) | `BuildPack` key order `format`, `version`, `base`, `displayName`, `overrides` and "overrides sorted by dotted path" (for parameter-file kinds) |

## Status

`Done` (2026-12-08) for the scoped participants. Approved 2026-10-20. Plan: consumer-adoption.plan.md (terrain and weather adoption Done 2026-12-07; all 20 rows Done). Ecology and hydrology adoption (AC 9, 10, and their parts of AC 2-6, 11) are rows in those systems' plans.

Amended 2026-11-18 (world-sim review decisions). Amended 2026-12-05 (placement, user).
