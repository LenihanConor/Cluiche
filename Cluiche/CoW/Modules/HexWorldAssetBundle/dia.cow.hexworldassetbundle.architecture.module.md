---
schema: dia.module.v1
module_id: cow.hexworldassetbundle
name: HexWorldAssetBundleModule
path: Cluiche/CoW/Modules/HexWorldAssetBundle
parent_module_id: cow.root
layer: cow
status: active
maturity: alpha
version: "1.0"
dependencies:
  required:
    - dia.core
    - dia.application
    - draoi.hexworldassetbundle
  forbidden: []
public_api:
  headers:
    - HexWorldAssetBundle/HexWorldAssetBundleModule.h
    - HexWorldAssetBundle/HexWorldAssetBundleApi.h
    - HexWorldAssetBundle/WorldAssetKinds.h
    - HexWorldAssetBundle/AssetLocator.h
    - HexWorldAssetBundle/LocatorBundleFileSource.h
    - HexWorldAssetBundle/SourceWriter.h
    - HexWorldAssetBundle/SaveCoordinator.h
    - HexWorldAssetBundle/SaveCommands.h
    - HexWorldAssetBundle/IWorldValidatedReceiver.h
    - HexWorldAssetBundle/ParticipantWiring.h
    - HexWorldAssetBundle/Pure/CatalogueFile.h
    - HexWorldAssetBundle/Pure/DiagameEditor.h
    - HexWorldAssetBundle/Testing/AssetLocatorFakes.h
  namespaces:
    - CoW::HexWorldAssetBundle::
  entry_points:
    - HexWorldAssetBundleModule (DIA_MODULE with phases Init, Update, Shutdown)
  commands:
    - cow.world.pack.save_as <weather|ecology|hydro> <id> [displayName] [overwrite]
    - cow.world.terrain.bake <id> [overwrite] (needs an ITerrainBaker; DoStart installs `WorldGenTerrainBaker` when WorldGenerationModule is active)
    - cow.world.startstate.save_as <id> [overwrite]
    - cow.world.bundle.save_as <id> [displayName] [overwrite]
    - cow.world.bundle.set_default <id>
    - cow.world.save.preview <what> <id> (read-only)
    - cow.world.bundle.describe [page] (read-only; BundleDescription pages of 16 override rows, 0-based; defaults come from the optional WorldBundleCommandSeams::defaultValues seam)
responsibilities:
  - WorldAssetKinds: single source of truth for asset types (kind, folder, extension, format id, owner)
  - AssetLocator: path resolution and containment validation; source-first fallback to world tree
  - LocatorBundleFileSource: adapter bridging AssetLocator to Draoi BundleFileSource interface
  - Module wiring: alias configuration, metrics registration, containment-rejection logging
  - Runtime catalogue tolerance: format-id typed records (cow.weather_params, cow.world_bundle, etc.) load without error
  - Consistency checking: catalogue records validated against kind table and deployed trees
  - Save orchestration: six command types (pack, terrain bake, startstate, bundle, set-default, preview) coordinate file writes and catalogue updates
  - Write coordination: SourceWriter, SafeSave (atomic temp-then-swap), and PackSaver handle per-asset writes; TerrainSaver, StartStateSaver, BundleSaver, DefaultWorldSetter are dedicated coordinators; WorldValidatedFlag tracks validation state
  - Catalogue records: format-id typed, persistent byte format with line-ending and final-newline memory; baked-world records carry terrain_hash
  - Save events: WorldAssetSaved event emitted per-write with asset id, kind, and outcome
  - Testing doubles: FakeAssetFileSystem for seam-based unit tests
  - Hooks for F6+ features: ITerrainBaker seam for terrain bake (F6 implements), SetTerrainBaker, NotifyTerrainEdited, SetWorldValidated methods
  - Participant wiring: ParticipantWiring registers configured participants (terrain, weather) from module providers (IWorldAssetParticipantProvider) into the Draoi registry; absent modules or kinds are not errors
  - IWorldValidatedReceiver: seam implemented by the module (SetWorldValidated); World Generation's cow.worldgen.validate {file} reports its result through it
non_responsibilities:
  - Module classes, DIA_MODULE, processing-unit affinity (kept in HexWorldAssetBundleModule only)
  - Catalogue edits; catalogue is read-only at runtime
  - Game-specific asset naming or game logic
---
# HexWorldAssetBundleModule

CoW module: application-layer bundle orchestrator and asset-file resolver. Bridges the Draoi HexWorldAssetBundle (spec, validation, participant registry) to the runtime. Specified in @docs/specs/applications/cow/systems/draoihexworldassetbundle/deploy-and-aliases.md.

## AssetLocator

Resolves asset file paths relative to `Global/` within two optional tree roots:
- **Source root** (dev launches only, set via `--dev-alias source=<path>`): checked first, fallback to world
- **World root** (deployed trees, alias `world` -> `./global/world`): fallback or only tree if no source

Methods:
- `Resolve(id: const Path&)` -> resolved absolute path or null
- `Exists(id: const Path&)` -> bool (checked via Resolve)
- `Read(id: const Path&)` -> file content or error
- `List(extension: StringCRC)` -> records by id, source-preferred shadowing, origin tagged per record
- `HasSource()` -> bool

Rejects paths containing `..`, drive letters, leading separators, or empty paths without opening files. Separators normalised. Single Info log if both trees hold the same relative path with different byte sizes (source copy is used).

## WorldAssetKinds

Compile-time `constexpr` array: single registry of asset types. Each row:
- **kind**: StringCRC identifier (e.g., `kWeatherParameters`)
- **folder**: path under `Global/` (e.g., `Weather/Packs`)
- **extension**: file suffix (e.g., `.weather.json`, `.schema.json`)
- **format_id**: catalogue type field (e.g., `cow.weather_params`)
- **owner**: enum Author (e.g., `Author::Game`, `Author::HandAuthoredTooling`)

Lookup by format_id and by (folder, extension) pair. Extensions with longer suffixes (e.g., `.weather.json` vs `.json`) resolved by longest-suffix match.

## LocatorBundleFileSource

Implements Draoi `IBundleFileSource` interface. Wraps `AssetLocator` to load bundle spec files (`.cowworld` and sidecar `.json` files) during game init. All paths passed relative to `Global/`; locator enforces containment and source/world fallback transparently.

## Deployment and Catalogue

Records written by game systems carry tag `world`, scope `global`, and `author: game` to deploy to `global/world/<folder>/<file>`. **Future catalogue `prune` operations must skip records with `author: game`** to preserve hand-authored sidecars and system defaults in deployed builds.

Records authored by tooling (e.g., `weather_parameters.schema.json`) carry `author: hand_authored_tooling` (or absent) and deploy to their category folder (e.g., `global/Weather/`).

## Save-as Side

Writes need a dev launch (the `source` alias). Without it every save command fails with "saving needs a dev launch (`dia launch`): the `source` alias is missing" and writes nothing. Called from CluicheEditor's HexWorldEditor only.

### Writers and formats

- **SourceWriter**: validates ids (`a-z 0-9 _`, 1 to 48 chars), builds `<source>/Global/<folder><id><ext>` from `WorldAssetKinds`, refuses an existing file without `overwrite` and any hand-authored catalogue record, creates folders, writes atomically through `Draoi/HexWorld/DraoiHexWorldSimRunner/AtomicWrite.h`.
- **Pure/CatalogueFile**: reads and writes `assets.catalogue.json` in the repository format (Python `indent=4, sort_keys=True, ensure_ascii=True`). It remembers the input's line ending and whether it ended in a newline, so rewriting an unchanged catalogue is byte-identical on any checkout; a new document is LF with a final newline. Upsert adds absent records, updates `author: game` records in place and never changes a record with no `author`.
- **Pure/DiagameEditor**: minimal text edit of `config.default_world` in `cow.diagame`, preserving every other byte and the line endings.

### Save classes

- **SaveCoordinator** (`SafeSave`, `SafeSaveProduced`, `SafeCatalogueEdit`, `PreflightSave`): asset file first, then the catalogue (fresh read, size/mtime check, one retry, then "the catalogue changed while saving"); a catalogue failure removes a newly created asset file.
- **PackSaver**: writes the participant's `Capture()` (envelope, `basedOn`, only values that differ from the sidecar defaults).
- **TerrainSaver** (+ `ITerrainBaker`, `TerrainState`): bakes through the World Generation seam to `Global/WorldGen/Baked/<id>.wld.json`; the record carries `validated: true` and `terrain_hash`.
- **StartStateSaver**, **BundleSaver** (refuses while any part has unsaved changes, naming it; an edited un-baked terrain is "bake first"), **DefaultWorldSetter** (refuses an unvalidated baked world), **WorldValidatedFlag** (`SetWorldValidated`), **SavePreview** (read-only; shares one refusal-text function per kind with the save).

### Catalogue record

`id` is `cow.<kind>_<asset id>` (one dot: Dia's `AssetRegistry::IsValidAssetId` allows one); `type` is the full format id; `author: game`; `tags: ["world"]`; `source_path` under `Global/`; optional `display_name`; bundle records carry `contains` references; baked-world records carry `validated` and a string `terrain_hash`. A future catalogue `prune` must skip `author: game` records.

### Events, hooks, observability

- Event `WorldAssetSaved{kind, id}` (via `ISaveEventSink`) once per successful save; `cow.world.status` shows the last saved id and enables the save actions when `source` exists.
- Terrain baker wiring: DoStart finds an active `WorldGenerationModule` (by module name, like participants) and owns a `WorldGenTerrainBaker` set as the bake target; absent module = Info log, target null, `terrain.bake` fails "World Generation is not available", module still starts. DoStop clears the target and releases the baker. The WorldGenerationModule must be active before this module starts (declare it as a dependency).
- Hooks for later features: `HexWorldAssetBundleModule::SetTerrainBaker`, `NotifyTerrainEdited`, `SetWorldValidated(relPath, ok)`.
- Channel `WAS`: Info per save, Warning on overwrite and stale pack, Error on refusals and write failures. `DIA_PROFILE_SCOPE` on the asset write and catalogue edit. Metrics `cow.worldbundle.saves_<kind>`, `save_refusals`, `catalogue_retries`, `save_ms`.

## Consumer adoption (participants)

The participants themselves live with their owning CoW modules, not here; this module only registers them through `ParticipantWiring`:
- **World Generation** (`Modules/WorldGen`): `TerrainParticipant` (kind `terrain`; Apply `{baked}` or `{preset, seed, size}`; Capture `baked|preset|edited|none`), `WorldGenTerrainBaker` (the `ITerrainBaker` seam), `WorldGenerationModule::GetWorldContentHash`, `ExportWorldFileToPath`, `ImportWorldFileFromPath`, `ImportWorldFileFromDocument`, `ValidateWorld` (`cow.worldgen.validate` with optional `file` and `root`), `SetWorldValidatedReceiver`. The module is an `IWorldAssetParticipantProvider`.
- **Weather** (`Modules/Weather`): `WeatherPackParticipant` (kind `weather`; lenient atomic pack Apply, diff-pack Capture, `WeatherStage::ApplyParameterPackNow`), a provider on `WeatherModule`.
