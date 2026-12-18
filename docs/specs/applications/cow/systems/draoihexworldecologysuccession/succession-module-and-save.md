# Feature Spec: DraoiHexWorldEcologySuccession SuccessionModule & Save

**Parent:** @docs/specs/applications/cow/systems/draoihexworldecologysuccession/draoihexworldecologysuccession.md (Feature 4)
**Status:** Approved (2026-12-18, user, batch approval U12)
**Design source:** GDD `Output Docs/GDD/08_SystemsDeepDive/A3_BiomeSuccession/`: `A3_TechnicalSpec.md` (the `BiomeTransitionComplete(cell, from_biome, to_biome, nexus_node, hearth_site)` payload, event table), `A3_EdgeCaseMatrix.md` (Nexus and Hearth transitions, 1.2 duplicates), `A3_PrototypeTestbed.md` (long-run proof). The GDD owns design intent (AD-003). Audit rows S1 to S16 and A15 of `docs/specs/applications/cow/systems/draoihexworldecology/ecology-readiness-audit.md` override the system spec where they differ.
**Depends on:**
- DraoiHexWorldEcologySuccession Features 1 to 3 (`SuccessionData`, `LoadSuccessionData`, `SuccessionSimulation` with `Resolve`, `OnYear`, `OnSeason`, `GetRecoveryMultiplier`, `SetAcceleration`, `GetView`, `RestoreState`, `RegisterCellFields`, `SuccessionFields`, `SuccessionOutput` records).
- DraoiHexWorldEcology Feature 5 (`ISuccessionResolver`, `TriggerList`, `SuccessionOutput`, `ApplyBiomeTransition`), Feature 7 (`EcologyModule` and its add-on hooks `RegisterSuccessionResolver`, `RegisterBandOutputSink` / `IEcologyBandOutputSink`, `RegisterCaptureHook` / `IEcologyCaptureHook`, `RegisterRecordsReloadHook` / `IEcologyRecordsReloadHook`, `QueueRecordsReload`, `GetSiteKinds`; `EcologyAddOnHooks.h`), Feature 8 (`cow.ecology` participant, `IEcologySaveSection`, `RegisterSaveSection`, `StateReplaceCount`). The names are fixed by those specs and used here exactly; a rename in one is a rename in the other.
- Built: `WeatherStage::QueueBiomeChange` (`Cluiche/CoW/World/Weather/WeatherStage.h`), `HydrologyStage::QueueBiomeChange` (`Cluiche/CoW/World/Hydrology/HydrologyStage.h`), `WorldSimSaveCodec` (`Cluiche/CoW/World/WorldStep/WorldSimSaveCodec.h`), `HexWorldSaveCodec` (`Draoi/HexWorld/DraoiHexWorld/HexWorldSaveCodec.h`), `WorldSimNames.h` (`kSuccession` is already a valid system token), `HoldGenerationToken.h`, `MessageBusHostModule`.

## Summary

Feature 4 is the CoW half of Succession: the `SuccessionModule` that owns the pure `SuccessionSimulation`, plugs it into `EcologyModule`, publishes what it decides, and saves its state.

- **Module.** A SimModule on SimPU. It loads `succession_data.json` and the `succession_parameters` sidecar, owns `SuccessionSimulation`, registers a thin resolver adapter with `EcologyModule::RegisterSuccessionResolver` through `ModuleRef`, and so adds the `succession` cell-field context to ecology's composite (U1, S15). It also registers itself as ecology's band-output sink, capture hook and records-reload hook.
- **Messages.** `SuccessionMessages.h` holds the two hand-written POD messages `BiomeTransitionComplete` and `BiomeRecoveryProgressed`. They are published once per record at the end of the ecology band from `SuccessionOutput`, by the module's band-output sink.
- **Subscribers (A15).** Weather and Hydrology each subscribe to `BiomeTransitionComplete` and call their own `QueueBiomeChange`. This is what makes Weather read the new biome next week and Hydrology count `exposedWeeks` on a new lake. Both edits are **CoW-side only**; no Draoi header changes.
- **Save.** Succession has no stage and no participant. Its per-cell state is extra records inside ecology's `cow.ecology` participant, through the hook Ecology Feature 8 defines (S5).
- **Biome re-supply after a load (A15).** After a restore it reconciles ecology's biome with Weather's and Hydrology's and queues the differences.
- **Health.** Failing on data faults (S10).

The module has no commands, layers, history events, metrics or card (Feature 5). It does keep the seams Feature 5 plugs into: a committed copy of the state and a list of band-output observers (`ISuccessionOutputObserver`, Succession's own; ecology's hook is the single `IEcologyBandOutputSink` this module implements).

## Goals

1. `SuccessionModule` is a SimModule on SimPU. No singletons, no service locators. Collaborators come by `ModuleRef` (PD-002).
2. The resolver is registered with ecology before ecology loads its rules, or the rules are reloaded once when it registers late. Either way, rules that read `succession.*` end up enabled and no rule fires before that.
3. Every transition decided inside an ecology band reaches Weather and Hydrology without waiting a frame for the decision itself: the biome changes at step 10; the message is published once at band end; the two subscribers latch the change at their next `Capture`.
4. `SuccessionSimulation` is only ever mutated inside the ecology step or inside ecology's capture hook (DFS-002). Debug readers and save read a committed copy.
5. Succession state is saved inside `cow.ecology`, atomically with ecology. Save, continue, load, continue is bit-identical.
6. A data fault fails loudly (Failing, cause code, Error naming file and key). There is no silent fallback.

## Non-Goals

- Rule schema, rule evaluation, counters, triggers, `ApplyBiomeTransition`, rule-file loading and validation: Ecology Features 1 and 5.
- The resolver itself, legacy, markers, ticks and recovery: Succession Features 2 and 3. `SuccessionData` content and validation: Feature 1.
- `EcologySuccessionTriggered` (every trigger, accepted or not): published by `EcologyModule`.
- Commands, layers, detail rows, history events, metrics, card: Feature 5.
- A `cow.succession` save participant or format id. Rejected (S5).
- New Draoi or Dia files. The Weather and Hydrology edits are in `Cluiche/CoW/`.
- D4 event display, C3, B1 and B2 consumers.

## Design

### Placement

Namespace `CoW::Ecology` (messages in `CoW`, like `WeatherMessages.h`). All new files are under `Cluiche/CoW/World/Ecology/Succession/` (the folder does not exist yet). Tests are in `Cluiche/CoW/Tests/EcologySuccession/` (the same one-folder-per-system convention as `Tests/Hydrology/`).

| File | Role |
|---|---|
| `SuccessionModule.h/.cpp` | The SimModule. Owns `SuccessionSimulation`, the data, the committed view, the latch queue, health |
| `SuccessionResolverAdapter.h/.cpp` | `ISuccessionResolver` registered with ecology. Wraps the sim; merges latched forced triggers and applies latched edits |
| `SuccessionMessages.h` | `BiomeTransitionComplete`, `BiomeRecoveryProgressed` (hand-written POD) |
| `SuccessionOutputSink.h/.cpp` | Implements `IEcologyBandOutputSink`: receives each band's `SuccessionOutput` from `EcologyModule`; copies the committed view; broadcasts messages; calls observers |
| `SuccessionCommittedView.h/.cpp` | Committed copy of `SuccessionFields` plus the last band's output, read by layers, details and save |
| `SuccessionSiteLookup.h/.cpp` | Builds `SuccessionSites` (per-cell nexus and hearth flags) from the world's sites (audit R10) |
| `SuccessionBiomeResupply.h/.cpp` | After a restore, reconciles ecology's committed biome with Weather's and Hydrology's |
| `SuccessionSaveRecords.h/.cpp` | Record encode, validate, decode; implements `IEcologySaveSection` (id `succession`) |
| `SuccessionLatch.h` | Latched entry kinds: forced trigger, acceleration edit, data reload |
| `SuccessionCause.h` | Health cause codes |

### Manifest

Stage-scoped like `WeatherModule` and `HydrologyModule`: the hosting stage manifest (EcologyTestbed, FullWorldTestbed; neither is specced here) declares the instance **after** `EcologyModule`. There is **no entry in `cow_main.diaapp`**: that file only lists asset-bundle participants, and Succession has none (S5).

```json
{ "instance_id": "SuccessionModule", "type_id": "SuccessionModule",
  "stages": ["EcologyTestbed"],
  "dependencies": ["MessageBusHostModule", "WorldGenerationModule", "EcologyModule"],
  "soft_dependencies": ["SimQueryHostModule", "CellHistoryModule", "CellLayersModule"],
  "config": { "data": "Global/Ecology/Succession/succession_data.json",
              "parameters": "Global/Ecology/Succession/succession_parameters.schema.json" } }
```

(The stage name is illustrative. The soft dependencies are Feature 5's.) Without `EcologyModule` the module cannot register and the manifest is rejected: Succession has no meaning alone. The soft dependency in the system spec is the other direction (ecology without Succession).

### Lifecycle and order

`DoStart`:
1. Resolve `EcologyModule`, `MessageBusHostModule`, `WorldGenerationModule` through `ModuleRef`.
2. Take a `HoldGeneration` token so the first world is not announced before this module listens and has registered.
3. Load the data (next section). A fault goes Failing (`kDataLoadFailed`) and **skips registration**; the module still starts, ecology runs without a resolver, and it disables the `succession.*` rules with its own Warnings (U1).
4. Build `SuccessionSimulation` and the adapter; call `EcologyModule::RegisterSuccessionResolver(&adapter)`. This is what adds the `succession` context to ecology's composite (ecology calls the adapter's `RegisterCellFields`, which calls `SuccessionSimulation::RegisterCellFields`, S15).
5. Register the hooks, all on `EcologyModule`: `RegisterBandOutputSink(&sink)`, `RegisterCaptureHook(this)` (`IEcologyCaptureHook::OnEcologyCapture`), `RegisterRecordsReloadHook(this)` (`IEcologyRecordsReloadHook::QueueDataReload`), `RegisterSaveSection(&saveRecords)` (`IEcologySaveSection`); the bus subscription for `WorldGenerationComplete`/`Failed`; and register the two message types on the bus.
6. Nothing else is needed for the rules: `RegisterSuccessionResolver` makes ecology queue its own one-time rules re-validation when a world was already ingested, so rules naming `succession.*` become enabled at ecology's next `Capture`. Nothing fires before that. (This module never calls `QueueRecordsReload` for it.)
7. Release the hold.

`DoStop`: unregister the resolver (`RegisterSuccessionResolver(nullptr)`, which drops the slot from the composite and disables its rules), `UnregisterBandOutputSink`, `UnregisterCaptureHook`, `UnregisterRecordsReloadHook` and `UnregisterSaveSection("succession")`; destroy the sim and clear the latch queue; unsubscribe. Enter, exit, enter leaves nothing behind.

**World regeneration.** On `WorldGenerationComplete{revision}` the module builds `SuccessionSites` (below) and calls `SuccessionSimulation::Initialise(cellCount, data, params, biomes, worldSeed, &sites)` and clears the committed view, the latch queue and the observers' state. The handler runs on SimPU in the same bus delivery as ecology's handler, in either order, and ecology cannot `Capture` for the new revision until its own spin-up is promoted at a later `Capture`, so the resolver is always initialised for the revision before the first step. If `Resolve` is ever called on an uninitialised resolver, the adapter returns without effect, logs one Error and goes Failing (`kNotInitialised`). `WorldGenerationFailed` clears the state and reports Degraded (`kNoWorld`) until the next success.

### Data

The module owns loading; Feature 1 owns the schema and validators.

- `Cluiche/Assets/CoW/Global/Ecology/Succession/succession_data.json` (envelope `cow.succession_data`): staging and legacy tables, loaded as raw `Json::Value` through Feature 1's validator, like `BiomeRegistry`.
- `Cluiche/Assets/CoW/Global/Ecology/Succession/succession_parameters.schema.json` (format `draoi.succession_params`): scalars, bound once at init through `ParamBinding` into `SuccessionData`.
- Biome ids resolve against the `BiomeRegistry`. An unknown biome or field, a schema fault, a missing file or a sidecar constraint violation is Failing with an Error naming the file and dotted key. There is no fallback to defaults.
- `QueueDataReload()` (the `IEcologyRecordsReloadHook` implementation) latches a re-read of both files, applied inside `OnEcologyCapture` at the next ecology `Capture`. Ecology's `records {action: reload}` (Ecology Feature 9) reaches it through `EcologyModule::QueueRecordsReload()`, which calls every registered reload hook. A failing reload keeps the previous data, logs an Error and stays Failing until a good reload.

### The resolver adapter

`SuccessionResolverAdapter : Draoi::HexWorld::Ecology::ISuccessionResolver` is the object ecology holds. It delegates `Resolve`, `OnYear`, `OnSeason` and `GetRecoveryMultiplier` to `SuccessionSimulation` and adds three things that belong to CoW and not the pure package:

- **Latched edits.** Feature 5's forced transitions and hand-set accelerations arrive as entries in a bounded queue (128, one Warning and Degraded `kQueueFull` when full). They are drained **inside ecology's capture hook** (`IEcologyCaptureHook::OnEcologyCapture`, on SimPU, after ecology's queued entries apply and before the step latches). Acceleration edits go straight to `SuccessionSimulation::SetAcceleration`. Forced triggers are held in a latched list.
- **Forced triggers.** At `Resolve`, the adapter merges the latched forced triggers (rule id `forced`, source `FORCED`) into the incoming `TriggerList`, keeping cell-index order, then calls the sim. Staging is still checked by the sim. A forced trigger lives until the next `Resolve` and is then consumed whether it was accepted or rejected.
- **No SimPU reads during `Run`.** The adapter reads only the sim and the latched list. It never reads the committed view, the bus or any module.

`GetRecoveryMultiplier(cell)` is read by ecology inside its `Run`, possibly on a worker thread. The sim state is mutated only inside `Run` (resolver calls) and inside the capture hook, never concurrently.

### Messages

`SuccessionMessages.h`, hand-written POD, trivially copyable (no `.diagamemessages` exists), following `WeatherMessages.h`:

```cpp
namespace CoW {
struct BiomeTransitionComplete {
    static inline const Dia::Core::StringCRC kTypeId{ "CoW.BiomeTransitionComplete" };
    uint32_t cell = 0;
    Draoi::HexWorld::BiomeIndex from = Draoi::HexWorld::kNoBiome;
    Draoi::HexWorld::BiomeIndex to   = Draoi::HexWorld::kNoBiome;
    bool nexusNode = false;
    bool hearthSite = false;
};
struct BiomeRecoveryProgressed {
    static inline const Dia::Core::StringCRC kTypeId{ "CoW.BiomeRecoveryProgressed" };
    uint32_t cell = 0;
    Draoi::HexWorld::Ecology::Succession::RecoveryStage stage = ...;   // Seeding / Establishing / Complete
};
}
```

Names stay as the system spec fixes them (a live contract). The GDD payload fields `nexus_node` and `hearth_site` are booleans (A3 TechnicalSpec, EdgeCaseMatrix 4.x); the system spec's wording `{cell, from, to, nexus_node, hearth_site}` is read as the same record. `rule` and `source` are **not** in the message; they go to DiaCellHistory (Feature 5).

### Publishing (once, at band end)

`EcologyModule` calls `IEcologyBandOutputSink::OnBandOutput(out, band, year)` on this module's `SuccessionOutputSink` once per stepped band, after ecology's commit and after its own events, smallest band first (Season rules fire at the Season band, R2). The sink:

1. copies the sim's `GetView()` into the committed view (the chain is idle at commit, so no race);
2. broadcasts one `BiomeTransitionComplete` per accepted transition record and one `BiomeRecoveryProgressed` per stage-change record, in output order (cell-index order within a band). Rejections publish nothing here. The `nexusNode` and `hearthSite` flags are the record's own (the sim filled them from `SuccessionSites`, below);
3. calls every registered `ISuccessionOutputObserver` with the same output (Feature 5 attaches history, metrics and its rejection log).

A discarded ecology step (world revision changed) hands over nothing. An empty output is still handed over (the view refreshes) and publishes no message. `EcologySuccessionTriggered` stays with `EcologyModule`.

The system spec says `EcologyModule` publishes these messages. This feature keeps that timing (ecology drives the hand-off once per band, at band end) but puts the message structs and the broadcast in the Succession folder, because the structs are Feature 4's and Ecology Feature 7 is built first.

### Sites (audit R10)

`SuccessionSiteLookup` builds the optional `SuccessionSites { nexus, hearth }` per-cell arrays that `SuccessionSimulation::Initialise` takes. On each `WorldGenerationComplete` it reads `WorldGenerationModule::GetCurrentWorld()->sites` and the kind ids from `EcologyModule::GetSiteKinds()` (the same ids ecology initialises with), marking each cell that has a site of the nexus kind or the hearth kind (`SiteSet::Of(kind)`). If `GetCurrentWorld()` cannot be read on SimPU at that point, plan task 6 adds a small CoW accessor on `WorldGenerationModule` (a copy of the two kinds' cell lists, CoW only). With an empty kind id the matching flags are all false with one Warning. `nexusNode` and `hearthSite` in the messages are therefore exactly the world's sites.

### Subscribers (A15; CoW only)

Each module subscribes in its own `DoStart`, next to its existing `WorldGenerationComplete` subscription, so neither needs `SuccessionModule` to exist.

| Module | Handler | Effect |
|---|---|---|
| `WeatherModule` (`Cluiche/CoW/World/Weather/WeatherModule.cpp`) | `OnBiomeTransition(msg)` | `QueueBiomeChange(msg.cell, msg.to)`. Latched at the next `Capture`, so the next weekly step reads the new biome |
| `HydrologyModule` (`Cluiche/CoW/World/Hydrology/HydrologyModule.cpp`) | same | `GetStage().QueueBiomeChange(msg.cell, msg.to)`. The stage's cached `biome` changes at the next `Capture`, so soil capacities change and `exposedWeeks` counts on a new Lake (`Draoi/HexWorld/DraoiHexWorldHydrology/HydrologyPipeline.cpp`, P8: the count runs only where the cached biome is the Lake biome and the cell is not inundated) |

- A full queue (128) is that module's existing Warning and Degraded path. It does not block Succession. A dropped biome edit is the one case where the three biome copies disagree; the Warning names the cell.
- A message with `cell` past the cell count or `to == kNoBiome` is ignored with one Warning.
- `RegisterType<BiomeTransitionComplete, N>()` is called by whoever starts first; registration is idempotent (the existing modules already do this for their own types).
- Hydrology's `hydrology-save.md` already saves the cached `biome` array, so a load restores the post-succession biome without help from Succession.

### Biome re-supply after a load (audit A15; ecology Feature 8 routes it here)

Weather and Hydrology restore their own biome from their own saves, and their queued biome edits are not saved, so after a load any of the three copies can disagree (a transition made in the last step before a save, or a save with ecology but not Weather or Hydrology). `SuccessionBiomeResupply` fixes it:

- It watches `EcologyModule::GetStage().StateReplaceCount()` once per `DoUpdate`. When it changes (a restore or a replaced sim), it arms a reconcile.
- The reconcile reads ecology's committed biome (`EcologyModule::GetSimulation()->GetView()`), and Weather's and Hydrology's committed biome (their stage's committed sim fields; task 0 names the accessors). For each cell where a module that is present disagrees with ecology it calls that module's `QueueBiomeChange(cell, ecologyBiome)`. A module that is absent is skipped.
- Each update queues at most 64 changes per module (their queues hold 128), continuing next update until none differ; one Info logs the total, one Warning when a queue refuses (the next update retries).
- It publishes no message and fires no observer. A cell that already agrees queues nothing, so the normal (no mismatch) load queues zero edits.

### State and the committed copy

`SuccessionFields` are mutated only by the sim. The committed view is the module's read-only copy for SimPU readers (Feature 5's layers and details, the save). It is refreshed once per band end by the sink and on restore. It follows `HydrologyLayerSource::CaptureFrom`'s rule: readers never touch the live sim.

### Save

Succession's per-cell state rides inside `cow.ecology` (format `draoi.ecology_state`) as the `sections.succession` object, written through Ecology Feature 8's `IEcologySaveSection`. `SuccessionSaveRecords` implements it (`SectionId()` = `succession`; `WriteCommitted`, `WritePending`, `Validate`, `RestoreCommitted`, `RestorePending`, `RestoreAbsent`) and is registered with `EcologyModule::RegisterSaveSection`; it uses Feature 8's `WriteSectionArrays` / `ValidateSectionArrays` helpers with its own sidecar token.

- **Fields.** Every `SuccessionFields` field is a `SavedField`: `visual_state`, `transition_seasons_remaining`, `legacy_type`, `legacy_years_remaining`, `recovery_stage`, `acceleration`, `last_transition` (from, to, year), `pre_glacial_biome`. Biome values (`from`, `to`, `pre_glacial_biome`) go through the biome palette. Ranges come from the sidecar (`cow.succession.layers/<field>` or `draoi.succession_state/<field>`), never from code, via `WorldStep::ResolveSavedFields` with system token `succession`. Feature 5 ships the layer entries; this feature ships the `draoi.succession_state` entries for fields that have no layer (`transition_seasons_remaining`, `legacy_type`, `acceleration`, `last_transition`, `pre_glacial_biome`).
- **Not saved.** Recovery counters (they live in ecology's `succession_pressure`, covered by ecology's save), rules and tuning (reload from data), the latch queue, the committed view, rejection logs, detector state.
- **Validate.** A record with the wrong cell count, an out-of-range enum, a `pre_glacial_biome` or `last_transition` biome not in the palette, an acceleration outside the sidecar range or a missing field fails ecology's `Validate`, naming the field. A save that has succession records but no running `SuccessionModule` fails `Validate` naming "succession". A save with ecology records and **no** succession records, loaded with the module present, restores fresh succession state with one Warning (the save was taken without Succession; ecology's counters are intact, so the world is consistent).
- **Restore point.** `RestoreCommitted` applies `RestoreState(fields)` after ecology's own arrays restore (between steps, never mid-step) and refreshes the committed view; `RestoreAbsent` resets to defaults with one Warning. The biome re-supply above runs after it.
- **Versioning.** Ecology's `GetVersion()` and `SaveRegistry::RegisterMigration` cover the extra records; this feature adds no version of its own.
- **Size (ballpark).** Raw about 17 bytes per cell (1 + 1 + 1 + 2 + 1 + 4 + 6 + 1), so about 113 KB at Large (6,656 cells) before the save system's own compression. A gate of 150 KB raw at Large is a quick-and-dirty check, not a benchmark rig.
- **Determinism.** A save at year 50, continue to year 100, load the year-50 save, continue to year 100 gives identical committed ecology and succession fields and an identical sequence of published messages. The full run is `SLOW_` on a hand-built Small grid; a short variant (save at year 2) with forced transitions runs in the normal suite.

### Observability (this feature's share)

- **Health** (`IHealthReporter` on the module, cause codes in `SuccessionCause.h`, pattern `Cluiche/CoW/World/Hydrology/Debug/HydrologyObservation.h`): OK normally. **Failing** on `kDataLoadFailed` (missing file, schema fault, unknown biome or field, failed reload), `kNotInitialised`, `kRecordsInvalid` (a restore the module had to refuse). **Degraded** on `kQueueFull`, `kNoWorld`, `kResolverNotRegistered` (ecology refused or is absent), `kSiteLookupMissing`. Feature 5 adds its own causes.
- **Logs**, channel `ECO` (shared with ecology): Info on start, resolver registered, world initialised, data reloaded, records restored; Warning on a full queue, a dropped subscriber edit, a save without records, a missing site lookup (once); Error on a data fault, an uninitialised resolver call, a failed reload.
- **Trace:** `DIA_TRACE_ZONE` in the adapter, the sink, ingest and the save paths.
- **Profile:** `DIA_PROFILE_SCOPE` around the adapter's `Resolve`, `OnYear`, `OnSeason` and the sink's publish. (The pure package may add its own scopes.)
- **Metrics:** none here (Feature 5).

## Public API

```cpp
namespace CoW::Ecology {

    class ISuccessionOutputObserver {                          // Feature 5 attaches; SimPU, at band end, after the committed view is refreshed
    public:
        virtual ~ISuccessionOutputObserver() = default;
        virtual void OnBandOutput(const Draoi::HexWorld::Ecology::SuccessionOutput& out, const SuccessionCommittedView& view, uint32_t year) = 0;
    };

    class SuccessionModule : public Dia::ApplicationFlow::SimModule,
                             public IEcologyCaptureHook,           // Ecology F7: OnEcologyCapture drains the latch
                             public IEcologyRecordsReloadHook {    // Ecology F7: QueueDataReload
    // owns SuccessionOutputSink (IEcologyBandOutputSink) and SuccessionSaveRecords (IEcologySaveSection) members
    public:
        static const Dia::Core::StringCRC kTypeId;

        const Draoi::HexWorld::Ecology::Succession::SuccessionSimulation& GetSimulation() const;
        const SuccessionCommittedView& GetCommittedView() const;          // SimPU only; valid until the next band end

        void AddOutputObserver(ISuccessionOutputObserver* observer);      // fixed capacity 8; false when full
        void RemoveOutputObserver(ISuccessionOutputObserver* observer);

        // Latched at ecology's next Capture. false = refused (bad cell, full queue).
        bool QueueForcedTransition(uint32_t cell, Draoi::HexWorld::BiomeIndex to);
        bool QueueAcceleration(uint32_t cell, Dia::Core::StringCRC archetype, bool active);
        void QueueDataReload() override;                                  // IEcologyRecordsReloadHook; also callable directly

        void SetSiteLookup(ISuccessionSiteLookup* lookup);                // test seam; the default reads the world's site registry
    };
}
```

The hooks are Ecology Feature 7's `IEcologyBandOutputSink`, `IEcologyCaptureHook` and `IEcologyRecordsReloadHook` (`EcologyAddOnHooks.h`) and Feature 8's `IEcologySaveSection`; the names and shapes are fixed there. `SetSiteLookup` is a test seam only; the default reads the world's sites through `EcologyModule::GetSiteKinds()`.

## Acceptance Criteria

### Module, manifest and order
1. `dia validate manifest` accepts the `SuccessionModule` instance when it is listed after `EcologyModule` and rejects it when listed before it, when `EcologyModule` is absent, or when `MessageBusHostModule` is absent. `cow_main.diaapp` gains no `SuccessionModule` entry and no `succession` participant.
2. `DoStart` loads `succession_data.json` and the sidecar strictly. A missing file, a schema fault, an unknown biome or field, or a sidecar constraint violation reports Failing `kDataLoadFailed`, logs an Error naming the file and dotted key, registers no resolver and leaves the module started. There is no fallback to defaults.
3. With good data, `DoStart` registers the adapter with `EcologyModule` exactly once and the composite gains the `succession` slot. `DoStop` unregisters it and the slot disappears. Enter, exit, enter leaves no resolver, sink, hook, provider, subscription or queued entry from the first visit.
4. Registered before ecology ingests a world: the rules that read `succession.*` load enabled with no re-validation. Registered after ecology ingested a world: ecology queues its own single re-validation (this module makes no `QueueRecordsReload` call) and the rules become enabled at ecology's next `Capture`. In both orders no succession rule fires before it is enabled.
4a. `DoStart` registers, each exactly once, the resolver, the band-output sink, the capture hook, the records-reload hook and the save section `succession`; `DoStop` removes all five (and the slot and rules go); enter, exit, enter leaves none.
5. `WorldGenerationComplete{rev}` re-initialises the sim for the world's cell count and clears the committed view, the latch queue and any forced trigger. The two handlers (ecology's and Succession's) give the same result in either order. A stale-world transition cannot leak into the new world.
6. `WorldGenerationFailed` clears state and reports Degraded `kNoWorld` until the next successful world.
7. The `succession.*` cell fields are readable per cell once the world is ready and are empty before the first world and after stop.
8. `Resolve` on an uninitialised sim is a no-op, logs one Error and reports Failing `kNotInitialised`; nothing is published.

### Adapter and latching
9. Latched forced triggers merge into the incoming `TriggerList` in cell-index order, are staged by the sim like any trigger, and are consumed at that `Resolve` whether accepted or rejected. A forced trigger for a cell that also has a natural trigger in the same band is a duplicate and is discarded by the sim (EdgeCase 1.2).
10. Queued acceleration edits and forced triggers apply only inside ecology's capture hook. After `Capture`, mutating the module's queue does not change that step's `Run` result (DFS-002 poison test).
11. The queue holds 128 entries; the 129th returns false with one Warning and Degraded `kQueueFull`. An out-of-range cell or `kNoBiome` target is refused at queue time.
12. `GetRecoveryMultiplier` returns the sim's value and is read only inside the step.

### Messages and publishing
13. `BiomeTransitionComplete` and `BiomeRecoveryProgressed` are trivially copyable, carry the documented fields and `kTypeId`, and round-trip through the bus.
14. For N accepted transitions in a band the sink broadcasts exactly N `BiomeTransitionComplete` messages after ecology's commit, once each, in cell-index order. Rejected triggers publish nothing. For M recovery stage changes it broadcasts exactly M `BiomeRecoveryProgressed`. An empty output and a discarded ecology step broadcast nothing.
15. **Sites (R10).** `SuccessionSites` is built from the world's sites with the kind ids from `EcologyModule::GetSiteKinds()`: `nexusNode` is true exactly for transitions on cells with a nexus-kind site and `hearthSite` on cells with a hearth-kind site, on a hand-built world with both and with neither. An empty kind id gives all-false flags and one Warning. A world change rebuilds the arrays.
16. Every observer receives the same output, after the committed view is refreshed; a ninth observer is refused.
17. The module publishes no `EcologySuccessionTriggered`.

### Subscribers (A15)
18. **Weather.** A `BiomeTransitionComplete{cell, to}` makes `WeatherStage::QueueBiomeChange(cell, to)` once. Weather's committed biome for the cell is unchanged until the next `Capture` and equals `to` after the next step's `Commit`; the step in flight is unchanged.
19. **Hydrology.** The same message makes `HydrologyStage::QueueBiomeChange(cell, to)` once; the stage's cached biome changes at the next `Capture`. After a land cell becomes Lake and stops being inundated, its `exposedWeeks` increases by one per week from the next step (it was 0 before the transition).
20. With only Weather present, only Hydrology present, or neither, nothing fails and no Warning is logged. A message with `cell` out of range or `to == kNoBiome` is ignored with one Warning. A full Weather or Hydrology queue is their existing Warning and Degraded path and does not affect Succession.
21. No Draoi or Dia file is added or edited by this feature (`dia check arch` reports no new violation; the file list below has no Draoi/Dia path).

### Integration
22. A trigger resolved at ecology's step 10 changes `EcologyFields::biome` before step 11 runs in the same band, proved by a probe in ecology's step-order hooks (a recording `IEcologyBandHooks` or the probe Ecology Feature 4 ships), and before the band commits.
23. After that band's commit, Weather's next weekly step reads the new biome: Weather's committed biome equals the new biome after exactly one further step, and the one `BiomeTransitionComplete` for the cell was published once.
24. A forced transition queued between bands fires in the next band that runs step 10, is applied by the same path (staging checked), and publishes like a natural one.

### Save
25. No `cow.succession` participant or format id is registered with `SaveLoadModule`. The succession state appears as extra records in the `cow.ecology` record.
26. `Encode` then `Decode` returns identical `SuccessionFields` (byte compare of every array) on a hand-built grid with every field non-default.
27. `Validate` rejects, naming the field: wrong cell count, an enum out of range, a biome not in the palette (`pre_glacial_biome`, `last_transition`), an acceleration outside the sidecar range, a missing field. Succession records with no `SuccessionModule` fail ecology's `Validate`. No succession records with the module present restore fresh state with one Warning.
28. Restore is applied between steps, refreshes the committed view, and does not publish messages.
29. **Determinism.** On a hand-built Small grid with seeded stress and forced transitions: save at year 2, continue to year 5, load the year-2 save, continue to year 5 gives identical committed ecology and succession fields and an identical published message sequence (normal suite). The same at year 50 and 100 is `SLOW_`.
30. The raw succession records at Large (6,656 cells) are under 150 KB.
30a. The section is an `IEcologySaveSection`: `WriteCommitted` and `WritePending` write `sections.succession` through `WriteSectionArrays`; `RestoreAbsent` is called for a record with no section and resets to defaults with one Warning; the section restores after ecology's arrays.

### Observability
31. A data fault reports Failing with the cause code and an Error naming the file and key; a failing reload keeps the previous data and stays Failing until a good reload clears it. A full queue, no world, a refused resolver registration and a missing site lookup report Degraded.
32. The adapter, sink, ingest and save paths have `DIA_TRACE_ZONE`, and `Resolve`, `OnYear`, `OnSeason` and publish have `DIA_PROFILE_SCOPE`. Logs use channel `ECO`.

### Biome re-supply after a load
33. After a restore that changes `StateReplaceCount()`, every cell where Weather or Hydrology (when present) disagrees with ecology's committed biome gets one `QueueBiomeChange(cell, ecologyBiome)` to that module (at most 64 per module per update, continuing until none differ); cells that agree queue nothing; an absent module is skipped; a refused queue is retried next update with one Warning; nothing is published. After the queued edits latch and commit, the three biomes agree, including a transition made in the last step before the save.
34. A load with no mismatch queues zero edits; a second `StateReplaceCount()` change reconciles again.

## Files Touched

| File | Layer | Change |
|---|---|---|
| `Cluiche/CoW/World/Ecology/Succession/SuccessionModule.h/.cpp`, `SuccessionResolverAdapter.h/.cpp`, `SuccessionMessages.h`, `SuccessionOutputSink.h/.cpp`, `SuccessionCommittedView.h/.cpp`, `SuccessionSiteLookup.h/.cpp`, `SuccessionBiomeResupply.h/.cpp`, `SuccessionSaveRecords.h/.cpp`, `SuccessionLatch.h`, `SuccessionCause.h` | CoW | New |
| `Cluiche/CoW/World/Weather/WeatherModule.h/.cpp` | CoW | Edit: subscribe to `BiomeTransitionComplete`, call `QueueBiomeChange` (no Draoi change) |
| `Cluiche/CoW/World/Hydrology/HydrologyModule.h/.cpp` | CoW | Edit: same, via `GetStage().QueueBiomeChange` |
| `Cluiche/Assets/CoW/Global/Ecology/Succession/succession_state.schema.json` (or the entries added to the layers sidecar Feature 5 ships; fixed in plan Task 2) | Assets | New: `draoi.succession_state` ranges for saved fields with no layer entry |
| `Cluiche/CoW/Tests/EcologySuccession/Test{SuccessionMessages,SuccessionModule,SuccessionAdapter,SuccessionPublish,SuccessionSaveRecords,SuccessionSaveRoundTrip,SuccessionManifest,SuccessionBiomeResupply}.cpp` | Tests | New (`--layer cow`) |
| `Cluiche/CoW/Tests/Weather/TestWeatherBiomeSubscription.cpp`, `Cluiche/CoW/Tests/Hydrology/TestHydrologyBiomeSubscription.cpp` | Tests | New (`--layer cow`) |
| `Cluiche/CoW/CoW.vcxproj`, `CoW.vcxproj.filters`, `Cluiche/CoW/Tests/CoWTests.vcxproj` (+ filters) | Build | Via `dia docs vcxproj-add` |
| Stage manifests that host ecology (EcologyTestbed, FullWorldTestbed) | Assets | Not edited here; each owns its instance declaration (listed after `EcologyModule`) |

**Draoi/Dia files: none.** The Draoi packages used (`DraoiHexWorldEcologySuccession`, `DraoiHexWorldEcology`) are pre-approved by the user 2026-12-18 (U4) and built by other features.

## Binding Decisions

| ID | Decision | How this feature complies |
|----|----------|---------------------------|
| PD-002 | Module architecture, no singletons, PU boundaries are streams | SimModule on SimPU, `ModuleRef` wiring, bus messages, no cross-PU reads |
| PD-004 | No STL containers in public APIs | `DynamicArrayC`, fixed-capacity observer and latch tables, `String256` errors |
| PD-011 to PD-014 | Draoi layer | Module, adapter, messages, save, subscribers stay in CoW. No module classes in Draoi |
| AD-001 | Ask before Dia edits | None needed |
| AD-003 | GDD owns design intent | Payload matches A3; deviations listed below |
| DFS-002 | `Run` reads only the captured copy | Latching only inside ecology's capture hook; adapter and sim touch no SimPU-owned state in `Run` (AC 10) |
| U1, S15 | Composite context, resolver registers the slot | AC 3, 4 |
| U4 | Draoi pre-approval | Covers the packages used; this feature adds none |
| S5 | Records inside `cow.ecology` | AC 25 to 27 |
| S10 | Failing on data faults | AC 2, 31 |
| A15 | Succession F4 publishes and wires Weather and Hydrology | AC 14, 18, 19 |

## GDD differences

None to the design. Implementation notes for the GDD fold-back: `nexus_node` and `hearth_site` are booleans in the message as in A3 TechnicalSpec; `rule` and `source` live in the DiaCellHistory event, not the message (the system spec's event-shape section).

## Test Plan

TDD, RED then GREEN, `--layer cow`. Fakes: a fake `EcologyModule` host that records registration, calls the capture hook, drives a scripted `Resolve` with a `TriggerList`, and hands band output to the sink; a fake bus; fake Weather and Hydrology queues (the real stages are used for AC 18, 19, 23 through their existing test fixtures: `Cluiche/CoW/Tests/Hydrology/HydrologyStageTestFixture.h` and the Weather stage tests); a fake site lookup; hand-built grids from `DraoiHexWorldEcologySuccession/Testing/` and `DraoiHexWorldEcology/Testing/`.

| Test file | Suite | ACs |
|---|---|---|
| `TestSuccessionMessages.cpp` | `SuccessionMessages` | 13 |
| `TestSuccessionModule.cpp` | `SuccessionModule` | 2 to 8, 4a, 31, 32 |
| `TestSuccessionBiomeResupply.cpp` | `SuccessionBiomeResupply` | 33, 34 |
| `TestSuccessionAdapter.cpp` | `SuccessionAdapter` | 9 to 12 |
| `TestSuccessionPublish.cpp` | `SuccessionPublish` | 14 to 17, 22 to 24 (15 covers sites) |
| `TestWeatherBiomeSubscription.cpp`, `TestHydrologyBiomeSubscription.cpp` | `WeatherBiomeSubscription`, `HydrologyBiomeSubscription` | 18 to 20 |
| `TestSuccessionSaveRecords.cpp` | `SuccessionSaveRecords` | 25 to 28, 30, 30a |
| `TestSuccessionSaveRoundTrip.cpp` | `SuccessionSaveRoundTrip` (`SLOW_` for the 50/100 case) | 29 |
| `TestSuccessionManifest.cpp` | `SuccessionManifest` | 1 |

Scoped runs per task: `dia run googletest --layer cow --filter="<Suite>*" --shards 2`. Feature-wide `*Succession*:*BiomeSubscription*` once in the verification task, plus `*Weather*` and `*Hydrology*` because two existing modules are edited. No full suite, no sanitizer, no mutation checks. World behaviour is checked from cell data, never screenshots.

## Open Design Questions

1. **Does a very large transition burst fit the observer and message capacity?** A Century band can resolve many cells at once. The message type mailbox capacity (32, `DropOldest`, like ecology's) would drop the oldest; the sink counts the messages it publishes in a band and logs one Warning when it exceeds the capacity, so a drop is visible. If tuning shows real drops, the capacity is a registration argument, not a design change.
2. **Biome re-supply is cost-bounded, not event-driven.** It compares all cells once per `StateReplaceCount()` change (6,656 cells, cheap) and trickles the edits at 64 per update; a mass mismatch (a whole-world regenerate with an old save) takes several updates to converge. Acceptable because such a save is discarded by ecology's own world-hash check.
3. **Subscriber placement.** Subscribing inside Weather and Hydrology keeps them free of Succession but edits two finished modules. The alternative is the sink forwarding to both through `ModuleRef`. The bus route also feeds D4 later, so it is the default here.

## Status

**Status:** `Approved` (2026-12-18, user, batch approval U12). Plan: [succession-module-and-save.plan.md](succession-module-and-save.plan.md) (Not Started).
