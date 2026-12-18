# Feature Spec: DraoiHexWorldEcology Debug & Tools

**Parent:** @docs/specs/applications/cow/systems/draoihexworldecology/draoihexworldecology.md (Feature 9)
**Status:** Approved (2026-12-18, user, batch approval U12)
**Design source:** GDD `C:\GitHub\DesignDocs\COW\Output Docs\GDD\08_SystemsDeepDive\A1_Ecology\A1_AuthoringDebug.md` (§1 overlays, §2 inspector and Why panel, §4 causal trace, §7 console, §8 metrics) and the parent's "Debug, tuning and editing", "Events and summaries", "Change ledger" and "Logging" sections. Decisions U1, U3, U4 and A9, A11 of @docs/specs/applications/cow/systems/draoihexworldecology/ecology-readiness-audit.md. The GDD owns design intent (AD-003).
**Depends on:**
- DraoiHexWorldEcology Features 1 to 5 and 10, 11 (package: `EcologyParameters`, records, `EcologySimulation`, `EcologyLedger`, `GetLastEvents`, reservoirs, `SetIsolated`, `StepCell`).
- Feature 7 (`EcologyModule`, `EcologyStage`, `EcologyEntry` queue, `EcologyMessages.h`, base health reporter) and Feature 8 (save participant; `params_hash`). Referred to by name.
- Feature 12 (presets; the edit primitives over `RestoreCommitted`, see Design "Edits").
- Built CoW: kit `CoW::Debug::SimCommandSet`, `ParamCommandHelper`, `RecordsCommandHelper` (`Cluiche/CoW/Shared/Debug/`), `WorldSimNames.h`, Weather and Hydrology `Debug/` folders (the patterns), `HexWorldViewHost`, asset-bundle `IWorldAssetParticipant`.
- Built Dia: DiaCellLayers (`CellDetailRegistry`), DiaCellHistory (`CellHistoryRecorder`, `EventLog`), DiaValueSchema, `SimQueryHostModule`, `DiaDebugDomainRegistry`, DiaObservation.

**Consumed by:** EcologyTestbed (hosts the view, runs the commands), DraoiHexWorldEcologySuccession Feature 5 (adds 4 commands, layers and card rows beside these), HexWorldInspector (reads the cause events), FullWorldTestbed (R5 metric `band_ms`).

## Summary

Everything a developer uses to look at and poke the ecology: 15 sim-hosted `cow.ecology.*` names (command model first, one execution path), a live-only panel card, cell layers offered through `EcologyFieldOffer`, three overlays, per-cell detail rows with the ledger, history events (cause events plus seven event types), the asset-bundle pack and start-state participants, metrics, health, logs and profiling.

It mirrors Hydrology Debug (`hydrology-debug.md`, built in `Cluiche/CoW/World/Hydrology/Debug/`). It reads committed state only. It changes state only through the queue Feature 7 provides, applied at `Capture`. The card layout is a mockup gate: the mockup is built and approved before any card code.

## Goals

1. All 15 commands exist as a typed model (`EcologyCommand`) with a parser and two sinks (queued, direct), so the panel, the console and the headless runner share one path.
2. Layers: every shipped ecology field, one layer per producer, pool, detritus, species and functional-group tag, offered through `EcologyFieldOffer : IHexWorldFieldOffer` and re-read only after a band commit.
3. Three overlays (migration arrows, runs, clusters) with a primitive cap.
4. A cell inspector (detail rows, at most 64) with the cell's ledger by cause.
5. History: cause events per band, seven event types, default tracked layers; no per-week totals event.
6. A card that shows what the ecology is doing and what is switched off (the disabled-rule list, U1).
7. `EcologyPackParticipant` (kind `ecology`) and `EcologyStartStateParticipant` (kind `ecology_start`), wired in `cow_main.diaapp`.
8. Observable: five DiaObservation pillars.
9. Nothing here adds state to the `cow.ecology` save format.

## Non-Goals

- The stage, the pinned-climate controls and scenario walkthrough (EcologyTestbed). The card shows the input source; the pinned-climate sliders are the testbed's card section (see Open Design Question 3).
- Succession's four commands, layers and rows (Succession Feature 5). This feature leaves room: the command set is 15 names here; Succession's 4 are separate registrations.
- Calling `CellHistoryRecorder::Sample`. `HistoryDriverModule` samples after every stage commits.
- A `preset` command. The 15 names are fixed by the parent; presets are applied by the headless runner and the testbed (Feature 12).
- Hydrology and Weather debug (built).
- In-game time-series charts (HexWorldInspector).
- Performance gates (Feature 4). Step cost is reported.

## Design

### Placement

CoW adapter only, `Cluiche/CoW/World/Ecology/Debug/`, namespace `CoW::Ecology`, mirroring `Cluiche/CoW/World/Hydrology/Debug/`. The parent lists `EcologyFieldOffer` among package parts; Hydrology built its offer in CoW and the audit (A9) says follow Hydrology, so it is a CoW class here (see Open Design Question 4 on the parent line). Nothing is added to `Draoi/HexWorld/DraoiHexWorldEcology/` by this feature.

Parts: `EcologyCommand` (typed model, parser), `EcologyCommandSink` (queued, direct), `EcologyCommands` (registration, handlers), `EcologyEdit` (pure edit application), `EcologyLayerSource`, `EcologyFieldOffer`, `MigrationOverlayPlan`, `RunsOverlayPlan`, `ClustersOverlayPlan` and the three `Ecology*HexOverlay` classes, `ExplainEcologyCell`, `EcologyCellDetails`, `CauseEventBuilder`, `EcologyHistoryEvents`, `EventRing`, `FlowGraphJson`, `EcologyPackParticipant`, `EcologyStartStateParticipant`, `EcologyMetrics`, `EcologyObservation`, `EcologyDebugStats`, `EcologyDebugDomain` (`DIA_DEBUG`), `EcologyDebugSeams` (wiring). Fakes in `Cluiche/CoW/World/Ecology/Testing/`.

Layers, commands, history, metrics, health and participants compile in all configurations (FullWorldTestbed's headless regression needs them in Release). The `IDebugDomain`, the card and the overlay draw are `DIA_DEBUG` only.

### Command model

`EcologyCommand` is a tagged struct (one verb enum and the verb's validated fields). `ParseEcologyCommand(const Json::Value&, verb, const EcologyResolvers&, EcologyCommand& out, ParseError& err)` validates once. Resolvers are injected (cell count and grid width, node and species id lookup, biome registry, cause names, the layer-schema ranges), so the parser is pure.

`IEcologyCommandSink` has two implementations: `QueuedSink` (live: pushes an `EcologyEntry` on the stage queue, applied inside `Capture`) and `DirectSink` (headless runner and EcologyTestbed setup: applies to an `EcologySimulation&` at once, between steps). Handlers never touch the simulation except through a sink or a committed read.

**Rules for every command.**
- Arguments are a JSON object. A bad or unknown argument, a missing required field, a wrong type, an out-of-range value or an unknown id returns `{"success":false,"error":"<field>: <why>","field":"<field>"}` and queues nothing; a Warning is logged.
- `cell` is an index, or `{q, r}` resolved on the grid; off-grid is an error.
- Mutations are **queued and applied at the next `Capture`**. The reply is `{"success":true,"queued":true,"message":"queued, effective at next Capture","effectiveDay":D,"visibleDay":V}` (the kit fills the days for `params`; the others use the same day provider). A full queue (128) is an error, not a drop.
- Replies stay under 12,288 bytes (the reply cap is `kSimPayloadBytes` 16,384). A list that is longer sets `"truncated":true` and a `next` cursor.
- Registration is all-or-nothing through `SimCommandSet`. Each entry has mandatory `SimHelpInfo` (description 1 to 256 chars, category `ecology`, owner `EcologyModule`, at most 16 `ValueParam`s). Each handler opens with `DIA_TRACE_ZONE`.

| # | Name | Kind | Arguments | Reply (success) | Errors (each names the field) |
|---|---|---|---|---|---|
| 1 | `params` | command | `action` `set\|get\|list\|reload\|save_defaults`; `key`, `value` | the kit's shapes (`ParamCommandHelper("ecology", file)`) | unknown action or key, value out of the sidecar range, init-only key on `set` (refused with a Warning, nothing queued), `save_defaults` outside a dev build, queue full |
| 2 | `records` | command | `action` `list\|reload` | `list`: ids per file (species, flow nodes, succession rules, event-catalogue clusters). `reload`: calls `EcologyModule::QueueRecordsReload()` (Feature 7), which queues the four ecology record files (`species.json`, `flow_graph.json`, `succession_rules.json`, `event_catalogue.json`, audit R7) to reload together at the next `Capture` through `RecordsCommandHelper`, and calls every registered records-reload hook, so `SuccessionModule::QueueDataReload()` re-reads `succession_data.json` and the succession sidecar in the same reload. U3 pool rates are in `flow_graph.json`, so they reload here | unknown action; at apply, a bad file keeps the previous records, health Failing naming file, record and field; the next good reload clears it |
| 3 | `ledger` | query | `cell`; `cause` (optional); `limit` 1 to 64 (32) | `{band, rows:[{target, cause, delta}], truncated}` sorted by `abs(delta)` desc, then target, then cause; `target` is a node id or `state` | cell missing or off-grid, unknown `cause`, `limit` outside 1 to 64. Before the first band: `rows:[]` |
| 4 | `cause` | query | `limit` 1 to 100 (20); `since` (event seq); `group` (region id); `layer` | `{events:[{seq, week, band, group, layer, cause, delta, cells:[{q, r, delta}]}], next}`; newest last | unknown `layer` or `group`, `limit` outside 1 to 100 |
| 5 | `set_field` | command | `cell`, `field`, `value` | queued | `field` not editable (derived, static or state fields; use `set_ecology_state`), unknown id, `value` outside the field's sidecar `min`/`max`, non-finite |
| 6 | `set_species` | command | `cell`, `species`, `juvenile`, `adult` (at least one) | queued; `warnings` if the species cannot live in that cell's habitat | unknown species, none of the two values, value outside [0, 1] |
| 7 | `paint` | command | `target` `cell\|brush\|selection`; `cell`, `radius` 0 to 8 (brush); `what` `field\|species\|biome`; `field`+`value`, `species`+`juvenile`+`adult`, or `biome` | queued; `cells` = number painted | bad `target`, empty selection, more than 4,096 cells, unknown biome, the `set_field` and `set_species` errors. A biome paint re-initialises the cells (the per-cell initialiser, a clean start for that biome) |
| 8 | `set_ecology_state` | command | `cell`, `state` `thriving\|stable\|stressed\|collapsed`, `recovering` (false) | queued; sets state, streak 0 and health to the middle of the state's band | unknown state, a water cell with a state the aquatic rule does not allow |
| 9 | `isolate_cell` | command | `cell`, `enabled`; or `enabled:false` alone to clear all | `{isolated: n}` | `cell` missing when `enabled` is true |
| 10 | `step_band` | command | `band` `season\|year\|decade\|century`; `cell` (optional); `count` | Whole grid: queued, the band runs inside `Capture` after the normal due bands (count 1 to 4). With `cell`: `StepCell(cell, band)` run `count` times (1 to 100) at `Capture` | `cell` not isolated ("call isolate_cell first"), `count` out of range, band not allowed with `cell` (century) |
| 11 | `ignite` | command | `cell`, `intensity` 0.1 to 1.0 (0.9) | queued: an ignition request the next Season band's fire pass consumes (Feature 4) | cell not land, `intensity` out of range. A cell with no fuel is accepted with a `warnings` note |
| 12 | `apply_transition` | command | `cell`, `to` (biome id), `legacy` (false) | queued; `{resolverPresent}`. Calls `ApplyBiomeTransition(cell, to, LegacyDelta)`; legacy deltas are zero unless a resolver supplies them. Publishes the usual transition message | unknown biome, `to` equal to the current biome |
| 13 | `find_events` | query | `type`, `since_week`, `cell`, `limit` 1 to 200 (50) | `{events:[...], truncated}` from the module's `EventRing` (512 events, newest kept) | unknown `type` (one of: `cell_changed`, `threshold_crossed`, `recolonized`, `seasonal_arrival`, `seasonal_departure`, `run_spawned`, `run_blocked`, `succession_triggered`), `limit` out of range |
| 14 | `flow_graph` | query | `section` `summary\|nodes\|edges\|order\|warnings\|rules\|clusters` (summary); `from`, `limit` | summary: counts by node kind, trophic order, warnings, disabled rules (name, rule id, missing slot). Other sections page with `next:{from}` | unknown `section`, `from` past the end |
| 15 | `seasonal` | command | `action` `get\|set_ready\|force_arrival\|force_departure`; `species`; `mass` | `get`: per seasonal species the reservoir ring, ready cohort, present or away. Others queued | unknown or non-seasonal species, `mass` outside [0, cap], a visitor-only action on a run species |

**Edits.** `set_field`, `set_species`, `paint`, `set_ecology_state` and the start-state replay share `ApplyEcologyEdit(EcologySimulation&, const EcologyEdit&, const EcologyParameters&)` (pure, CoW `Debug/EcologyEdit.*`). It takes a copy of the committed fields, writes the edit, clamps, and calls `RestoreCommitted`. It never touches a field a step owns outside `Capture`. Edits are recorded in a cumulative sparse `EcologyEditSet` (per cell: field values, species values, biome), which the start-state participant captures. A re-`Initialise` clears it. Feature 12's preset fills use the same primitives (see Open Design Question 5).

### Layers

`EcologyFieldOffer : IHexWorldFieldOffer` (copy of `HydrologyFieldOffer`: fixed `Binding[]` so ids are stable, `ReadThunk`/`VersionThunk`, `SetDimensions`, `Rebind`, `Revision`). The offer count is fixed per compiled graph and rebuilt on `Rebind` (new world or records reload), bumping `Revision()`; the cap is 128 offers. Group `Ecology`. SimPU only; unavailable with a reason string until a world is ready.

| Layer id | Kind | Source |
|---|---|---|
| `ecology.state` | category (4) | `ecology_state` converted to float at commit |
| `ecology.health`, `ecology.seed_bank`, `ecology.water` | continuous | the field |
| `ecology.producers_total` | continuous | tag sum over producer nodes, built at commit (default tracked) |
| `ecology.producer.<id>`, `ecology.detritus.<id>`, `ecology.nutrient.<pool>` | continuous | the node array, one per node |
| `ecology.soil_fertility` | continuous | the `ecology.nutrient.soil` source (alias, one buffer) |
| `ecology.group.<tag>` | continuous | functional-group density, built at commit (`ecology.group.herbivore` default tracked) |
| `ecology.species.<id>` | continuous | juvenile + adult, built at commit |
| `ecology.pressure.<field>` | continuous | `prey_scent`, `predator_scent`, `dragon_scent`, `carrion_scent`, `water_gradient` |
| `ecology.transient.<field>` | continuous | `ash`, `fire_intensity`, `drought_stress`, `disease_load` |
| `ecology.succession_progress` | continuous | `GetSuccessionProgress(cell)` per cell, built at commit |

- `EcologyLayerSource` owns the commit-time buffers only for derived layers; float node arrays are read straight from the committed copy. `version()` is the **band commit counter**: ecology fields change only when a band ran, so a non-band week changes nothing. A `count` mismatch writes zeros and logs once. Before a world is ready nothing is offered or drawn.
- **Ids.** `World::LayerId` accepts only snake case, and node ids contain dots (`producer.grass`). This feature adds `World::EcologyLayerId(kind, local)` and `World::EcologyLayerSchemaKey(kind, local)` to `Cluiche/CoW/Shared/WorldSimNames.h` (CoW edit, tested in `TestWorldSimNames`). `local` is the part of the node id after its kind prefix and must be snake case, or the layer is skipped with an Error and health Degraded.
- **Labels and ranges.** Fixed layers have entries in `cow.ecology.layers/<field>`. Per-node layers share one template entry per kind (`producer`, `detritus`, `nutrient`, `species`, `group`, `pressure`, `transient`) with a ramp and `min`/`max`; the label is the node record's `label` (or its id). See Open Design Question 2.
- Hotkeys come from the sidecar. Taken, never reuse: Weather `m t p r c k`, Hydrology `f u o g i n b v`, the camera keys (`w a s d q e + -`, `Home`, arrows). Free: `h j l x y z`. Provisional: `ecology.state` h, `ecology.health` j, `ecology.producers_total` l, `ecology.group.herbivore` x, overlay migration y, overlay runs z; the plan's spike fixes the table.
- `ecology_view.json` (`draoi.hexworld_view`, sidecar `cow.ecology.layers`) lists the fixed layers and the kinds; per-node layers are listed by kind and expanded from the compiled graph. A field offered but absent from the config is not registered; a config id with no offer logs an Error once.

### Overlays (`IHexWorldOverlay`, `DIA_DEBUG`, off until toggled)

Each is a pure plan plus a thin overlay class (the Hydrology pattern), recomputed only on a version change, capped by `max_primitives` (config `ecology_overlay`, default 4,000, validated; over the cap a Warning once per world). `IDebugDraw::DroppedCount()` is respected: the overlay logs once when the frame dropped primitives.

- `ecology.migration`: arrows from the last Season band's net migration flows (Feature 4 exposes per-cell, per-direction outflow). Per cell the top **3** directions; then the strongest `max_primitives` arrows by `(flow desc, cell asc, direction asc)`; cells below `min_flow_fraction` (0.05) of the strongest flow are skipped. Length and colour from the sidecar ramp and scale. Deterministic.
- `ecology.runs`: run fronts (cells holding run-species mass this Season, drawn along the river order) and spawning cells (from Feature 11's last-run record).
- `ecology.clusters`: the last band's event clusters (from `GetLastEvents()`), one outline per cluster coloured by catalogue type, the anchor cell marked.

### Detail rows and the ledger

`ExplainEcologyCell(sim, params, cell)` (pure) returns a fixed-capacity explanation; `EcologyCellDetails` registers it as the view's detail provider named `"Ecology detail"` (it must differ from the offer owner's name). Rows are called only for exactly one selected cell, **at most 64 including section rows**. Row budget:

| Section | Cap | Content |
|---|---|---|
| Identity and state | 6 | biome, ecology state, health, streak, recovering, role |
| Inputs | 6 | water, temperature, snow, inundated, river flag, passability reason |
| Producers | 6 | each producer biomass |
| Nutrients | 6 | each pool and detritus node |
| History and transients | 6 | `years_since_fire`, `drought_years`, `years_low_herbivore_inflow`, `ash`, `fire_intensity`, `disease_load` |
| Succession | 4 | the three highest counters and the rule that is closest to firing |
| Groups | 6 | each functional-group total |
| Species | 8 | juvenile and adult for the expanded group (up to 4 species), then "+N more" |
| Ledger | 6 | this cell's six largest ledger rows by `abs(delta)` (`target: cause delta`) |

The **expanded group** is the group with the highest total in the cell. `ecology_view.json` tweakable `detail.expand_group` (a tag or `auto`) pins one. Values go through `RowValue` with schema keys so the view formats units. A cell with no data (water cell) shows only the sections that apply. The full ledger is the `ledger` command.

### History

`EcologyHistoryEvents` emits from the stage's commit observer (the Hydrology and Weather `SetCommitObserver`), through an injected `IEcologyEventSink` (production wraps `CellHistoryRecorder::Emit(HistoryEvent{type, group, cell, payloadJson, text})`; tests record). It never calls `Sample`. Detection state lives on SimPU and is not saved; after a load the next band re-announces.

| Type | When | Payload (compact JSON, camelCase, under 1 KB) |
|---|---|---|
| `cow.ecology.cause` | Each band, per region and tracked layer, the top `cause_events_per_region` (3, param) ledger causes. Group = the region | `{group, layer, cause, delta, cells:[{q,r,delta}]}` with the top `cause_cells_per_event` (8) contributors |
| `ecology.cluster` | Each cluster of `EcologyThresholdCrossed` | `{type, anchor, cells}` |
| `ecology.recolonized` | Each recolonization | `{cell, species}` |
| `ecology.seasonal_arrival`, `ecology.seasonal_departure` | Each arrival and departure | `{species, mass, edges}`, `{species, massOut, stragglers}` |
| `ecology.run_spawned`, `ecology.run_blocked` | Each spawn and block | `{species, cells, mass}`, `{species, cell, mass}` |
| `ecology.succession_triggered` | Each trigger | `{cell, to, source, accepted}` |

- `CauseEventBuilder` (pure) maps a tracked layer to ledger targets (`producers_total` to producer growth, grazing, wilt, fire and trampling; a group layer to births, deaths by cause and migration of that group's species) and returns the top causes. Ties break by cause id.
- **Caps:** per type per band at most 16 events (cause events: 256 per band, largest first); the excess is counted in `cow.ecology.events_dropped`. Each type has a `kind: "event"` entry in `ecology_layers.schema.json` with its payload fields, or the recorder logs a Warning per type in Debug.
- **Default tracked layers:** `kDefaultTrackedEcologyLayers` = `ecology.producers_total`, `ecology.group.herbivore`, `ecology.state`, `ecology.health`. The testbed posts `cells.history.track` with them. Other layers are opt-in.
- **Aggregates:** every registered layer gets world and region aggregates automatically (min, mean, max). Group totals are the `ecology.group.<tag>` aggregates. The **state distribution** is not a layer aggregate (a category layer has a min, mean and max of the index only), so it is on the card, in the world-board summary (Feature 7) and as metrics. There is no per-week totals event (the Hydrology D8a rule).
- `EventRing` keeps the last 512 events (any type, including `cell_changed`, which is **not** a history event) for `find_events`.

### Pack and start-state participants

Both are CoW classes handed out by `EcologyModule` through `IWorldAssetParticipantProvider` (pattern `HydrologyPackParticipant`). `cow_main.diaapp` gets two entries in the `HexWorldAssetBundleModule` `participants` list: `{ "kind": "ecology", "module": "EcologyModule" }` and `{ "kind": "ecology_start", "module": "EcologyModule" }`.

- **`EcologyPackParticipant`** (kind `ecology`, pack format `draoi.ecology_params`): `Apply(rawPart)` applies a sparse pack through the stage's `ApplyPack`, lenient and atomic (unknown key dropped with a warning, out-of-range clamped with a warning, wrong format or constraint failure refuses the whole pack, init-only keys stored and deferred with one Warning). `Capture()` returns a diff pack of the live parameters against the sidecar defaults. `IsReady(rev)` is true once the module is initialised for that revision.
- **`EcologyStartStateParticipant`** (kind `ecology_start`, no pack format): `Apply` replays the saved edit set through `ApplyEcologyEdit` after `Initialise`. `Capture()` returns `{"cells":[...]}`, the cumulative `EcologyEditSet` (the shape `StartStateSaver` reads). Start states are saved with `cow.world.startstate.save_as` (baked terrain only) to `Global/Ecology/StartStates/<id>.ecostate.json`, envelope `draoi.ecology_start`. A re-`Initialise` clears the set.

### Card (`DIA_DEBUG`, live-only)

`EcologyDebugDomain : IDebugDomain`, registered with `VisualDebuggerModule::RegisterDomain`; `GetDescription()` at most 80 characters; accent from `DebugGroupAccents`. The shape is Weather's card contract (`headline`, `status`, `sections`, `footer`; precedent `draoihexworldweather/mockups/weather-card-v1.html` and `Cluiche/CoW/World/Weather/Debug/WeatherDebugDomain.h`), declaring `uses` of `world`, `clock`, `health`, `viewer` (registered once by CoWTestbedHost). The card renders only from an `EcologyDebugStats` copy the module publishes on SimPU once per applied commit (no cross-thread read of module state). It posts commands only, has no overlay toggle (the viewer owns overlays) and no `step_ms` row (it is in `health`).

Sections, in order:
1. **Now**: season, year, cell count, state distribution (four counts with bars), nutrient total with this band's books (in, out, error).
2. **Groups**: group totals (one row per tag).
3. **Inputs**: Weather, Hydrology and Succession each `present` or `defaulted/absent`.
4. **Flow graph**: node counts by kind, trophic order (top and bottom), warnings.
5. **Seasonal**: per seasonal species the reservoir (ready cohort), present or away.
6. **Disabled rules (U1)**: each rule disabled for a missing slot (rule id, slot), with a count chip; empty text "none disabled".
7. **Last band**: per-pass CPU of the last band (from `GetLastProfile()`).
8. **Tools**: parameters with sidecar ranges (post `cow.ecology.params`), tracked-layer shortcuts, "reload records" (posts `records reload`).

**Add-on card sections (hook).** Other features add sections to this card through `IEcologyCardSection` (CoW, declared here, in `Debug/EcologyCardSection.h`; Succession Feature 5 implements it):

```cpp
class IEcologyCardSection {
public:
    virtual ~IEcologyCardSection() = default;
    virtual Dia::Core::StringCRC SectionId() const = 0;    // "succession"
    virtual uint32_t Order() const = 0;                    // appended after the eight built-in sections, ascending, ties by id
    virtual void BuildSection(Json::Value& out) const = 0; // SimPU, once per applied commit, from the add-on's own stats copy; the result is stored in EcologyDebugStats
};
// EcologyModule::RegisterCardSection(IEcologyCardSection*) / UnregisterCardSection(StringCRC id); at most 8; a duplicate id replaces with one Warning
```

`GetJSONState` renders the stored section objects verbatim and never calls an add-on from the debug thread. A section with no registration is simply absent (the Inputs section already says whether Succession is present). Section layout belongs to the mockup (the same single approval).

Status chips: input sources, Succession present, parameter source; banner for Failing. Footer: world, params, layers, cmds. **The HTML mockup is the gate**: `docs/specs/applications/cow/systems/draoihexworldecology/mockups/ecology-card.html` is built first, the user approves it, the approval is recorded here and not asked again, and only then is `EcologyDebugDomain` built. Succession Feature 5 shares this mockup.

### Instrumentation

- **Profile:** `DIA_PROFILE_SCOPE` on `EcologyLayerSource` commit build, `CauseEventBuilder::Build` and each overlay plan. The per-step scope is Feature 4's.
- **Trace:** `DIA_TRACE_ZONE` per command handler, per event detection and per overlay plan.
- **Metrics** (`MetricInfo` each; written once per applied band step on SimPU, SD-PERF-7; the base owns `step_ms` and `discarded_steps`): `cow.ecology.band_ms` (gauge, total CPU of the last band step; FullWorldTestbed R5), `cow.ecology.cells_thriving`, `.cells_stable`, `.cells_stressed`, `.cells_collapsed` (gauges), `cow.ecology.events_last_band` (gauge), `cow.ecology.books_error` (gauge, the nutrient conservation error from Feature 10), `cow.ecology.events_dropped` (counter).
- **Health** (cause codes on the base reporter): Failing on a record or parameter fault naming file, record and field (R1) and on a non-finite nutrient total; Degraded on a rejected layer, overlay, command or participant registration (naming the entry), on `books_error` over tolerance (clears after a clean band), and on a per-node layer skipped for a bad id.
- **Logs** (`ECO`): Info on layers, commands and participants registered, records reloaded, pack applied; Warning on a rejected command, a hotkey clash, an overlay truncated, a layer skipped, a history event type with no schema entry, a book breach (rate-limited to one per simulated year with a count); Error on a registration failure or non-finite total.

### Wiring

Debug wiring has many must-call setters (the Hydrology plan lesson: module wiring missed `SetDayProvider`, `SetSidecarIO`, `SetRecordTracker`, `SetEventConfig`). So all seams are fields of one `EcologyDebugSeams` struct: command host, simulation source, stage queue, parameter file, `ParamCommandHelper` day provider and sidecar IO, `RecordsCommandHelper` reload, list, enqueue and health callbacks, history recorder and region ids, value schema, selection source, layer source, metrics, health sink, stats sink, biome registry. `EcologyDebug::Attach(seams)` returns a list of missing seams and attaches nothing unless the list is empty; `EcologyModule` reports Degraded naming them. A test fails if a field is added to the struct and not validated.

## Public API

```cpp
namespace CoW::Ecology {
    extern const Dia::Core::StringCRC kDefaultTrackedEcologyLayers[4];

    enum class EcologyVerb : uint8_t { Params, Records, Ledger, Cause, SetField, SetSpecies, Paint, SetEcologyState,
                                       IsolateCell, StepBand, Ignite, ApplyTransition, FindEvents, FlowGraph, Seasonal };
    struct EcologyCommand;                                   // verb + validated fields
    bool ParseEcologyCommand(const Json::Value&, EcologyVerb, const EcologyResolvers&, EcologyCommand&, ParseError&);

    class IEcologyCommandSink { public: virtual ~IEcologyCommandSink() {}
        virtual SinkResult Apply(const EcologyCommand&) = 0; };   // QueuedSink, DirectSink

    class EcologyCommands {                                  // 15 names through SimCommandSet
    public:
        static const uint32_t kCommandCount = 15;
        EcologyCommands(EcologyStage&, IEcologyCommandSink&);
        bool Register(Debug::ISimCommandHost&);  void Unregister();
        const char* FailedEntryName() const;
    };

    bool ApplyEcologyEdit(Draoi::HexWorld::Ecology::EcologySimulation&, const EcologyEdit&,
                          const Draoi::HexWorld::Ecology::EcologyParameters&, EditError&);

    class EcologyFieldOffer : public Draoi::HexWorld::IHexWorldFieldOffer { /* as HydrologyFieldOffer */ };
    EcologyCellExplanation ExplainEcologyCell(const Draoi::HexWorld::Ecology::EcologySimulation&,
                                              const Draoi::HexWorld::Ecology::EcologyParameters&, uint32_t cell);
    class EcologyPackParticipant;  class EcologyStartStateParticipant;   // IWorldAssetParticipant
    class EcologyDebugDomain;                                              // DIA_DEBUG
}
namespace CoW::World {
    Name EcologyLayerId(const char* kind, const char* local);          // WorldSimNames.h
    Name EcologyLayerSchemaKey(const char* kind, const char* local);
}
```

New messages: none. Edited: `EcologyModule` (owns the debug parts, hands out the two participants, `GetParticipant`, `RegisterCardSection`/`UnregisterCardSection`), `EcologyStage` (commit observer, queue entry kinds for edit, force-band, records reload and seasonal, see assumptions), `WorldSimNames.h`, `cow_main.diaapp`.

## Acceptance Criteria

### Command model
1. `ParseEcologyCommand` accepts a valid request for each of the 15 verbs and rejects, naming the field and producing no command: an unknown argument, a missing required field, a wrong type, `cell` out of range or `{q, r}` off the grid, an unknown node, species, biome, cause, layer or region id, a value outside its range (`limit`, `radius`, `count`, `intensity`, `mass`, field `min`/`max`), an unknown `action`, `band`, `section`, `state` or `type` (table-driven over all verbs).
2. Exactly 15 names register through `SimCommandSet`, each with help of 1 to 256 characters, category `ecology`, owner `EcologyModule` and at most 16 params. A forced failure of the Nth registration (N = 1 to 15) leaves no names behind and reports Degraded naming the entry. Names unregister on stop.
3. Every mutation queues, is effective at the next `Capture` and not before, and the reply says so with `effectiveDay` and `visibleDay`. A full queue is an error reply, not a drop.
4. Every reply is under 12,288 bytes; longer lists set `truncated` and a `next` cursor that continues without gaps or repeats.
5. `QueuedSink` and `DirectSink` produce identical simulation state after the same command list and the same steps (tested once over all mutating verbs).

### Per-command behaviour
6. `params`: `set`, `get`, `list`, `reload`, `save_defaults` work through `ParamCommandHelper`; `set` accepts what `ParameterFile::Set` accepts and rejects what it rejects; `set` on an init-only key (the refusal list is Feature 7's, read and not copied) is refused with the key named, nothing queued and a Warning; `reload` and a pack accept init-only keys, which are named as deferred in the reply.
7. `records`: `list` returns ids for the four ecology files (species, flow nodes, succession rules, catalogue clusters). `reload` of a changed pool rate in `flow_graph.json` (U3) changes the nutrient rates at the next band with no re-`Initialise`. A reload that changes the node set replies that structure changes take effect at the next `Initialise`. A bad file keeps the previous records, reports Failing naming file, record and field, and a later good reload clears it. With a fake `IEcologyRecordsReloadHook` registered, one `records reload` calls its `QueueDataReload()` exactly once; a changed `event_catalogue.json` takes effect at the next band with the others.
8. `ledger` returns the last band's rows for a cell sorted as specified, honours `cause` and `limit`, and returns empty rows before the first band.
9. `cause` returns events newest last with a working `since` cursor, filters by `group` and `layer`, and returns the same events the history recorder received.
10. `set_field` and `set_species` write the value, clamp it, and are rejected for derived, static and state fields (naming the field). `set_species` on a species that cannot live in that habitat is accepted with a `warnings` note.
11. `paint` covers brush (radius 0 to 8), selection and single cell for field, species and biome; refuses an empty selection and more than 4,096 cells; a biome paint re-initialises exactly the painted cells and no others.
12. `set_ecology_state` sets state, streak 0 and health inside the state's band; the next band's hysteresis does not flip it on the same step.
13. `isolate_cell` marks and clears cells; `step_band` with `cell` refuses a non-isolated cell and otherwise runs `StepCell` `count` times touching only that cell; without `cell` it runs the band after the normal due bands inside `Capture`.
14. `ignite` queues an ignition request the next Season band consumes (one fire spreads from that cell on a hand-built fuel grid); a non-land cell is refused.
15. `apply_transition` calls `ApplyBiomeTransition` with zero legacy deltas, resets the cell's counters, and replies `resolverPresent`; an unknown biome or the same biome is refused.
16. `find_events` returns events of each of the eight types from the ring, filtered, with `limit` and `truncated`; the ring keeps the newest 512.
17. `flow_graph`: `summary` returns node counts by kind, the trophic order, warnings and the disabled-rule list; each other section pages with `next`.
18. `seasonal`: `get` returns the ring, ready cohort and present or away per seasonal species; `set_ready` sets the ready cohort; `force_arrival` and `force_departure` act at the next Season band; a non-seasonal species is refused.

### Layers, overlays, details
19. `EcologyFieldOffer` offers every layer in the table (one per node, tag and species of the compiled graph), group `Ecology`, with a not-ready reason; ids and schema keys come from `WorldSimNames`; a node id that cannot form a snake-case layer id is skipped with an Error and health Degraded; the offer count never exceeds 128.
20. `EcologyLayerSource` reads exactly the committed values (derived layers match a hand computation of tag sums, group density, species density and `succession_progress`); `version()` changes on a band commit and not on a non-band week; a `count` mismatch writes zeros and logs once; stage re-entry and records reload rebind with no duplicate offer.
21. The sidecar `ecology_layers.schema.json` and `ecology_view.json` validate with `dia validate schema`; every fixed layer has `min`, `max` and a label; `ecology.state` is an enum with four swatches in state order; the hotkey table has no clash with Weather, Hydrology or the camera keys and no duplicate; a field offered but absent from the view config is not registered.
22. `MigrationOverlayPlan` keeps the top 3 directions per cell, skips flows under `min_flow_fraction`, never exceeds `max_primitives`, keeps the strongest by the stated order, is deterministic, and recomputes only on a version change. `RunsOverlayPlan` and `ClustersOverlayPlan` draw exactly the run and cluster cells of a planted state. Invalid `ecology_overlay` config is rejected naming the key, defaults used. Over the cap a Warning is logged once per world.
23. The three overlay classes draw only when enabled and available, start disabled, draw nothing before a world is ready (recording `FakeDebugDraw`), are `DIA_DEBUG` only, and log once when `DroppedCount()` is above zero.
24. `ExplainEcologyCell` matches hand values on a hand-built cell for every section; the detail provider emits rows only for exactly one selected cell, at most 64 including section rows, expands the highest-total group (or the pinned `detail.expand_group`), and shows the six largest ledger rows by `abs(delta)`.

### History and participants
25. `cow.ecology.cause` events: on a planted ledger the top 3 causes per region per tracked layer are emitted with the top 8 contributors, payload under 1 KB, group = region; a Season band's causes survive a following Year step; no more than 256 per band, the excess counted in `events_dropped`.
26. Each of the seven other event types is emitted once per occurrence on planted state, capped at 16 per type per band; each of the eight types has a `kind: "event"` schema entry; `cell_changed` is not emitted as a history event but is in the `EventRing`; no per-week totals event exists (negative test).
27. `kDefaultTrackedEcologyLayers` is exactly the four named layers; tracking them with `cells.history.track` succeeds and other layers stay untracked.
28. `EcologyPackParticipant`: `Apply` of a sparse `draoi.ecology_params` pack applies atomically (unknown key dropped, out-of-range clamped, each with a warning; wrong format or constraint failure refuses the whole pack and changes nothing); `Capture` returns a diff pack that re-applies to the same parameters; packs merge.
29. `EcologyStartStateParticipant`: edits made through `set_field`, `set_species`, `paint` and `set_ecology_state` appear in `Capture()` as `{"cells":[...]}`; after a fresh `Initialise`, `Apply` of that capture reproduces the edited state bit-identically; a re-`Initialise` clears the set; the saved file loads through `StartStateManager::Load`.
30. `cow_main.diaapp` lists both participants and the asset-bundle wiring resolves them (kinds `ecology` and `ecology_start` present, not absent).

### Card, instrumentation, wiring
31. The mockup `ecology-card.html` exists and its approval is recorded in this spec before the card task starts.
32. `EcologyDebugStats` carries everything the card shows (including the disabled-rule list and per-species reservoirs); `GetJSONState` renders only from it; the description is at most 80 characters, the accent a `DebugGroupAccents` constant, `uses` is `world`, `clock`, `health`, `viewer`, there is no overlay toggle and no `step_ms` row; section order is as listed; the disabled-rule section lists each rule from a planted U1 case and says "none disabled" otherwise.
33. The eight metrics register with `MetricInfo`, are written only on SimPU once per applied band step, and equal their sources (`band_ms` the last band's CPU, state counts sum to the land plus water cell count, `books_error` the Feature 10 error).
34. Health: a record fault is Failing naming file, record and field; a non-finite nutrient total is Failing; a books error over tolerance is Degraded and clears after a clean band; any registration failure is Degraded naming the entry.
35. The books Warning is emitted at most once per simulated year with a suppressed count.
36. `EcologyDebug::Attach` with any seam missing attaches nothing and names every missing seam; a test enumerates the struct's fields against the validation list.
37. In a Release build the layers, commands, history events, metrics, health and participants exist; the domain, card and overlay draw do not.
38. **Card section hook.** With a fake `IEcologyCardSection` registered, `BuildSection` is called on SimPU once per applied commit and its object appears after the eight built-in sections in `GetJSONState` (ordered by `Order()`, ties by id) with no call from another thread; unregistering removes it; a duplicate id replaces with one Warning; a ninth section is refused with a Warning; with none registered the card is the eight sections.

## Files Touched

| File | Layer | Change |
|---|---|---|
| `Cluiche/CoW/World/Ecology/Debug/*` (everything in Placement, including `EcologyCardSection.h`) | CoW | New |
| `Cluiche/CoW/World/Ecology/Testing/*` | CoW | New: fake sim-query host that can fail the Nth registration, recording event sink, metric and health sinks, `FakeDebugDraw` reuse |
| `Cluiche/Assets/CoW/Global/Ecology/ecology_layers.schema.json` | Assets | New: layer labels, ramps, ranges, hotkeys, `ecology.state` enum, eight `kind: "event"` entries |
| `Cluiche/Assets/CoW/Global/Ecology/ecology_view.json` | Assets | New: `draoi.hexworld_view`, sidecar `cow.ecology.layers`, tweakables, `ecology_overlay` block |
| `docs/specs/applications/cow/systems/draoihexworldecology/mockups/ecology-card.html` | Docs | New (plan task, user visual gate) |
| `Cluiche/CoW/Shared/WorldSimNames.h` | CoW | Edited: `EcologyLayerId`, `EcologyLayerSchemaKey` |
| `Cluiche/CoW/World/Ecology/EcologyModule.*`, `EcologyStage.*` (Feature 7) | CoW | Edited: owns the debug parts, `GetParticipant`, commit observer, queue entry kinds, `RegisterCardSection`/`UnregisterCardSection`; `records reload` calls the existing `QueueRecordsReload()` |
| `Cluiche/Assets/CoW/cow_main.diaapp` | Assets | Edited: two participant entries |
| `Cluiche/CoW/Tests/Ecology/TestEcologyCommands.cpp`, `TestEcologyEdit.cpp`, `TestEcologyLayers.cpp`, `TestEcologyFieldOffer.cpp`, `TestEcologyOverlays.cpp`, `TestEcologyCellDetails.cpp`, `TestEcologyHistoryEvents.cpp`, `TestEcologyParticipants.cpp`, `TestEcologyObservation.cpp`, `TestEcologyDebugDomain.cpp`, `TestEcologyDebugWiring.cpp` | CoW tests | New (`--layer cow`) |
| `CoW.vcxproj`, `CoWTests.vcxproj` (+ filters) | CoW | Via `dia docs vcxproj-add` |

No Dia or Draoi file is added or edited. If a task finds it needs one, it stops and flags.

## Binding Decisions

| ID | Decision | How this feature complies |
|----|----------|---------------------------|
| PD-004 | No STL in public APIs | Commands, plans, explanations use Dia containers and fixed-capacity arrays; strings are `String64`/`String256` |
| PD-011 to PD-014 | Draoi layer: no debug-domain wiring in Draoi | All debug is CoW |
| AD-003 | GDD owns design intent | Commands, overlays and the Why panel follow GDD A1 Authoring and Debug; deviations below |
| SD-PERF-7 | Telemetry cost budgets | Eight metrics, once per applied band step on SimPU; overlays capped |
| Sim-hosted name cap (192 per PU) | Per-PU budget | 15 names, all-or-nothing |
| Editor-actions rule | Every tool action is a command; the card calls the same commands | The card posts JSON commands only; AC 5 proves one execution path |
| PU boundaries are streams | No cross-PU mutex reads | The card reads a published stats struct (AC 32) |
| DFS-002 | `Run` reads only the captured copy | Mutations apply inside `Capture`; reads are committed state |
| U1 | Disabled rules shown on the card | Section 6 of the card, `flow_graph summary` |
| U3 | Pool rates tuned through `records reload` | Command 2, AC 7 |
| U4 | Draoi pre-approval covers the new packages only | No Draoi file touched here |
| A9 | Offer layers through `IHexWorldFieldOffer` | `EcologyFieldOffer` |
| A11 | Board writes belong to Feature 7 | The state distribution reaches the board there, not here |

## GDD differences

| GDD | This spec |
|---|---|
| Console names `a1.apply_drought`, `apply_fire`, `introduce_species`, `remove_species`, `force_migration`, `trigger_extreme_weather`, `force_succession_check`, `clear_pressure_fields`, `advance_season`, `force_breeding_check`, `guardrails_enabled` | Not shipped (parent's 15 names). `ignite` covers fire, `set_species` covers introduce and remove, `step_band` covers advancing, drought and weather belong to Weather and Hydrology, `apply_transition` stands in for the succession check. Revisit if the testbed misses one |
| `set_year_quality` | Not an ecology field (C6); the pinned-climate year scale is Feature 12 and the testbed |
| Cell inspector "tick trace" per step | Replaced by the ledger by cause (last band) and the cause events |
| Time-lapse replay, sparklines, neighbour compare, charts | DiaCellHistory and HexWorldInspector own them; this feature supplies layers and events |
| Species browser, competition and predation graphs, breeding calendar | Covered by `flow_graph` (read-only) and the card's graph summary; graph visualisers are future work |
| Metrics dashboard (species diversity, endangered species counts) | Eight metrics here; diversity and endangered counts are derivable by HexWorldInspector from the species layers and are not metrics |
| Overlay for dragon territory | Dragon scent is a pressure layer; a territory overlay waits for step 9 |

## Test Plan

TDD per the project rule, pure parts first with hand-built grids and fakes. Order: `EcologyCommand` parse table, `ApplyEcologyEdit`, direct and queued sinks and the equivalence test, `ExplainEcologyCell`, `CauseEventBuilder`, the overlay plans, `EcologyLayerSource` and `EcologyFieldOffer`, event emission with a recording sink, participants, metrics and health, command registration with the forced-failure fake host and handlers, the wiring-seams test, then the card from the stats struct.

Scoped `--layer cow --filter="*Ecology*"` (narrower per task, see the plan). One feature-wide run in the verification task. `SLOW_` tests: none here. No mutation checks. Layer goldens are Feature 12's. The exhaustive pass and the observation scan are explicit plan tasks. Cell data is checked from data, never screenshots.

| Test file | ACs |
|---|---|
| `TestEcologyCommands.cpp` | 1 to 18 (parse, registration, handlers, sink equivalence) |
| `TestEcologyEdit.cpp` | 10 to 13, 29 |
| `TestEcologyFieldOffer.cpp`, `TestEcologyLayers.cpp` | 19 to 21 |
| `TestEcologyOverlays.cpp` | 22, 23 |
| `TestEcologyCellDetails.cpp` | 24 |
| `TestEcologyHistoryEvents.cpp` | 25 to 27 |
| `TestEcologyParticipants.cpp` | 28 to 30 |
| `TestEcologyDebugDomain.cpp` | 31, 32 |
| `TestEcologyObservation.cpp` | 33 to 35, 37 |
| `TestEcologyDebugWiring.cpp` | 36 |

## Open Design Questions

1. **What does `records reload` do when the node set changes?** Rates, edge parameters and species values can apply at the next `Capture`. A changed node set changes array shapes, the node palette and saved state. This spec makes structural changes wait for the next `Initialise` (the reply says so) and keeps the running records. The alternative is to refuse the reload. Decide with Feature 7, which owns `EcologyEntry`.
2. **How do per-node layers get labels and ranges?** DiaValueSchema entries are static, but a new node is meant to be a data change. This spec uses one template entry per node kind and the record's `label`. If DiaValueSchema cannot take a per-node label at run time, the shipped nodes get explicit entries and a new node needs a sidecar line (a weaker data-only promise).
3. **Where do the pinned-climate controls live?** EcologyTestbed says the card (`EcologyDebugDomain`) has them, but the 15-name set has no command to post them and the testbed decided against `cow.ecologytestbed.climate.*`. This spec leaves them to the testbed's own card section. If the testbed wants them on this card, the card needs a "Climate" section the host fills.
4. **Is `EcologyFieldOffer` a package class or a CoW class?** The parent's Placement and Public Interfaces put it in the package; Hydrology and Weather built theirs in CoW, and this spec does the same (no Draoi file is touched). The parent line should be changed on approval.
5. **Where do edit primitives live?** `ApplyEcologyEdit` is CoW here. Feature 12's preset fills need the same writes headless and build first, so they use `RestoreCommitted` directly. If the Draoi SimRunner ecology adapter needs edits too, the primitives move to the package (covered by U4) and both features use them.

## Status

**Status:** `Approved` (2026-12-18, user, batch approval U12).

Plan: [ecology-debug.plan.md](ecology-debug.plan.md) (not started).
