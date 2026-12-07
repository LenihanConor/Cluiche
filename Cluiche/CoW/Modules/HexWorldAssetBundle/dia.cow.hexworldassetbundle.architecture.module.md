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
    - HexWorldAssetBundle/Save/SourceWriter.h
    - HexWorldAssetBundle/Save/FileFormats.h
    - HexWorldAssetBundle/Save/SaveCoordinator.h
    - HexWorldAssetBundle/Save/SaveCommands.h
    - HexWorldAssetBundle/Testing/FakeAssetFileSystem.h
  namespaces:
    - CoW::HexWorldAssetBundle::
    - CoW::HexWorldAssetBundle::Save::
  entry_points:
    - HexWorldAssetBundleModule (DIA_MODULE with phases Init, Update, Shutdown)
  commands:
    - cow.world.pack.save_as (SaveAsCommand)
    - terrain.bake (TerrainBakeCommand, requires ITerrainBaker impl)
    - startstate.save_as (StartStateSaveCommand)
    - bundle.save_as (BundleSaveCommand)
    - bundle.set_default (SetDefaultWorldCommand)
    - save.preview (SavePreviewCommand)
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

### File Writers and Formats

**SourceWriter**: atomic write to source tree; temp file + swap pattern for safety.

**FileFormats** (Pure, no I/O):
- `Pure::CatalogueFile`: parses/formats catalogue.csv; preserves line ending and final newline from input (or defaults to CRLF+newline).
- `Pure::DiagameEditor`: reads/writes `.diagame` JSON; called by pack-save and bundle-save commands.

### Save Coordinators

- **SaveCoordinator**: top-level orchestrator; routes pack-save, terrain-bake, startstate-save, bundle-save, set-default, preview commands to dedicated coordinators.
- **PackSaver**: writes individual weather, schema, and parameter files; calls SourceWriter per file.
- **TerrainSaver**: terrain bake output (height + biome + region cell fields); requires ITerrainBaker impl (injected by F6).
- **StartStateSaver**: entity snapshot + initial state; source-write pattern.
- **BundleSaver**: `.cowworld` and sidecar `.json` write; calls DiagameEditor and SourceWriter.
- **DefaultWorldSetter**: updates `.diastage` world_id field; calls DiagameEditor.
- **WorldValidatedFlag**: boolean state tracking validation; persisted in catalogue record.
- **SavePreview**: audit-only; validates without writing; returns diff summary.

### Catalogue Record Format

Records created by save commands use:
- **id**: `cow.<kind>_<asset_id>` (one dot separator)
- **type**: format_id from WorldAssetKinds (e.g., `cow.weather_params`, `cow.world_bundle`)
- **display_name**: human-readable label
- **terrain_hash**: CRC32 of baked terrain cell data (baked-world records only)
- **validated**: boolean flag; persisted across saves

### Commands

1. **cow.world.pack.save_as**: writes weather params + schemas to source; validates against sidecar ranges.
2. **terrain.bake**: invokes ITerrainBaker to generate cell fields; writes to source (F6 implements seam).
3. **startstate.save_as**: captures entity state; writes entity JSON to source.
4. **bundle.save_as**: writes `.cowworld` spec + sidecar; updates catalogue with terrain_hash and validated flag.
5. **bundle.set_default**: updates `.diastage` world_id; rewrites DiagameEditor record.
6. **save.preview**: diff-audit without writes; returns rejection reasons if validation fails.

### Events and Hooks

- **WorldAssetSaved**: emitted per-write with asset_id, kind, outcome (success/validation_failed/io_error).
- **SetTerrainBaker(impl)**: inject F6 terrain-bake implementation.
- **NotifyTerrainEdited()**: signal that terrain was modified; clears cached terrain_hash.
- **SetWorldValidated(id, flag)**: mark world record as validated or invalid.

### Observability

**Metrics:**
- `saves_per_kind`: count by asset kind
- `save_refusals`: validation rejections or I/O failures
- `catalogue_retries`: catalogue parse/write retries on conflict
- `save_ms`: per-command duration

**Info Logs:** save command dispatch, terrain hash computed, catalogue record written.

**Warning Logs:** validation failure reason, catalogue conflict, I/O error retry, terrain baker not set.
