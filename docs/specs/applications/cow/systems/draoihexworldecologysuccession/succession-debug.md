# Feature Spec: DraoiHexWorldEcologySuccession Debug

**Parent:** @docs/specs/applications/cow/systems/draoihexworldecologysuccession/draoihexworldecologysuccession.md (Feature 5)
**Status:** Approved (2026-12-18, user, batch approval U12)
**Design source:** GDD `Output Docs/GDD/08_SystemsDeepDive/A3_BiomeSuccession/`: `A3_PrototypeTestbed.md` (inspection and debug needs), `A3_TechnicalSpec.md` (visual state, recovery stages, events), `A3_EdgeCaseMatrix.md`. The GDD owns design intent (AD-003). Audit rows S6, S16, A9 of `docs/specs/applications/cow/systems/draoihexworldecology/ecology-readiness-audit.md` override the system spec.
**Depends on:**
- DraoiHexWorldEcologySuccession Feature 4 (`SuccessionModule`, `SuccessionCommittedView`, `ISuccessionOutputObserver`, `QueueForcedTransition`, `QueueAcceleration`, `SuccessionCause.h`).
- Succession Features 1 to 3 (`SuccessionFields`, `SuccessionOutput` record types, `IsValidTransition`, `SuccessionData` rule and archetype tables).
- DraoiHexWorldEcology Feature 9 (`EcologyFieldOffer`, the ecology card and its HTML mockup gate, `IEcologyCardSection` and `EcologyModule::RegisterCardSection`, the section hook this feature plugs into, the shared hotkey table), Feature 5 (per-rule counters and condition results for a cell) and Feature 7 (`EcologyModule`).
- Built: `HydrologyFieldOffer` and the Hydrology `Debug/` folder as the pattern (`Cluiche/CoW/World/Hydrology/Debug/`), `Cluiche/CoW/Shared/Debug/SimCommandSet.h`, `Draoi/HexWorld/DraoiHexWorld/IHexWorldFieldOffer.h`, `Dia/DiaCellLayers/CellDetailRegistry.h`, DiaCellHistory (`CellHistoryRecorder::Emit`, `HistoryEvent`), DiaValueSchema, `SimQueryHostModule`, DiaObservation, `WorldSimNames.h` (`kSuccession`).

## Summary

The tools for looking at and poking biome succession. It reads committed state only and changes state only through the latch Feature 4 provides.

- **Four commands** through `CoW::Debug::SimCommandSet`: `cow.succession.inspect`, `transition`, `accelerate`, `rejections` (category `succession`, owner `SuccessionModule`).
- **Four layers** offered through `SuccessionFieldOffer : IHexWorldFieldOffer`, like Hydrology (A9): `succession.visual_state`, `succession.recovery_stage`, `succession.legacy_marker`, and rejected-this-band.
- **Detail rows** for one selected cell through `CellDetailRegistry` (S16): the cell's succession state and every applicable rule's counter and condition results.
- **A DiaCellHistory event** `cow.succession.transition` with payload `{cell, from, to, rule, source}` and a DiaValueSchema `kind: "event"` entry.
- **Metrics, profile scopes, logging on `ECO`, health.**
- **A card section** inside the ecology card (the mockup is Ecology Feature 9's).

It adds no behaviour to the resolver and nothing to the save.

## Goals

1. Each of the four layers is offered with a label, unit, ramp and range from the sidecar, re-read only when a band end commits.
2. A cell inspector answers "why is this cell like this and what could happen to it?" from committed values and static tables.
3. Every action is a command. The card posts the same commands (editor-actions rule). A typed command model is the one execution path.
4. A forced transition uses the real path: it is staged, resolved at ecology's next step 10 and published like a natural one. Its history event says it was forced.
5. Every transition and every rejection can be found afterwards: history events for transitions, a bounded rejection log for rejections.
6. Observable in the five DiaObservation pillars: profile scopes, trace zones, metrics, health, `ECO` logs.
7. Commands, layers, history, metrics and health exist in every configuration (EcologyTestbed's headless regression needs them in Release). The card section is `DIA_DEBUG` only.

## Non-Goals

- The ecology card, its mockup and its approval gate: Ecology Feature 9. This feature contributes a section and waits for that mockup.
- `ecology.succession_progress` (ecology's layer) and ecology's own commands, including `cow.ecology.records {action: reload}`.
- A second `IDebugDomain` (see Open Design Question 1).
- The rule file's contents and validation (Feature 1 and ecology).
- Calling `CellHistoryRecorder::Sample`. World Step's `HistoryDriverModule` samples.
- D4 narrative events. These are debug and history only.
- Any save or format change.

## Design

### Placement

All CoW adapters in `Cluiche/CoW/World/Ecology/Succession/Debug/` (new; namespace `CoW::Ecology`), mirroring `Cluiche/CoW/World/Hydrology/Debug/`:

| File | Role |
|---|---|
| `SuccessionCommand.h/.cpp` | Typed command model and parser (pure) |
| `SuccessionCommandSink.h/.cpp` | `ISuccessionCommandSink`: direct sink (sim, headless) and queued sink (module, live) |
| `SuccessionCommands.h/.cpp` | `SimCommandSet` registration and handlers |
| `RejectionLog.h/.cpp` | Bounded ring of rejection records (pure) |
| `SuccessionStats.h/.cpp` | Counts by pair, cells per state, stage counts (pure builder) |
| `SuccessionLayerSource.h/.cpp` | Float and category copies of the committed fields, `version()` |
| `SuccessionFieldOffer.h/.cpp` | `IHexWorldFieldOffer` for the four layers |
| `SuccessionCellDetails.h/.cpp` | `CellDetailRegistry` provider and the pure `ExplainSuccessionCell` |
| `SuccessionHistoryEvents.h/.cpp` | The `cow.succession.transition` emitter (an output observer) |
| `SuccessionMetrics.h/.cpp`, `SuccessionObservation.h/.cpp` | Metrics, health causes, log rate limits |
| `SuccessionCardSection.h/.cpp` | `DIA_DEBUG`: the section data and rows |

Fakes in `Cluiche/CoW/World/Ecology/Succession/Testing/`. Nothing is added to Draoi or Dia.

### Commands (4 names)

Registered through `SimCommandSet::RegisterAll` (all-or-nothing, own rollback) with `World::CommandName(World::kSuccession, verb)`, mandatory `SimHelpInfo` (description 1 to 256 chars, at most 16 `ValueParam`s), category `succession`, owner `SuccessionModule`, JSON-object arguments. A bad or unknown argument, a missing required field, an out-of-range value or an unknown cell returns `{"success":false,"error":"<field>: <why>","field":"<field>"}` and queues nothing. Replies stay under `kSimPayloadBytes` (16,384); lists carry `truncated: true` and the applied `limit`. Mutating commands reply `{"success":true,"queued":true,"message":"queued, effective at next band step 10", "effectiveDay": n}` (the kit's convention).

| Name | Kind | Arguments and reply |
|---|---|---|
| `cow.succession.inspect` | query | `cell` (optional index or `{q, r}`). Without a cell: totals since load (transitions by `from → to` pair, accepted and rejected counts, forced count), cells per visual state, cells per recovery stage, cells with a marker, count with acceleration above 1, data status. With a cell: the detail rows as JSON (see Detail rows) |
| `cow.succession.transition` | command | `cell`, `to` (biome id with the `Biome.` prefix). Forced, but **staging is still checked**. See Forced transitions |
| `cow.succession.accelerate` | command | `cell`, `archetype` (an id from the data's acceleration table, such as `verdant` or `farmer`), `active` (bool, default true). Calls `QueueAcceleration`; effective at the next ecology `Capture`. Lapses at the next Year tick unless refreshed (Feature 3 rule), which the reply says |
| `cow.succession.rejections` | query | `limit` (1 to 200, default 50), optional `cell`. The most recent rejections first, from the ring: `{cell, from, to, rule, source, reason, year}` |

The rule file and Succession's own data reload with ecology's `cow.ecology.records {action: reload}` (no separate command): Ecology Feature 9's command calls `EcologyModule::QueueRecordsReload()`, which re-reads ecology's four record files and calls the `IEcologyRecordsReloadHook` this module registered, i.e. `SuccessionModule::QueueDataReload()`, so `succession_data.json` and the succession sidecar reload in the same step (audit R7). This feature adds no code for it; AC 24 below asserts the chain.

**Forced transitions.** `transition` pre-checks against the **committed** biome with `SuccessionSimulation::IsValidTransition(from, to)` and replies with an error naming `to` when it is not a staging-valid target (so `Grassland → Forest` is refused at once). It also refuses `to` equal to the current biome and an unknown biome id. A valid request calls `SuccessionModule::QueueForcedTransition`. At the next band that runs step 10 the adapter merges it into the trigger list (rule `forced`, source `FORCED`) and the resolver stages it again (the biome may have changed since). A forced trigger that fails the second check lands in the rejection ring with reason `staging` and is logged. It is a normal transition otherwise: legacy deltas, marker, messages, subscribers.

**One path.** `SuccessionCommand` is parsed once. `ISuccessionCommandSink` has two implementations: the queued sink (module, live) and a direct sink bound to a `SuccessionSimulation&` (the headless runner and EcologyTestbed's scenario setup, which apply immediately between steps). The card posts the same JSON commands and never calls the module.

**Budget.** Four names of the per-PU sim-hosted budget (192 in code).

### Layers (A9, `IHexWorldFieldOffer`)

`SuccessionFieldOffer` offers four fields through the shared view like `HydrologyFieldOffer`, listed in `succession_view.json` (format `draoi.hexworld_view`, sidecar `cow.succession.layers`). Ids come from `World::LayerId(kSuccession, field)`; schema keys from `World::LayerSchemaKey`.

| Layer id | Source | Kind | Values |
|---|---|---|---|
| `succession.visual_state` | `visual_state` | category (4) | Normal, Stressed, Transitioning, Post-transition |
| `succession.recovery_stage` | `recovery_stage` | category (4) | None, Seeding, Establishing, Complete |
| `succession.legacy_marker` | `legacy_years_remaining` | float | years left, `0` to the longest marker range in `succession_data.json` |
| `succession.rejected` | the last band's rejections | category (2) | no, rejected this band |

- `SuccessionLayerSource` copies the committed arrays at band end into float or byte buffers (the committed view is already a copy), so the read callback never converts on the render path. `version()` is a commit counter and changes at band end only. A `count` mismatch writes zeros and logs once. Before a world is ready the offer is unavailable with a reason string and nothing draws.
- **Rejected layer.** It holds the cells that had a trigger rejected in the **most recent band that ran step 10**. Every band end replaces it, including a band with no rejections. The ring behind `cow.succession.rejections` is what keeps the longer history.
- The marker layer's legend also shows the marker type as a tooltip via the detail rows; the layer itself is the scalar years.
- Legend text, units, ramps, ranges, swatch colours and hotkeys are sidecar data in `Cluiche/Assets/CoW/Global/Ecology/Succession/succession_layers.schema.json` (`{"format":"dia.value_schema","version":1,"for":"cow.succession.layers", ...}`). The same file carries the `kind: "event"` entry (see History). The marker range is the same entry's `min`/`max`, which Feature 4's save also reads.
- **Hotkeys.** Taken, never reused: Weather `m t p r c k`; Hydrology `f u o g i n b v`; the camera keys `w a s d q e + -`, `Home`, arrows (the view config refuses them); plus whatever Ecology Feature 9 assigns. Free at the time of writing: `h j l x y z`. The plan's sidecar task picks from the free set after reading the ecology sidecar, and gives `succession.rejected` none. A clash logs a Warning and the later layer gets none.

### Detail rows (S16)

`SuccessionCellDetails` is registered as a detail provider with the shared view (`view.AddDetailProvider("Succession detail", ...)`, name different from the offer owner's), appears in the viewer's selection block for exactly one selected cell, and returns at most 64 rows. `ExplainSuccessionCell(committedView, successionData, ecologyView, cell)` is pure:

- **State:** biome (registry name), `visual_state`, `transition_seasons_remaining`, `last_transition` (from, to, year), the marker (type, years left), `recovery_stage`, `acceleration`, `pre_glacial_biome` (name or none).
- **Valid targets:** the staging row for this biome (names).
- **Rules that apply to this biome:** for each rule whose `from` matches the cell's biome (or its tag), `id`, `direction`, `source`, `to`, the **counter** (`ecology.succession_pressure` for this rule and cell, through Ecology Feature 5's accessor), and which leaf conditions pass (`n of m`, then one row per failing leaf with its field, operator, threshold and current value). Rules disabled by an absent slot are listed as `disabled`.
- **Last band:** whether a trigger was rejected for this cell and why.

No new behaviour; the rule results come from ecology (see Open Design Question 2).

### History

`SuccessionHistoryEvents` is an `ISuccessionOutputObserver` (Feature 4). At each band end it emits one DiaCellHistory event per accepted transition: type `cow.succession.transition`, group `Succession`, cell, payload

```json
{ "cell": 3120, "from": "Biome.Grassland", "to": "Biome.Scrub", "rule": "grassland_drought", "source": "DROUGHT" }
```

- `rule` is the `succession_rules.json` id, or `forced` for a debug transition. `source` is that rule's source, or `FORCED`. Recovery rules use `RECOVERY` (S6); the system spec's list (DROUGHT, FIRE, OVERGRAZE, DISEASE, DRYING, COLD, INUNDATION) plus `RECOVERY` and `FORCED` is the enum in the schema entry. Biome names are registry ids.
- **Validation criterion:** every emitted event carries a `rule` that exists in the loaded rules (or `forced`) and its matching `source`, and the schema entry validates. A rule unknown to the loaded file is a bug: the emitter logs an Error and still emits with the rule id as given.
- The `kind: "event"` DiaValueSchema entry (`cow.succession.transition`) lists the five fields with `source` as that enum; payload under 1 KB.
- **Cap.** At most **256** events per band end, in cell-index order. The excess is counted in `cow.succession.events_dropped` and one Warning is logged per band. (A Decade band at Large can transition more cells than the recorder should take in one commit.)
- The emitter never calls `Sample`. It keeps no state across worlds and resets on world change and load.

### Metrics and health

Metrics (`MetricInfo` on each; written **once per band end on SimPU**, SD-PERF-7; names from `World::MetricName(kSuccession, name)`):

| Metric | Kind | Meaning |
|---|---|---|
| `cow.succession.transitions` | counter | accepted transitions |
| `cow.succession.rejections` | counter | rejected triggers |
| `cow.succession.cells_stressed`, `cells_transitioning`, `cells_post_transition` | gauge | cells per non-normal visual state |
| `cow.succession.resolve_ms` | gauge | wall time of the last band's `Resolve` + `OnYear` + `OnSeason` |
| `cow.succession.events_dropped` | counter | history events past the cap |

Transitions "by pair" are in the `inspect` reply and the card, not metrics (a metric per pair would be unbounded).

**Health** extends Feature 4's reporter (`SuccessionCause.h`): Degraded when command registration or field-offer registration fails (naming the failing name) and when the rejection ring overflowed more than once in a band. Data faults are Feature 4's Failing causes and are surfaced on the card.

**Logs** (channel `ECO`, shared with ecology): accepted transitions Info (cell, from, to, rule, source); rejected triggers Info (cell, from, to, rule, `staging`/`duplicate`/`near_floor`); recovery stage changes Info; forced command accepted Info; forced command refused Warning naming the field. Per band, at most **16** Info lines of the first three kinds in total, then one line with the suppressed count (a Decade band can transition thousands of cells). Rule-table validation errors are logged by ecology at Error.

**Profile and trace.** `DIA_PROFILE_SCOPE` on the observer's work and on `ExplainSuccessionCell`; `DIA_TRACE_ZONE` on each command handler and on the observer. (`Resolve`, `OnYear` and `OnSeason` scopes are Feature 4's.)

### Card section (`DIA_DEBUG`)

`SuccessionCardSection` implements Ecology Feature 9's `IEcologyCardSection` (`SectionId()` = `succession`, `Order()` 100, `BuildSection(Json::Value&)`), registered with `EcologyModule::RegisterCardSection` in `DoStart` of the debug wiring and removed with `UnregisterCardSection("succession")` on stop. It produces the Succession section of the **ecology card** from a `SuccessionDebugStats` struct that is filled once per band end on SimPU (the same call that publishes ecology's own stats copy), so `BuildSection` only serialises that copy and never reads module state from another thread. Rows: transitions this run and the by-pair table; rejections and the last three reasons; cells per visual state; recovery stage counts; cells with acceleration; the last transition (cell, from, to, rule); data status and the health cause. It posts commands only (`transition` and `accelerate` take a cell from the viewer's selection). It has no overlay toggle (the viewer owns layers).

The layout is part of the ecology card mockup, owned and approved under Ecology Feature 9. **This feature's section task does not start until that mockup is approved.** The approval, when given, is recorded in Ecology Feature 9's spec; it is not asked again here.

## Public API

```cpp
namespace CoW::Ecology {
    // Registered by SuccessionModule when SimQueryHostModule is present.
    class SuccessionCommands {
    public:
        SuccessionCommands(SuccessionModule&, ISuccessionCommandSink&);
        bool Register(ISimCommandHost& host);          // all-or-nothing; false names the failing entry
        void Unregister();
    };

    class ISuccessionCommandSink {
    public:
        virtual ~ISuccessionCommandSink() = default;
        virtual SuccessionReply Forced(uint32_t cell, Draoi::HexWorld::BiomeIndex to) = 0;
        virtual SuccessionReply Accelerate(uint32_t cell, Dia::Core::StringCRC archetype, bool active) = 0;
    };

    SuccessionCellExplanation ExplainSuccessionCell(const SuccessionCommittedView&, const Draoi::HexWorld::Ecology::Succession::SuccessionData&,
                                                    const Draoi::HexWorld::Ecology::EcologyView&, uint32_t cell);

    class RejectionLog { /* ring of 256 {cell, from, to, rule, source, reason, year}; Push, Recent(limit, cell) */ };
    class SuccessionFieldOffer : public Draoi::HexWorld::IHexWorldFieldOffer { /* four fields */ };
    class SuccessionHistoryEvents : public ISuccessionOutputObserver { /* emits cow.succession.transition */ };
}
```

## Acceptance Criteria

### Commands
1. Exactly 4 names register (`cow.succession.inspect`, `.transition`, `.accelerate`, `.rejections`), each with non-empty help of at most 256 chars, category `succession`, owner `SuccessionModule`. A forced failure of the Nth registration (N = 1 to 4) leaves no names behind and reports Degraded naming the failing name. Names unregister on stop.
2. Each of these returns an error naming the field and queues nothing: unknown argument, missing `cell` or `to`, `cell` out of range, unknown biome id, `to` equal to the current biome, `to` not a valid staging target from the committed biome, unknown `archetype`, `limit` outside 1 to 200, non-boolean `active`.
3. `transition` with a valid request queues one forced trigger, replies that it is effective at the next band step 10 and names `effectiveDay`. At that band the biome changes, the legacy deltas apply, one `BiomeTransitionComplete` is published, and the history event has `rule: "forced"`, `source: "FORCED"`.
4. A forced transition that is valid at queue time but invalid at the band (the cell changed biome in between) is rejected by staging: no change, one entry in the rejection ring with reason `staging`, one log line.
5. `accelerate` queues the edit, applies it at the next ecology `Capture`, shows in `inspect` for that cell, and lapses at the next Year tick unless refreshed.
6. `inspect` without a cell returns the documented totals and matches the committed view (counts per visual state and per recovery stage equal a direct count of the arrays). With a cell it returns the same rows as the detail provider.
7. `rejections` returns the most recent first, honours `limit` and `cell`, sets `truncated` and stays under the reply cap. The ring holds 256 and drops the oldest.
8. The direct sink and the queued sink give identical simulation state after the same command list and the same steps (live-versus-headless equivalence, tested once). A full latch queue (Feature 4) is a clear error reply, not a drop.

### Layers
9. `SuccessionFieldOffer` offers the four fields (`succession.visual_state`, `.recovery_stage`, `.legacy_marker`, `.rejected`) with labels from the sidecar, categories with the documented values in order, and a not-ready reason before a world exists. `read` returns exactly the committed values; `version()` changes at band end only; a count mismatch writes zeros and logs once. Re-entry rebinds without a duplicate.
10. `succession.rejected` holds exactly the cells rejected in the most recent band that ran step 10 and is replaced (cleared if none) at every band end.
11. `succession_layers.schema.json` and `succession_view.json` validate with `dia validate schema`; every layer key equals `World::LayerSchemaKey` output; `min`/`max` exist for the float layer; the hotkey table has no clash with the Weather, Hydrology, camera or ecology keys and no duplicate. A config id with no offer logs an Error once; an offered field absent from the config is not registered.

### Detail rows and history
12. `ExplainSuccessionCell` on a hand-built grid with known state returns the documented rows: state, valid targets, applicable rules with counter and per-leaf results, and the last-band rejection; rows are at most 64; a cell outside any rule's `from` has no rule rows; a rule disabled by an absent slot is listed as disabled.
13. Detail rows register only for exactly one selected cell.
14. For N accepted transitions in a band, exactly N `cow.succession.transition` events are emitted at band end in cell-index order, each with `{cell, from, to, rule, source}`; `rule` exists in the loaded rules or is `forced`; `source` matches that rule's source (or `FORCED`, `RECOVERY`). Rejections emit none.
15. The `kind: "event"` schema entry lists the five fields and the `source` enum; payload under 1 KB.
16. More than 256 transitions in one band emit 256 and count the rest in `cow.succession.events_dropped`, with one Warning. The emitter resets on world change and load and never calls `Sample`.

### Metrics, health, logs
17. The seven metrics register with `MetricInfo` and are written only on SimPU, once per band end. `transitions` and `rejections` equal the band's record counts; the three gauges equal a direct count; `resolve_ms` is the last band's wall time; none is written for a discarded step.
18. Health: a registration failure (commands or offer) reports Degraded naming the entry; a ring overflow of more than one band's worth reports Degraded and clears the next clean band. Data-fault causes from Feature 4 stay Failing.
19. Info log lines for transitions, rejections and stage changes are capped at 16 per band with one suppressed-count line; a refused forced command logs a Warning naming the field.
20. `DIA_PROFILE_SCOPE` and `DIA_TRACE_ZONE` are present on the observer, `ExplainSuccessionCell` and each handler (checked with the observation-test harness).

### Card section
21. The card section's strings come from `SuccessionDebugStats`, not a cross-thread read. It has the by-pair table, rejection reasons, per-state and per-stage counts, acceleration count, the last transition and the data status; it posts commands only and has no overlay toggle.
22. In a Release build the commands, layers, history, metrics and health exist; the card section does not.
23. The ecology card mockup that contains the Succession section exists and its approval is recorded by Ecology Feature 9 before the card task starts.
24. **Hooks.** `SuccessionCardSection` registers through `RegisterCardSection` and unregisters on stop (a fake `EcologyModule` records both, with the id `succession`); `BuildSection` output appears in the ecology card state after the eight built-in sections. A fake `records reload` through `EcologyModule::QueueRecordsReload()` makes exactly one `SuccessionModule::QueueDataReload()` call (the reload-hook chain; no second code path in this feature).

## Files Touched

| File | Layer | Change |
|---|---|---|
| `Cluiche/CoW/World/Ecology/Succession/Debug/*` (everything in Placement) | CoW | New |
| `Cluiche/CoW/World/Ecology/Succession/Testing/*` | CoW | New: fakes (recording history sink, fake metric and health sinks, fake command host reuse `Kit/Testing/FakeSimCommandHost.h`) |
| `Cluiche/CoW/World/Ecology/Succession/SuccessionModule.h/.cpp` | CoW | Edit (Feature 4's file): owns the debug parts, attaches the observer, registers commands and offer |
| `Cluiche/Assets/CoW/Global/Ecology/Succession/succession_layers.schema.json`, `succession_view.json` | Assets | New: layer legends, the event entry, view config |
| `Cluiche/CoW/Tests/EcologySuccession/Test{SuccessionCommands,SuccessionCommandSink,SuccessionRejectionLog,SuccessionFieldOffer,SuccessionCellDetails,SuccessionHistoryEvents,SuccessionObservation,SuccessionCardSection,SuccessionLayerSidecar}.cpp` | Tests | New (`--layer cow`) |
| `Cluiche/CoW/CoW.vcxproj`, `Cluiche/CoW/Tests/CoWTests.vcxproj` (+ filters) | Build | Via `dia docs vcxproj-add` |
| The ecology card's section list (Ecology Feature 9's file) | CoW | One line to add the Succession section; owned by Ecology Feature 9 |

No Draoi or Dia file is added or edited. If a needed accessor is missing from the pure package (for example the per-rule condition results), stop and flag it.

## Binding Decisions

| ID | Decision | How this feature complies |
|----|----------|---------------------------|
| PD-004 | No STL in public APIs | Ring, plans, replies use Dia containers and fixed-capacity arrays |
| PD-011 to PD-014 | Draoi layer | All debug wiring is CoW (no debug domain or commands in Draoi) |
| AD-001 | Ask before Dia edits | None; the DiaCellLayers, DiaCellHistory, DiaValueSchema, sim-hosted and DiaObservation APIs are used as built |
| AD-003 | GDD owns design intent | Visual state and stage values follow A3; history `rule` and `source` follow the system spec |
| SD-PERF-7 | Telemetry budgets | Seven metrics, once per band end on SimPU; log lines capped per band; events capped |
| Sim-hosted name cap (192/PU) | Per-PU budget | 4 names, all-or-nothing |
| Editor-actions rule | Every tool action is a command | The card posts JSON commands; one execution path (AC 8) |
| PU boundaries are streams | No cross-PU mutex reads | The card reads a published stats struct |
| DFS-002 | `Run` reads only the captured copy | Nothing here touches the sim during a step; edits go through Feature 4's latch |
| A9, S6, S10, S16 | Field offer, `RECOVERY` source, Failing on data faults, detail rows | AC 9, 14, 18, 12 |

## GDD differences

None. The GDD's per-biome "inspector" is the shared view's detail provider (S16).

## Test Plan

TDD, RED then GREEN, `--layer cow`. Pure parts first on hand-built grids with known answers: command parser, ring, stats, `ExplainSuccessionCell`. Then the layer source and offer against a fake view, the history emitter against a recording sink, the command set against `FakeSimCommandHost` (including the forced Nth-registration failure), then module wiring and one equivalence test. Fakes reused: `Kit/Testing/FakeSimCommandHost.h`, `Draoi/HexWorld/DraoiHexWorldEcologySuccession/Testing/`, `HexWorldView` with fakes as in `TestHydrologyFieldOffer.cpp`.

| Test file | ACs |
|---|---|
| `TestSuccessionCommands.cpp` | 1 to 3, 5 to 7 |
| `TestSuccessionCommandSink.cpp` | 4, 8 |
| `TestSuccessionRejectionLog.cpp` | 7, 10 |
| `TestSuccessionFieldOffer.cpp` | 9, 10, 11 |
| `TestSuccessionCellDetails.cpp` | 12, 13 |
| `TestSuccessionHistoryEvents.cpp` | 14, 15, 16 |
| `TestSuccessionObservation.cpp` | 17 to 20 |
| `TestSuccessionCardSection.cpp` | 21, 22, 23 |
| `TestSuccessionLayerSidecar.cpp` | 11 (data half) |

Scoped runs: `dia run googletest --layer cow --filter="<Suite>*" --shards 2`; add `:*SimCommandSet*:*ParamCommand*` for command registration and `:*HexWorldView*` for the offer and detail provider. Feature-wide `*Succession*` once at verification.

## Open Design Questions

1. **A card section or a card of its own?** The system spec names a `SuccessionDebugDomain`; the brief and the feature table put Succession inside the ecology card mockup. This spec chooses a section, which needs Ecology Feature 9 to offer a section hook. If you want a separate card, add a thin `IDebugDomain` over the same stats struct and a second mockup.
2. **Who explains a rule for a cell: decided.** Ecology Feature 5 exposes the counter accessor and a per-leaf explain built on DiaCondition's DIA_DEBUG `EvaluateLeaves` (user-approved Dia edit, audit U9, owned by DiaRules counter-rules). Release builds show `n of m` plus the counters.
3. **What does "rejected this band" mean across band sizes?** A Year band's step 10 replaces the Season band's rejection layer, so a Season rejection is gone from the layer after a Year step. The ring and `rejections` keep the history. If designers want the layer to accumulate over a year, the replacement rule is one change in `RejectionLog`.

## Status

**Status:** `Approved` (2026-12-18, user, batch approval U12). Plan: [succession-debug.plan.md](succession-debug.plan.md) (Not Started). The card section task waits on the ecology card mockup (Ecology Feature 9).
