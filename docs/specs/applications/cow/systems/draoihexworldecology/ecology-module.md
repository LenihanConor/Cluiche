# Feature Spec: DraoiHexWorldEcology EcologyModule & Stage (CoW)

**Parent:** @docs/specs/applications/cow/systems/draoihexworldecology/draoihexworldecology.md (Feature 7)
**Status:** Approved (2026-12-18, user, batch approval U12)
**Design source:** GDD `Output Docs/GDD/08_SystemsDeepDive/A1_Ecology/`: `A1_TechnicalSpec.md` §13.4 (Season mapping, CHANGE-048: wetness, river floor, inundation, flood weeks), §1 (cell schema), `A1_EcologySystem.md` §7 (tick schedule). The GDD owns mechanics and constants (AD-003); this feature owns the CoW hosting only. Readiness audit: @docs/specs/applications/cow/systems/draoihexworldecology/ecology-readiness-audit.md (U1, U4, U7, A2 to A5, A11, A15, R7, R8).
**Pattern:** @docs/specs/applications/cow/systems/draoihexworldhydrology/hydrology-module.md and the built `Cluiche/CoW/World/Hydrology/`.
**Depends on:**
- Ecology Features 1 to 6, 10, 11 and 12 (package): `EcologySimulation` (`Initialise`, `Capture`/`Run`/`Commit`, `StepBands`), `EcologyParameters`, `EcologyRecords`, `CompiledFlowGraph`, `EcologyWeekInput`, `EcologyView`, `GetLastEvents`, `SeasonalTemperature`, `CompositeCellFields` (F1), `Testing/EcologyTestInputs.h` (F2).
- Built: `WorldStepStageBase` (`Cluiche/CoW/World/WorldStep/WorldStepStageBase.h`), `WorldStepModule` (`RegisterStage`, `GetWorldBoard`), `WeatherModule`/`WeatherStage` (`GetStage().CommittedSim()`, `SetBaselineProvider`), `HydrologyModule`/`HydrologyStage` (`CommittedSim()`, `LastLatchedParameters()`), `WorldGenerationModule` (`HoldGeneration`, `GetCurrentWorld`, `GetCellFields`), `CoW/Shared/WorldSimNames.h`, `CoWCalendar.h`.

## Summary

`EcologyModule` is the SimModule that turns the pure `DraoiHexWorldEcology` simulation into the third World Step stage, `ecology`. The stage runs after `weather` and `hydro` in the same step and reads their working copies.

- **Every week** the stage adds that week's inputs to the Season accumulators (cheap, no grid pass).
- **On a boundary week** it then steps every due band, smallest first (Season, Year, Decade, Century).
- **At commit** it publishes ecology events once per stepped band and writes at most 3 values to the world board.
- It loads the records and parameters, fails loudly on any fault, hot-reloads both in dev builds, and assembles the composite cell-field context.
- It offers the add-on hooks Succession (and later Herds) plug into: the resolver, the band-output sink, the capture hook, the records-reload hook, plus the save-section (Feature 8) and card-section (Feature 9) registrations.
- It raises `Bus::kMaxTypes` from 32 to 64 (Dia, user-approved 2026-12-18, U7) so the ecology message types register without consolidating them.
- It is the baseline provider for Weather's seasonal temperature.

It has no save code (Feature 8), no commands, layers, card or history (Feature 9), and no spin-up: ecology has no warm-up weeks, so `Initialise` is the whole cost of a new world.

## Goals

1. `EcologyStage` is a `WorldStepStageBase<EcologySimulation, EcologyEntry, EcologyStepLatch>` with id `ecology`. It never kicks and never subscribes to `SimulationTick`.
2. The due bands of a step come from the **step day** alone (`ResolveBand`, `>= Season`). There is no second counter.
3. `Run` reads only the latch and the sim's working copy (DFS-002). The week's inputs are pointers into Weather's and Hydrology's working copies of the same step, reached through two CoW seams.
4. A bad record, bad parameter file or rejected world degrades loudly: health Failing and the stage refuses to run. No fallback roster, graph or parameters (R1).
5. World regeneration never stalls SimPU and never lets an old world's step touch a new one (base rules).
6. Every reader of committed state (cell fields, summaries, messages) sees the previous committed values while a step is in flight, and never a freed sim (Hydrology's lesson).
7. When `EcologyModule` is present it is Weather's baseline source of truth.
8. A map with no Weather or no Hydrology still runs, on the documented defaulted arrays.

## Non-Goals

- Save, load, pending blob, the `cow.ecology` participant (Feature 8). This feature supplies the module state the participant needs (`SetSaveSpec`, committed params hash) and nothing else.
- Commands, card, layers and overlays, detail rows, cause and history events, pack and start-state participants (Feature 9). This feature queues entries; Feature 9's commands feed them.
- The band scheduler, equations, events content, summaries' source values (Features 3 to 6, 10, 11). This feature calls them.
- A hosting stage or manifest for `EcologyModule` (EcologyTestbed and FullWorldTestbed own theirs; as for Hydrology).
- Feeding Hydrology's `WaterSinkInputs` (Future Extensions in the system spec).
- `BiomeTransitionComplete` and `BiomeRecoveryProgressed`: Succession Feature 4 owns the structs and the broadcast. This feature only hands each band's `SuccessionOutput` to the registered band-output sink (below).

## Design

### Placement

`Cluiche/CoW/World/Ecology/`, namespace `CoW::Ecology` (the module class is `CoW::EcologyModule`, as `CoW::HydrologyModule`), log channel `ECO`.

| File | Holds |
|---|---|
| `EcologyModule.h/.cpp` | SimModule, `IBiomeSeasonalBaseline`, subscriptions, wiring, world-board writes, composite assembly |
| `EcologyStage.h/.cpp` | `EcologyHooks`, `EcologyStage` (hooks + queue API + records and params access), `IEcologyWorldSource` (the module adapts `WorldGenerationModule`; tests hand-build worlds) |
| `EcologyEntry.h`, `EcologyStepLatch.h`, `EcologyCause.h` | queue entry, latch, cause codes |
| `EcologyInputViews.h` | `IWeatherWorkingView`, `IHydroWorkingView` and their pointer structs |
| `EcologyInputResolver.h/.cpp` | builds `EcologyWeekInput` (wetness scratch included) |
| `EcologyParameterStore.h/.cpp` | `ParameterFile` + `ParamBinding<EcologyParameters>` (twin of `HydrologyParameterStore`) |
| `EcologyRecordStore.h/.cpp` | loads and reloads `species.json`, `flow_graph.json`, `succession_rules.json`, `event_catalogue.json`; holds the immutable `shared_ptr<const EcologyRecords>` |
| `EcologyAddOnHooks.h` | the add-on interfaces: `IEcologyBandOutputSink`, `IEcologyCaptureHook`, `IEcologyRecordsReloadHook` (Features 8 and 9 add `IEcologySaveSection` and `IEcologyCardSection` beside them) |
| `EcologySidecarSource.h` | file source for the params sidecar (twin of `HydrologySidecarSource.h`) |
| `EcologyMessages.h` | hand-written PODs (the eight ecology types; Succession's two live in Succession Feature 4) |
| `EcologyWorldSummary.h/.cpp` | `EcologyWorldSummary` POD, builder, board keys |

Stage-scoped: each hosting stage lists `EcologyModule` **after** `WorldStepModule`, `WeatherModule` and `HydrologyModule` (dependencies `MessageBusHostModule`, `WorldStepModule`, `WorldGenerationModule`; soft `WeatherModule`, `HydrologyModule`, `SaveLoadModule`, `SimQueryHostModule`, `CellLayersModule`, `CellHistoryModule`). `kAllowedPUs = kSim`. A fixture manifest validates ordering; production manifests belong to the hosting stages.

Config (all validated, a bad key stops `DoStart` with the key named):

| Key | Default | Meaning |
|---|---|---|
| `parameters` | alias `json.ecology_params_schema` | params sidecar (alias or path) |
| `species`, `flow_graph`, `succession_rules`, `event_catalogue` | aliases `json.ecology_species`, `json.ecology_flow_graph`, `json.ecology_succession_rules`, `json.ecology_event_catalogue` | record files (the catalogue row is owned by Feature 6, R7) |
| `packs` | `[]` | params packs applied after each load and reload |
| `dev_reload` | true in dev builds, false in `COW_SHIPPING_BUILD` | watch the sidecar, the packs and the four record files |
| `seed_override` | absent | replaces the derived ecology seed (tests) |
| `max_cell_events_per_band` | 256 | cap on `EcologyCellChanged` per band (see Messages) |

**Site kinds.** The module builds one `EcologySiteKinds` (hearth, nexus, world throne, corridor kind ids from World Generation's site registry names) and passes it to `Initialise`; `GetSiteKinds()` returns it so Succession Feature 4 fills its nexus and hearth flags from the same ids (audit R10).

The seed is `Mix(world.seed, kEcologySeedSalt)` from `WorldView::seed`, so a world has one ecology seed per revision and the two random streams (`ecology`, `ecology.tokens`) are seeded from it inside `Initialise` (Feature 2).

### Module lifecycle

`DoStart`:
1. Takes `HoldGeneration()` through the base (`SetGenerationHold`), so the first world is never missed. It is released with `NotifySubscribed()` once both bus subscriptions are in place, and by `Stop` if never released.
2. Registers stage id `ecology` with `WorldStepModule` (after `weather` and `hydro` in `WorldSimNames.h` `kStageOrder`).
3. Resolves `WeatherModule` and `HydrologyModule` through soft `ModuleRef`s. A resolved Weather module gives the weather view and gets `SetBaselineProvider(this)` (see Baseline). A resolved Hydrology module gives the hydro view.
4. Loads parameters and the species and flow-graph records (**phase A**, no world needed). A failure of any record file (including `event_catalogue.json`) is `kRecordsFailed`. Any fault: `FailStage(kParamLoadFailed | kRecordsFailed, <dotted key or file/record/field>)`, one Error, the stage never becomes ready. The module itself still starts so other stages run.
5. Registers the bus types and subscribes to `WorldGenerationComplete` and `WorldGenerationFailed`.
6. Registers `cow.ecology.band_ms` (with `MetricInfo`) and the health reporter (the base's).

`WorldGenerationComplete{revision}` (ingest, idempotent per revision):
1. `IsReady()` is false at once. The module copies what `Initialise` needs on SimPU into an immutable `EcologySpinUpInput` (a `WorldStructure` copy, the `BiomeRegistry` pointer, the current records pointer, a params snapshot, the seed, the world content hash). The module never keeps the world pointer.
2. It rebuilds the composite cell-field context (below), then loads the succession rules and the event catalogue against it (**phase B**, see Records).
3. The base runs `InitialiseSim` on the job thread (`EcologySimulation::Initialise`). A `false` return is Failing `kInitFailed` with the sim's reason, one Error, no job result. Ecology never publishes `WorldGenerationFailed`.
4. The result is promoted by the next `Capture`, as for any stage.

`WorldGenerationFailed`: `FailWorld("world_generation_failed", kGenerationFailed)`: Failing, not ready, the last world is not kept, no `Initialise`. The next announced world recovers it.

`DoStop`: unregister the stage; `SetBaselineProvider(nullptr)` if Weather is still there; clear the views; detach the watcher; clear the queue; destroy both sims; unregister board keys; release the hold if held. Enter, exit, enter leaves no queue entry, sim, view, pack or watcher from the first visit (visit generation, base).

### Records and parameters

**Parameters.** `EcologyParameterStore` loads the sidecar `Global/Ecology/ecology_parameters.schema.json` (format `draoi.ecology_params`) strictly through `ParameterFile`, applies the active packs, binds `ParamBinding<EcologyParameters>` and resolves it. Per-biome maps are keyed from the `BiomeRegistry` (like `HydrologyParameterStore::RegistryKeys`). A fault (missing file, bad default, violated constraint, unknown format, binding mismatch) is Failing `kParamLoadFailed` naming the dotted key; no fallback. `LatchInputs` takes the snapshot once per step. Init-only keys (`init.*`) are refused by `QueueParameterSet` with a Warning and stored by packs and reload, taking effect at the next `Initialise` (Hydrology decisions 1 and 17; one Warning per apply listing the deferred keys). The refusal list lives in `EcologyParameterRules` (CoW), and a test asserts it equals the sidecar's init-only set.

**Records.** `EcologyRecordStore` reads the files through `PathStore` aliases and calls the package validators: `LoadSpecies`, `CompileFlowGraph`, `LoadSuccessionRules`, `LoadEventCatalogue` (raw `Json::Value`, `LoadReport`; A8). It holds one immutable `std::shared_ptr<const EcologyRecords>` that the latch copies, so `Run` and a reload never touch the same object.

- **Phase A** (start): species and flow graph. Needs no world.
- **Phase B** (each world announce and each re-validation, below): succession rules and event-catalogue entries, validated against the composite context, because the slot field names exist only after the contexts register. A rule or catalogue entry naming a slot that is not registered (Succession or Hydrology absent) is **disabled** with one Warning per rule or entry (U1); the card shows the count (Feature 9). Any other fault is Failing `kRecordsFailed`.
- **Fault report.** Any fault names the file, record and field (`LoadReport`), is logged once at Error, and makes the stage Failing and not ready (R1).
- **Reload** (`records {action: reload}` through `QueueRecordsReload()`, `FileWatcher` in dev builds): re-reads **all four** record files together (`species`, `flow_graph`, `succession_rules`, `event_catalogue`, R7) and, through the reload hooks, any add-on's data (`SuccessionModule::QueueDataReload`). A `kReloadRecords` entry applied at the next `Capture` through `ApplyEntryAlways` (it must run while Failing, so a fix recovers the stage with `RecoverStage(kRecordsFailed)`). A good reload swaps the pointer for the **next** step; the step in flight keeps the old one. A reload whose compiled **shape** differs from the running sim's (node ids or kinds in compiled order, species ids) is refused: one Warning, Degraded `records_shape_changed`, previous records kept, applied at the next world (Open Design Question 2). A bad file keeps the previous records and goes Failing (R1), not silent.
- **Watcher.** The callback only sets flags; `DoUpdate` queues one reload per update, and nothing is read until the next `Capture`. Pack files are re-read inside the reload's own read.

### Stage, latch and entries

```cpp
struct EcologyStepLatch {
    EcologyParameters                       params;        // ParamBinding snapshot
    std::shared_ptr<const EcologyRecords>   records;       // immutable
    Draoi::HexWorld::Ecology::EcologyLatch  simLatch;      // the sim's Capture() argument (queued edits)
    DueBands                                due;           // bitset over {Season, Year, Decade, Century}; empty = accumulate only
    ResolvedEcologyInput                    resolved;      // EcologyWeekInput + owned wetness scratch
    uint32_t                                stepDay = 0;
};
```

`EcologyHooks` (names are the base's):

| Hook | Behaviour |
|---|---|
| `InitialiseSim`, `InitialiseSimForRestore` | `Initialise(world, biomes, *records, params, seed, siteKinds)`; restore skips nothing (there is no warm-up to skip), the record then overwrites the state |
| `ExtraReady` | params and records loaded, no fault. **Never waits** for the optional Weather or Hydrology view (fallback: the arrays are null and defaults apply) |
| `ApplyEntryAlways` | `kReloadRecords`, `kReloadParams` (they act on the stage, must run while Failing) |
| `ApplyEntry` | `kSetParam`, `kApplyPack`, `kBiomeChange`, `kEdit` (below) |
| `LatchInputs` | snapshot params; copy the records pointer; compute `due`; resolve the weekly input views (below); false = step invalid |
| `CaptureSim` | `sim.Capture(latch.simLatch)` |
| `RunStep` | build the wetness scratch from the working views; `sim.Run(latch.resolved.input, executor)` which accumulates the week and, if `due` is non-empty, steps the bands; time the band work |
| `CommitSim` | `sim.Commit()`; record `committedParamsHash = latchedParamsHash` (for Feature 8) |
| `PublishCommit` | events, succession output, world-board summary (see Messages) |

**Due bands.** `due = { b : Season <= b <= ResolveBand(stepDay) }` with `ResolveBand` from `CoWCalendar.h`. Day 7 gives none; day 91 gives Season; day 364 gives Season and Year; day 3,640 adds Decade; day 36,400 adds Century. The latch carries the set; the sim steps smallest first (Feature 4). Week 13 of a Season is the step whose day is the Season boundary, and it is accumulated before the bands run in the same `Run`.

**Entries.** `EcologyEntry` is flat and trivially copyable, riding the 128-entry `MutationQueue`:

| Kind | Payload |
|---|---|
| `kSetParam` | dotted key (96 bytes), value |
| `kApplyPack` | side-store slot (ring of 256, as Hydrology) |
| `kReloadParams`, `kReloadRecords` | none |
| `kSetResolver` | the `ISuccessionResolver*` (null clears); applied at the next `Capture`, never mid-step |
| `kRevalidateRules` | none: re-runs phase B against the current composite (queued by resolver registration or removal) |
| `kBiomeChange` | cell, `BiomeIndex` (reinitialises the cell at the next Capture; Feature 9's `paint` and `set_field` use `kEdit`) |
| `kEdit` | an `EcologyEdit` POD owned by Feature 9 (field, species, ecology state, isolate, ignite, seasonal force); the sim applies it in `Capture` |

Public queue API (SimPU, arrival order, applied at the next `Capture` before the step latches): `QueueParameterSet`, `QueueParameterPack`, `ApplyPack`, `QueueReloadParams`, `QueueReloadRecords`, `QueueBiomeChange`, `QueueEdit`, and the module's `QueueRecordsReload()` (below). A full queue refuses with one Warning and Degraded `queue_full` (base).

### Inputs

`EcologyInputResolver` builds the `EcologyWeekInput` (package struct, Feature 2/4) from two CoW views.

```cpp
struct WeatherWorkingPointers { const float* precipitation; const float* temperature; const float* snowPack; uint32_t cellCount; };
struct HydroWorkingPointers {
    const float* soilStore;          // raw store, HydrologyFields::soilMoisture (working)
    const float* soilCapacity;       // sim.EffectiveSoilCapacity() (the committed week's, frozen in flight)
    const uint8_t* inundated;        // sim.Inundated() (committed, one week behind: A3)
    const float* riverFlow; const float* meanFlow; const uint8_t* flooded; const float* ice;
    const uint8_t* passability; const uint16_t* lowFlowWeeks;
    float minMeanFlow;               // HydrologyStage::LastLatchedParameters().floodMinFlow
    uint32_t cellCount;
};
class IWeatherWorkingView { public: virtual bool GetWorkingOutput(WeatherWorkingPointers&) const = 0; };
class IHydroWorkingView   { public: virtual bool GetWorkingOutput(HydroWorkingPointers&) const = 0; };
```

- **Real views** (private adapters in `EcologyModule.cpp`, as `HydrologyModule::WeatherViewAdapter`): the weather adapter reads `WeatherModule::GetStage().CommittedSim()->GetWorkingFields()`; the hydro adapter reads `HydrologyModule::GetStage().CommittedSim()` (`WorkingFields()`, `EffectiveSoilCapacity()`, `Inundated()`) and `LastLatchedParameters().floodMinFlow`. Tests inject fakes through `SetWeatherView` / `SetHydroView`.
- **Same-step validity.** A view returns false unless its source stage captured the current step. The base gains one accessor, `bool StepCaptured() const` (`mInFlight && mStepValid`), used by both adapters. Without it a disabled or discarded source would hand ecology stale arrays.
- **Read rule.** `GetWorkingOutput` is called only in `LatchInputs` on SimPU (Capture). The pointers are read only in `Run`, after the earlier stages' `Run` finished, and never after the step's `Commit` (the sources swap their arrays at their own `Commit`, which precedes ecology's).
- **A false view** gives null pointers for that group (the package default applies) and Degraded `weather_view_invalid` or `hydro_view_invalid` while a source module is present. It clears the first valid step. A source module that is absent is not Degraded. One Warning on the transition, not per step.
- **Wetness (A2).** `soilMoisture` in `EcologyWeekInput` is wetness, not the store. `RunStep` fills a latch-owned scratch array once per week:
  ```
  wetness[c] = 1.0                                   if inundated[c]
             = 0.0                                   if soilCapacity[c] <= 0
             = clamp(soilStore[c] / soilCapacity[c], 0, 1)   otherwise
  ```
  This is exactly `HydrologySnapshot::SoilMoisture` (`Draoi/HexWorld/DraoiHexWorldHydrology/HydrologySnapshot.cpp`) but over the **working** store, which a snapshot cannot read. The scratch is filled in `Run` (not at Capture) because Hydrology's `Run` has not happened at Capture.
- **Inundation lag (A3).** `inundated` is the committed `Inundated()`, one week behind during a step. Accepted. `flooded` is the same-step working value. A flood week and the first inundated week can therefore differ by one week; the `flood_weeks_accumulator` counts weeks with either.
- **`minMeanFlow`.** From the hydro stage's latched parameters, so the value matches what Hydrology used for the same step. With no Hydrology module the hydro arrays are null, the flow ratio is the package default 1.0, and `minMeanFlow` is unused (the system spec's "sidecar default" is dead code; see GDD differences).
- **No bus accumulation.** Ecology never accumulates on `WeatherUpdated` or `HydrologyUpdated`.

### Baseline provider (A5)

`EcologyModule::GetBaseline(biome, season)` returns `SeasonalTemperature(params, BiomeIndex(biome), season)` from the live parameter values (SimPU only, called by Weather inside its `Capture`; no step lag because the baseline is parameter data). Values are in [0, 1]; Weather clamps and logs anything else (`WeatherStage.cpp` `BuildBaseline`).

- `DoStart` calls `WeatherStage::SetBaselineProvider(this)` when Weather resolves **and** the parameters loaded. A params fault detaches it (`nullptr`), so Weather falls back to its own table with its one Info. A later successful reload re-attaches it.
- `DoStop` detaches. With no `EcologyModule`, Weather is unchanged.

### Composite cell fields (U1)

The module owns a `CompositeCellFields` (DraoiHexWorld core, Feature 1). On every `WorldGenerationComplete` it is cleared and rebuilt in this order, later contexts overriding earlier slots: WorldGen's `GetCellFields()` (`terrain`, `biome`), Hydrology's `GetCellFields()` (`hydro`, when the module is present), `sim.RegisterCellFields` (`ecology` and the live `biome` slot from `EcologyFields::biome`), then Succession's `succession` slot when a resolver is registered (`RegisterSuccessionResolver` calls the resolver's `RegisterCellFields(CompositeCellFields&)`, S15).

- **Replacement seams.** The stage replaces or drops its sim in `Capture` (promotion), `Commit` (a world dropped mid-step), `FailWorld` and `Restore`, and the base `Restore` is not virtual. `EcologyStage` exposes `SetSimReplacedSeam` like `HydrologyStage`, called at the end of each of those (Restore through `EcologyStage::Restore`, which the save participant uses). The module re-registers the `ecology` and `biome` slots when the committed sim pointer changed, so no reader ever holds a freed sim.
- **Reads** between `Capture` and `Commit` return the previous committed values. Reads while World Generation is rebuilding assert in Debug (as Hydrology AC 64), and the module mirrors that flag each update.

### Add-on hooks (Succession now, Herds later)

`EcologyAddOnHooks.h` is the single place the contracts live; Succession Feature 4 and Feature 5 implement exactly these names and shapes. All calls are SimPU; registrations are made in the add-on's `DoStart` and removed in `DoStop`, and `DoStop` of ecology clears them all.

```cpp
namespace CoW::Ecology {
class IEcologyBandOutputSink {            // Succession F4's SuccessionOutputSink implements it
public:
    virtual ~IEcologyBandOutputSink() = default;
    // From PublishCommit, once per stepped band after the sim commit, smallest band first.
    // Called with an empty output too (the add-on refreshes its committed view); never for a discarded step.
    virtual void OnBandOutput(const Draoi::HexWorld::Ecology::SuccessionOutput& out,
                              Draoi::HexWorld::Ecology::EcologyBand band, uint32_t year) = 0;   // year = CoWCalendar year of the step day
};
class IEcologyCaptureHook {               // SuccessionModule implements: drains its latched edits (forced triggers, accelerations)
public:
    virtual ~IEcologyCaptureHook() = default;
    virtual void OnEcologyCapture() = 0;  // inside the stage's capture, after queued entries are applied, before sim.Capture and the latch
};
class IEcologyRecordsReloadHook {         // SuccessionModule implements: queues its own data reload
public:
    virtual ~IEcologyRecordsReloadHook() = default;
    virtual void QueueDataReload() = 0;   // called from EcologyModule::QueueRecordsReload(); the add-on applies it in its own OnEcologyCapture
};
}
```

`EcologyModule` registration API (null or unregister clears; at most 4 sinks, hooks and reload hooks each, a fifth is refused with a Warning):

| Call | Effect |
|---|---|
| `RegisterSuccessionResolver(ISuccessionResolver*)` | Non-null: stores it, calls its `RegisterCellFields(composite)` so slot `succession` exists, hands it to the sim at the next `Capture` (`kSetResolver`), and when a world is already ingested queues one `kRevalidateRules` so rules and catalogue entries naming `succession.*` become enabled at that `Capture`; nothing fires before then. **Null:** drops the `succession` slot, hands the sim null at the next `Capture`, queues the same re-validation so those rules disable again with one Warning each. The caller does not need to reload rules itself. A second non-null registration replaces the first with one Warning |
| `RegisterBandOutputSink(IEcologyBandOutputSink*)` / `UnregisterBandOutputSink(IEcologyBandOutputSink*)` | Called from `PublishCommit`, in registration order |
| `RegisterCaptureHook(IEcologyCaptureHook*)` / `UnregisterCaptureHook(IEcologyCaptureHook*)` | Called in `CaptureSim` before `sim.Capture` |
| `RegisterRecordsReloadHook(IEcologyRecordsReloadHook*)` / `UnregisterRecordsReloadHook(IEcologyRecordsReloadHook*)` | Called by `QueueRecordsReload()` |
| `QueueRecordsReload()` | Queues the stage's `kReloadRecords` (all four record files) and calls every reload hook once. This is what `records {action: reload}` (Feature 9) and the file watcher call |
| `RegisterSaveSection(IEcologySaveSection*)` / `UnregisterSaveSection(StringCRC id)` | Feature 8 |
| `RegisterCardSection(IEcologyCardSection*)` / `UnregisterCardSection(StringCRC id)` | Feature 9 |
| `GetSiteKinds()` | The `EcologySiteKinds` the module passes to `Initialise` (R10) |

### Events and summaries (CoW side)

`EcologyMessages.h` holds eight hand-written, trivially copyable PODs (`kTypeId "CoW.<Name>"`):

`EcologyCellChanged{cell, ecologyState, biome}`, `EcologyThresholdCrossed{type, anchorCell, cellCount}`, `EcologyRecolonized{cell, species}`, `EcologySeasonalArrival{species, mass, entryCellCount}`, `EcologySeasonalDeparture{species, massOut, stragglers}`, `EcologyRunSpawned{species, cellCount, mass}`, `EcologyRunBlocked{species, cell, mass}`, `EcologySuccessionTriggered{cell, to, source, accepted}`.

`BiomeTransitionComplete` and `BiomeRecoveryProgressed` are **not** here: Succession Feature 4 owns those two structs and broadcasts them from its sink (A15). The bus type budget below counts all ten.

Variable lists (cluster cells, `entry_cells`) are not in the message: they are read from `GetLastEvents()` in response, like a snapshot.

- **Publishing.** `PublishCommit` publishes from the committed sim's `GetLastEvents()`, **once per stepped band**, only when `due` was non-empty for the committed step. A week with no band publishes nothing. Order: bands smallest first, then within a band the order the package lists them.
- **Capacity.** Each type is registered with its own mailbox capacity (`EcologyCellChanged` 512, the rest 32; `OverflowPolicy::DropOldest`). `EcologyCellChanged` is capped at `max_cell_events_per_band`, lowest cell index first; the rest are counted, one Warning per band that dropped, and the count goes to metric `cow.ecology.events_dropped`. Nothing is lost from `GetLastEvents()` or DiaCellHistory.
- **Succession output.** For every stepped band `PublishCommit` calls each registered `IEcologyBandOutputSink::OnBandOutput` with the package's `LastSuccessionOutput()` (after the ecology events above). Ecology publishes no `BiomeTransitionComplete` itself; Succession Feature 4's sink does, and wires the Weather and Hydrology subscribers (A15). With no sink or no resolver nothing is handed over or published. `EcologySuccessionTriggered` (every trigger, accepted or not) stays here.
- **World board (A11).** At most 3 keys, written at commit for a band step and unregistered on world change, failure and stop:

  | Key | Type | Value |
  |---|---|---|
  | `ecology.summary` | `EcologyWorldSummary` POD | state counts [4] (Thriving, Stable, Stressed, Collapsed, land cells), nutrient total over pool nodes, group totals and tag ids for up to 8 tags |
  | `ecology.summary_day` | `int64_t` | step day of the last band step (readers detect staleness) |

  One key stays free. The 8 tags are the first 8 distinct functional-group tags in compiled node order, unless `flow_graph.json` lists `summary_groups` (Feature 1; Open Design Question 3). The builder is serial over the committed arrays (6,656 cells, under a millisecond).

### Bus type budget (U7)

`Bus::kMaxTypes` is raised from 32 to **64** in `Dia/DiaMessageBus/Bus.h` (user-approved 2026-12-18, U7). CoW registers about 20 types in production, ecology adds 8 here, Succession 2 and Herds more, so all fit with room; the earlier plan to consolidate the events into one envelope is dropped, and the `Ecology<Thing>` names stay. `Bus.h` documents the constant as mirroring `Mailbox::kMaxTypes` (also 32, `Dia/DiaMailbox/Mailbox.h`): task 3 reads how `Bus` uses `Mailbox` and, if a mailbox is built per registered type or a `static_assert` ties them, raises `Mailbox::kMaxTypes` with it and reports that second Dia edit to the user (same constant, same approval intent) instead of working around it. The Dia bus and mailbox suites re-run.

### Metrics, health and logging

- **Metrics.** The base registers `cow.ecology.step_ms` and `cow.ecology.discarded_steps`. This feature adds `cow.ecology.band_ms` (gauge, `MetricInfo`: time of the band work in the last stepped step, from `GetLastProfile()`; unchanged on a no-band week) and `cow.ecology.events_dropped` (counter). Per-state and per-band event metrics are Feature 9.
- **Health** (`StageHealthReporter`, id `cow.ecology`):

  | Status | Causes |
  |---|---|
  | Failing | `kParamLoadFailed`, `kRecordsFailed` (file/record/field), `kInitFailed`, `kGenerationFailed` |
  | Degraded | `queue_full`, `invalid_or_discarded_step`, `weather_view_invalid`, `hydro_view_invalid`, `records_shape_changed`, `params_changed` (base; Feature 8) |

- **Logging** (channel `ECO`): Info on records and params load or reload (counts, paths), view-source choice (once), baseline attach, deferred init-only keys; Warning on disabled rules (one per rule), shape-changing reload, dropped events, refused `params set` of an init-only key, a full queue; Error on any record or sidecar fault (file, record, field), rejected `Initialise`, a bad view.
- **Instrumentation.** `DIA_TRACE_ZONE` in `LatchInputs`, `RunStep` (per band is the package's), `PublishCommit` and `Initialise`; `DIA_PROFILE_SCOPE` on the wetness fill and the summary builder.

## Public API

```cpp
namespace CoW {
class EcologyModule : public Dia::ApplicationFlow::SimModule,
                      public CoW::Weather::IBiomeSeasonalBaseline,
                      public IWorldAssetParticipantProvider {            // GetParticipant is Feature 9's
public:
    static const Dia::Core::StringCRC kTypeId;
    static constexpr Dia::ApplicationFlow::PUAffinity kAllowedPUs = Dia::ApplicationFlow::PUAffinity::kSim;

    float GetBaseline(uint32_t biome, Draoi::HexWorld::Weather::Season season) const override;   // -> SeasonalTemperature
    bool  IsReady(uint32_t revision) const;
    Ecology::EcologyStage&       GetStage();
    const Draoi::HexWorld::Ecology::EcologySimulation* GetSimulation() const;      // committed; null before ready; SimPU only
    Draoi::HexWorld::CompositeCellFields& GetCellFields();                         // the assembled context

    // Add-on hooks (Succession now, Herds later); contracts under "Add-on hooks". Null or Unregister* clears.
    void RegisterSuccessionResolver(Draoi::HexWorld::Ecology::ISuccessionResolver*);   // adds/removes slot `succession`; handed to the sim at the next Capture
    void RegisterBandOutputSink(Ecology::IEcologyBandOutputSink*);    void UnregisterBandOutputSink(Ecology::IEcologyBandOutputSink*);
    void RegisterCaptureHook(Ecology::IEcologyCaptureHook*);          void UnregisterCaptureHook(Ecology::IEcologyCaptureHook*);
    void RegisterRecordsReloadHook(Ecology::IEcologyRecordsReloadHook*);   void UnregisterRecordsReloadHook(Ecology::IEcologyRecordsReloadHook*);
    bool QueueRecordsReload();                                        // stage reload of all four record files + every reload hook
    const Draoi::HexWorld::Ecology::EcologySiteKinds& GetSiteKinds() const;
    // Feature 8: RegisterSaveSection / UnregisterSaveSection.  Feature 9: RegisterCardSection / UnregisterCardSection.

    void SetWeatherView(const Ecology::IWeatherWorkingView*);   // explicit view wins over the real adapter
    void SetHydroView(const Ecology::IHydroWorkingView*);

    struct TestHosts { WorldStepModule* worldStep; Dia::MessageBus::Bus* bus; Ecology::IEcologyWorldSource* worldSource;
                       WorldStep::IGenerationHold* generationHold; WeatherModule* weather; HydrologyModule* hydrology;
                       SaveLoadModule* saveLoad; };
    void UseTestHosts(const TestHosts&);
};

namespace Ecology {
class EcologyStage : public WorldStepStageBase<EcologySimulation, EcologyEntry, EcologyStepLatch> {
public:
    bool LoadParameters(ParamError&);   bool LoadRecords(Draoi::HexWorld::Ecology::LoadReport&);
    bool QueueParameterSet(const char* dottedKey, float value, ParamError&);
    bool QueueParameterPack(const Json::Value&, ParamError&);   bool ApplyPack(const Json::Value&, std::vector<std::string>*, ParamError&);
    bool QueueReloadParams();   bool QueueReloadRecords();
    bool QueueBiomeChange(uint32_t cell, Draoi::HexWorld::BiomeIndex);   bool QueueEdit(const EcologyEdit&);
    uint64_t CommittedParametersHash() const;                    // for Feature 8
    const EcologyRecords& Records() const;                       // the current immutable set
    void SetSimReplacedSeam(std::function<void()>);
    WorldStep::RestoreResult Restore(const Json::Value& record); // wraps the non-virtual base Restore
};
}}
```

Signatures are indicative; names follow Hydrology's built shape.

## Acceptance Criteria

### Lifecycle and wiring
1. `DoStart` registers stage id `ecology` with `WorldStepModule` after `weather` and `hydro` in `kStageOrder`; `DoStop` unregisters it. There is no timer and no `SimulationTick` subscription.
2. The generation hold is taken in `DoStart` and released once both subscriptions exist, so a world completed in the same start pass is ingested. `Stop` releases a still-held hold.
3. `WorldGenerationComplete{rev}` ingests once per revision (a second call does nothing); `IsReady(rev)` is false until `Initialise` returns, true for `rev`, false for `rev + 1`. `Initialise` runs through the base job, not on SimPU.
4. `WorldGenerationFailed` makes the stage Failing `kGenerationFailed`, not ready, with no `Initialise`; a later `WorldGenerationComplete` recovers it. The last world is not kept.
5. A rejected `Initialise` is Failing `kInitFailed` with the reason in one Error, publishes no `WorldGenerationFailed`, and the next world recovers.
6. Enter, exit, enter: no stage, sim, queue entry, view, pack, watcher or board key survives. A `Commit` after `DoStop` is a logged no-op.
7. Config errors name the key (bad type, `seed_override` negative, `max_cell_events_per_band` 0 or over 4,096, unreadable alias) and stop `DoStart`. `dia validate manifest` accepts the fixture and rejects `EcologyModule` before `WorldStepModule`.

### Records and parameters
8. Faulty parameters (missing sidecar, bad default, violated constraint, unknown format, unbound key) make the stage Failing `kParamLoadFailed` naming the dotted key, never ready, with no fallback; the module still starts.
9. Faulty records (a bad species field, an unknown edge node, a flow-graph validation fault) make the stage Failing `kRecordsFailed` with file, record and field in one Error; there is no fallback roster or graph.
10. A rule naming an unregistered slot is disabled with exactly one Warning per rule while every other rule loads; an unknown field in a registered slot, an unknown biome or a schema fault is Failing. Adding Succession's context and re-announcing enables the rule.
11. A valid `QueueParameterSet` is effective at the next `Capture`, not before; an invalid one returns false and queues nothing; the 129th entry is refused with one Warning and Degraded `queue_full`.
12. `ApplyPack` is lenient and atomic; a pack or reload carrying an init-only key stores it, applies live keys at the next step, and warns once listing exactly the deferred keys; `QueueParameterSet` of an init-only key is refused with a Warning. The refusal list equals the sidecar's init-only set.
13. A queued records reload re-reads at the next `Capture` only; the step in flight keeps the old records pointer; a bad reload goes Failing and a following good one recovers (`RecoverStage(kRecordsFailed)`); a shape-changing reload is refused with Degraded `records_shape_changed` and the old records kept.
14. A fake `FileWatcher` event on the sidecar, a pack or a record file queues one reload and reads nothing until `Capture`; there is no watcher with `dev_reload` false.

### Stage and steps
15. Every step accumulates the week; a non-boundary day (7) steps no band and publishes no band events.
16. The due set is derived from the step day: 91 gives {Season}, 364 {Season, Year}, 3,640 {Season, Year, Decade}, 36,400 all four; the bands run smallest first. Day 91's week is accumulated before the Season band runs in the same `Run`.
17. A retried step publishes the represented day; a step captured under revision `r` and committed after `r + 1` is discarded (no sim commit, no message, counted, Info).
18. The latch snapshots parameters and the records pointer once per step. After `Capture`, overwriting the parameters, the queue, the record store, both views and the fixed baseline with garbage leaves `Run` unchanged (DFS-002). No view call is made from `Run` or off SimPU.
19. In a fake three-stage chain `["weather","hydro","ecology"]` the ecology `Run` sees the working copies the earlier `Run`s wrote in the same step and not the previous week's; a source that swaps its buffers in its own `Commit` does not change ecology's result.
20. Step results are bit-identical between the deferred path and the synchronous `Step` for 104 weeks, and at 1, 2, 7 and 16 executor ranges (counts through the real capped executor).

### Inputs
21. With both views, the week input's precipitation, temperature, snow, river flow, mean flow, flooded, ice, passability and low-flow weeks point at the sources' working arrays (pointer equality).
22. Wetness equals the table-driven formula: store over capacity clamped, 0 at zero capacity, 1.0 on inundated cells, including a cell at exactly capacity and a cell above it. At rest it equals `HydrologySnapshot::SoilMoisture` cell for cell.
23. Inundation lag: a basin that floods in week `w` shows `flooded` at `w` and `inundated` from `w + 1`; ecology's read equals the committed `Inundated()` array.
24. `minMeanFlow` equals the hydro stage's latched `floodMinFlow` for that step (changing the Hydrology parameter changes it at the next step, not mid-step).
25. With no Weather (or no Hydrology) module the matching arrays are null and the defaults apply; the stage is ready and not Degraded. A present source whose view returns false gives null for that group, Degraded `weather_view_invalid` or `hydro_view_invalid`, one Warning, and clears on the first valid step. Readiness never waits for an optional view.
26. A source stage that did not capture this step (disabled, or its step invalid) is treated as an invalid view (`StepCaptured()` false); ecology never reads its stale arrays.

### Baseline
27. `GetBaseline` returns a value in [0, 1] for every registry biome and season and equals `SeasonalTemperature` for the live parameters; Weather's baseline for every registry biome comes from ecology.
28. `SetBaselineProvider(this)` is set only while the parameters are loaded; a parameter fault or `DoStop` detaches it and Weather falls back to its own table; a good reload re-attaches it. With no Weather module nothing is set.
29. A changed baseline parameter reaches Weather at its next `Capture` with no ecology step in between.

### Composite fields and seams
30. After ready, `ecology.*` and `biome.tag.*` read from the composite per cell; `terrain.*` and `hydro.*` read from their owners; a read between `Capture` and `Commit` returns the previous committed value.
31. After an `ApplyBiomeTransition` commits, `biome.tag.*` reads the new biome, not World Generation's.
32. Reads after promotion, after `FailWorld` mid-step, after `Restore` and after a discarded step never touch a freed sim (a sanitizer-free pointer-validity test through the seam at each of the four paths).
33. `RegisterSuccessionResolver(r)` adds slot `succession` (through `r->RegisterCellFields`) and, with a world already ingested, queues one re-validation: previously disabled rules and catalogue entries load at the next `Capture`, and none fires earlier; `RegisterSuccessionResolver(nullptr)` removes the slot, hands the sim null at the next `Capture` and disables them again with one Warning per rule or entry. Registering before the first world needs no re-validation. A second non-null registration replaces the first with one Warning.

### Messages and summaries
34. Events publish from `PublishCommit` once per stepped band and not at all on a no-band week; each type carries its fields; a discarded step publishes nothing.
35. `EcologyCellChanged` publishes at most `max_cell_events_per_band` per band, lowest cell first; the overflow is counted in `cow.ecology.events_dropped` with one Warning and every event still reads from `GetLastEvents()`.
36. Each registered `IEcologyBandOutputSink` receives `OnBandOutput(out, band, year)` once per stepped band after the ecology events, smallest band first, including an empty output, in registration order; nothing is called for a discarded step, a no-band week, or with no sink. Ecology itself publishes no `BiomeTransitionComplete` or `BiomeRecoveryProgressed`. A fifth sink is refused with a Warning.
37. After a band step the board holds `ecology.summary` and `ecology.summary_day`; state counts sum to the land cell count; the nutrient total equals the sum over pool arrays; at most 8 group tags; no more than 3 ecology keys exist at any time; the keys are unregistered on world change, failure and stop. A weather-and-ecology board stays under its 32 slots.
38. The `ecology.summary` of a reader between `Capture` and `Commit` is the previous commit's.

### Metrics, health and bus
39. `cow.ecology.band_ms` updates only on a band step; `step_ms` and `discarded_steps` come from the base.
40. Each Failing and Degraded cause in the table sets the stated status and reason, and the Degraded causes clear when their condition ends.
41. `Bus::kMaxTypes` is 64 (U7). The bus accepts the eight ecology types and Succession's two at registration on a bus that already holds the full production set, and a type-budget test counts the registered CoW types and fails if the total would pass `Bus::GetTypeCapacity()`. The Dia bus and mailbox suites pass at the new capacity.
42. **Add-on hooks.** `IEcologyCaptureHook::OnEcologyCapture` runs on SimPU once per `Capture`, after queued entries apply and before `sim.Capture`; poisoning the add-on's own queue after `Capture` leaves `Run` unchanged. `QueueRecordsReload()` queues one stage reload (all four record files) and calls every reload hook once; registering or unregistering a hook mid-run takes effect at the next call; `DoStop` clears every registration. A fifth hook of any kind is refused with a Warning.
43. **Records.** A reload re-reads `event_catalogue.json` with the other three files and swaps them together at the next `Capture`; a bad catalogue is Failing `kRecordsFailed` naming file, entry and field; a catalogue entry naming an unregistered slot is disabled with one Warning (same rule as succession rules, AC 10).
44. `GetSiteKinds()` returns the kind ids passed to `Initialise` (hearth, nexus, world throne, corridor) from World Generation's site registry; the sim's `hearth_site`, `nexus_node` and `world_throne_type` fields equal the sites of those kinds in a hand-built world.

## Files Touched

| File | Layer | Change |
|---|---|---|
| `Cluiche/CoW/World/Ecology/*` (list under Placement) | CoW | New |
| `Dia/DiaMessageBus/Bus.h` (and `Dia/DiaMailbox/Mailbox.h` if task 3 finds the constants are tied) | **Dia** | Edit: `kMaxTypes` 32 to 64, **user-approved 2026-12-18 (U7)**; Dia bus and mailbox suites re-run |
| `Cluiche/CoW/World/WorldStep/WorldStepStageBase.h` | CoW | Edit: public `StepCaptured()` accessor (flagged: shared base, kit suites re-run) |
| `Cluiche/CoW/World/Weather/WeatherStage.h` | CoW | Edit only if `SetBaselineProvider(nullptr)` has no getter the module needs (task 0 decides) |
| `Cluiche/CoW/Shared/WorldSimNames.h` | CoW | Check only (`kEcology`, `kStageOrder` exist) |
| `Cluiche/Assets/CoW/assets.catalogue.json` | Assets | Check Feature 1's aliases exist; add `json.ecology_state_schema` only in Feature 8 |
| `Cluiche/CoW/Tests/Ecology/` | Tests | New: `TestEcologyStage`, `TestEcologyStageDfs`, `TestEcologyInputResolver`, `TestEcologyInputViews`, `TestEcologyModule`, `TestEcologyParams`, `TestEcologyRecords`, `TestEcologyBaseline`, `TestEcologyCellFields`, `TestEcologyMessages`, `TestEcologySummary`, `TestEcologyDeterminism`, `TestEcologyConfig` |
| `CoW.vcxproj`, `CoWTests.vcxproj` (+ filters) | CoW | Via `dia docs vcxproj-add` |

The only Dia edit is the bus constant above (U7). Draoi files: none (the package and `CompositeCellFields` come from Features 1 to 6). Draoi edits pre-approved by the user 2026-12-18 (U4) apply to those features, not to this one.

## Binding Decisions

| ID | Decision | How this feature complies |
|----|----------|---------------------------|
| PD-002 | SimModule on SimPU, `ModuleRef`, no singletons | `EcologyModule` is `kSim`, wires by `ModuleRef`; views are interfaces |
| PD-004 | No STL in public APIs | Records pointer and file lists are CoW-internal; public queue API uses fixed entries |
| AD-001 | Ask before Dia edits | `Bus::kMaxTypes` 32 to 64 approved by the user 2026-12-18 (U7); nothing else in Dia |
| PD-011 to PD-014 | Draoi layer | All wiring, messages, files and board writes stay in CoW; the package is called, never edited |
| AD-003 | GDD owns mechanics | Season mapping and schedule follow the GDD; differences below |
| DFS-002 | `Run` reads only the captured working set | Latch holds snapshots; views are read only for pointers in `Run` (AC 18, 19) |
| R1 | Records fail loudly | AC 8, 9, 13 |
| U1 | Composite context, disabled rules on absent slots | AC 10, 30 to 33 |
| A2, A3 | Wetness converted by ecology; one-week inundation lag accepted | AC 22, 23 |
| A4 | CoW working-view seams | AC 19, 21, 26 |
| A5 | Ecology is the baseline source of truth | AC 27 to 29 |
| A11 | At most 3 world-board values | AC 37 |
| A15 | Succession publishes `BiomeTransitionComplete` | Ecology hands band output to the registered sink; Succession broadcasts (AC 36) |
| R7 | Records include the event catalogue | Four record files, AC 43 |
| R8 | Module instances go in stage manifests | Fixture manifest only; production manifests and `cow_main.diaapp` are not edited (that file lists asset-bundle participants) |
| U7 | Bus type limit raised | AC 41, plan task 3 |

## Test Plan

TDD, RED then GREEN. Adapter tests in `Cluiche/CoW/Tests/Ecology/`, `--layer cow`, fakes only (fake world source, fake views, fake `WorldStepModule`, `SerialExecutor`, synchronous launch mode, hand-built grids, `OwnedEcologyWeekInput`).

| Suite | ACs |
|---|---|
| `EcologyConfig*` | 7 |
| `EcologyModule*` | 1 to 6, 28 |
| `EcologyParams*` | 8, 11, 12 |
| `EcologyRecords*` | 9, 10, 13, 14 |
| `EcologyStage*`, `EcologyStageDfs*` | 15 to 19, 40 |
| `EcologyInputResolver*`, `EcologyInputViews*` | 21 to 26 |
| `EcologyBaseline*` | 27 to 29 |
| `EcologyCellFields*` | 30 to 33 |
| `EcologyMessages*` | 34, 35, 36, 41 |
| `EcologyAddOnHooks*` | 33, 36, 42, 44 |
| `EcologySummary*` | 37, 38 |
| `EcologyDeterminism*` | 20, 39 |

A coupled integration test uses the real `WeatherStage` and `HydrologyStage` on a hand-built world for AC 19, 22 and 23 (cheap, like Hydrology's chain tests). No Release gate, no sanitizer, no screenshots; cell data is compared from arrays.

## GDD differences

| Topic | GDD | This spec |
|---|---|---|
| `inundated` source | "copied from A5's snapshot each week" (TechnicalSpec §1) | The committed `Inundated()`, one week behind in a step (A3); `flooded` is same-step |
| `minMeanFlow` default | the sidecar default of `flood.min_flow` when Hydrology is absent | Unused: with no Hydrology the flow ratio is the package default 1.0, so no default is read |

## Open Design Questions

1. **`Mailbox::kMaxTypes`: decided.** If task 3 finds it tied to `Bus::kMaxTypes`, it is raised 32 to 64 too (user-approved, audit U9, 2026-12-18) and the DiaMailbox tests re-run.
2. **Shape-changing records reload.** Today it is refused until the next world. The alternative is a re-`Initialise` of the running world (loses populations; fine for tuning scenarios, wrong in a played game). Which does tuning in EcologyTestbed want?
3. **Which tags in the world summary.** The default is the first 8 distinct functional-group tags in compiled order. A `summary_groups` list in `flow_graph.json` (Feature 1 schema) makes the choice data. Is the default good enough for the readers (B1, B2, C3) that have not been specced?

## Status

`Approved` (2026-12-18, user, batch approval U12). Plan: [ecology-module.plan.md](ecology-module.plan.md) (not started).
