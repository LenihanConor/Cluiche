# Feature Spec: DraoiHexWorldEcology Event Detection

**Parent:** @docs/specs/applications/cow/systems/draoihexworldecology/draoihexworldecology.md (Feature 6)
**Status:** Approved (2026-12-18, user, batch approval U12)
**Design source:** GDD `A1_Ecology/A1_TechnicalSpec.md` §10 (Event Threshold FSMs, CHANGE-022), §11 (changed-cell publish), §14 (Interface Contract, CHANGE-051 additions), §15.4; `A1_TuningParameters.md` §12 (event constants); `A1_EdgeCaseMatrix.md` §1 (extinction and recolonization). Conflict C13 in `draoihexworldecology-gdd-conflicts.md`. System spec section "Events and summaries".
**Depends on:** Ecology Feature 1 (`LoadReport`, `CompositeCellFields`, species/graph tables, `EcologyParameters`), Feature 2 (`EcologyFields`, the `ecology` slot, `EcologySimulation` shell, `HexTopology` access), Feature 4 (band scheduler and the lifeboat pass that raises recolonization), Feature 5 (the triggers that fill `EcologySuccessionTriggered`). Built code: `Dia/DiaCondition/ConditionExpr.h`, `Draoi/HexWorld/DraoiHexWorld/WorldCellFields.h`, `Dia/DiaPathfinding/HexNeighbours.h`.

## Summary

The package side of ecology events. Each `Run` that steps at least one band ends with an **event pass**. It builds one `EcologyEvents` container holding:

- **clusters**: connected cells past a threshold, from a data catalogue (drought front, predator wave, disease bloom ship);
- **recolonizations**: lifeboat foundings that took (C13);
- **cell changes**: cells whose ecology state or biome changed during the Run;
- **seasonal records**: arrival, departure, run spawned, run blocked (written by Feature 11);
- **succession triggers**: every trigger, accepted or not (written by Feature 5).

`EcologySimulation::GetLastEvents()` returns the committed container. Feature 7 turns it into bus messages, Feature 9 into DiaCellHistory entries. This feature defines the data and detection only: no messages, no publishing, no history.

```
Run (due bands) ──► F4 lifeboats ─► pending recolonizations ┐
                ──► F5 step 10  ─► succession triggers      ├─► EcologyEvents (working)
                ──► F11 S1      ─► seasonal records         │        │ Commit
                ──► end of Run: change set + clusters ──────┘        ▼
                                                           GetLastEvents() (committed)
```

## Goals

1. Clusters are connected components (hex, 6 neighbours) of cells that satisfy a catalogue entry's condition, at least `min_cells` large. A single cell never raises a cluster (C13).
2. The catalogue is data: adding a cluster type is a records edit.
3. Detection is deterministic: the same state gives the same events in the same order, at any executor.
4. One container, one order, one owner. Other features append through its methods and never keep their own event lists.
5. Detection is cheap: at most 1 ms at Large for the three shipped entries (ballpark; reported, not a gate).

## Non-Goals

- **Messages and publishing** (`EcologyThresholdCrossed`, `EcologyCellChanged`, ...): Feature 7. **History events and `find_events`**: Feature 9 (it keeps its own recent-event ring; this container is last Run only).
- **Dragon Kill Field and herd migration tokens** (GDD §10): dragon step 9 and Layer 2 are not built here.
- **Regional or global extinction events** (EdgeCaseMatrix §1.2, §1.3): the world summary's group totals (Feature 7) carry that signal; D4 derives the event. No event type is added here.
- **Naming and display of events** (D4).
- **Onset suppression** (raise a persistent cluster only once): see Open Design Question 1. Today a cluster is re-raised every evaluation, as the GDD does.

## Design

### The container

```cpp
enum class SeasonalEventKind : uint8_t { Arrival, Departure, RunSpawned, RunBlocked };

struct ClusterEvent    { Dia::Core::StringCRC type; uint32_t anchorCell; uint32_t cellCount; uint32_t firstCell; /* into clusterCells */ EcologyBand band; };
struct CellChange      { uint32_t cell; EcologyState state; EcologyState prevState; BiomeIndex biome; BiomeIndex prevBiome; };
struct Recolonization  { uint32_t cell; NodeIndex species; float mass; };
struct SeasonalEvent   { SeasonalEventKind kind; NodeIndex species; float mass;     // Arrival: placed; Departure: mass_out; Spawned: adults spawned; Blocked: held back
                         float stragglers; uint32_t cell;                           // Departure: stragglers mass; Blocked: the stopping cell
                         uint32_t firstCell, cellCount; };                          // into seasonalCells: Arrival entry cells, Spawned spawn cells
struct SuccessionTriggered { uint32_t cell; BiomeIndex to; /* kNoBiome = marker-only */ SuccessionSource source; bool accepted; };

class EcologyEvents {
public:
    void Clear();                                            // keeps capacity
    void AddRecolonization(uint32_t cell, NodeIndex species, float mass);              // Feature 4, pending (see below)
    void AddSeasonal(const SeasonalEvent&, const uint32_t* cells, uint32_t cellCount);  // Feature 11
    void AddSuccessionTriggered(const SuccessionTriggered&);                           // Feature 5
    // Read side
    const DynamicArray<ClusterEvent>&       Clusters() const;      const uint32_t* ClusterCells(const ClusterEvent&) const;
    const DynamicArray<CellChange>&         Changes() const;
    const DynamicArray<Recolonization>&     Recolonizations() const;
    const DynamicArray<SeasonalEvent>&      Seasonal() const;      const uint32_t* SeasonalCells(const SeasonalEvent&) const;
    const DynamicArray<SuccessionTriggered>& SuccessionTriggers() const;
    uint32_t DroppedClusters() const;                              // over `max_clusters_per_entry`
};
```

- **Lifetime.** Cleared at the start of every `Run`, including weeks with no due band (then it stays empty). It describes the last Run only. It is never saved and never feeds back (like the ledger). After a load it is empty; the next Run fills it normally.
- **Working and committed.** The working container is filled during `Run`. `Commit()` swaps it into the committed slot that `GetLastEvents()` reads (the same two-copy rule as `GetView()`).
- **Order (fixed, for determinism).** `Changes` by cell index. `Clusters` by (catalogue index, anchor cell). `Recolonizations` in the order the lifeboat pass appends, which is cell-index order. `Seasonal` in species node order, then kind order Departure, Arrival, RunBlocked, RunSpawned within one species (the order Feature 11 appends). `SuccessionTriggers` in cell-index order (Feature 5's guarantee).
- **Capacity.** Arrays are reserved at `Initialise` from the map size (changes: cell count; clusters: `max_clusters_per_entry` per entry). Growth past that is allowed but each growth logs once at Warning on channel `ECO`.

### Cell changes

At the start of a Run that has a due band, copy the `ecology_state` and `biome` arrays into two scratch `uint8_t` arrays (2 × cell count bytes; allocated once). At the end of the Run compare them with the working arrays. Every cell with a different state or biome gets one `CellChange` carrying old and new values. A cell that changed and changed back inside one Run is **not** reported (compare ends, not intermediate values). This is the GDD's "changed cells after tick completes", one record per changed cell (CHANGE-022). `recovering` flag changes are not events.

### Recolonization (C13)

Feature 4's lifeboat pass (Decade) and legacy recolonization (Century, step 11) found a population in a Collapsed land cell. For each founding they call `events.AddRecolonization(cell, species, mass)`, which stores a **pending** record. At the end of the Run, before the cluster pass, `FinalizeRecolonizations(const EcologyFields&)` keeps a pending record only if the species still has `juvenile + adult > 0` in that cell (the founding **took**: it was not starved or eaten in the later steps of the same Run) and drops the rest. Order is unchanged. The extinction floor (guardrail 2) and seasonal arrivals are not recolonizations; they log at Info only.

GDD A1 §14 lists `RECOLONIZATION` as an `EventThresholdCrossed` type. The spec's `EcologyRecolonized{cell, species}` is the defined shape (C13); this feature produces the record and does not also emit a cluster of that type.

### Cluster catalogue

The system spec put the catalogue in the params sidecar. **That cannot work**: sidecar values are `Float`, `Int`, `Bool` or `Enum` (`Dia/DiaAttribute/AttributeSchema.h:41`, `enum class AttributeKind`), and there is no list-of-objects value. The catalogue is therefore a **records file**, like the flow graph and succession rules (the same decision U3 took for pool rates):

- File `Global/Ecology/event_catalogue.json`, envelope `cow.event_catalogue`, loaded as raw `Json::Value` through a package validator, fail loudly (R1), reloaded by `records {action: reload}` and `FileWatcher` in dev builds.
- Catalogued in `WorldAssetKinds.h` with one new row (kind `cow.event_catalogue`, owner `DraoiHexWorldEcology`, path `Global/Ecology/event_catalogue.json`) and a `PathStore` path. This feature owns that row and its `TestWorldAssetKinds.cpp` assertion. The array size is Feature 1's final count (it fixes the ids and adds `flow_graph.json`, audit A7) plus this row; Succession Feature 1 adds its own two rows (`succession_data`, `succession_params`), so each feature increments the size by its own rows and the test asserts the whole table, not a bare count.
- `EcologyBand` (`Draoi::HexWorld::Ecology::EcologyBand {Season, Year, Decade, Century}`) is the band type used here; Feature 2 owns it (audit R3).
- Reload: `records {action: reload}` (Feature 9) re-reads this file together with `species.json`, `flow_graph.json` and `succession_rules.json` (and Succession's data through `SuccessionModule::QueueDataReload`), swapped at the next `Capture` (R7).
- The GDD constants (`DROUGHT_WATER_THRESHOLD`, `MIN_DROUGHT_SPREAD`, ...) become entry fields. They are not sidecar params.

Entry shape:

```json
{ "format": "cow.event_catalogue",
  "clusters": [
    { "id": "event.drought_front", "band": "Season", "min_cells": 5,
      "where": { "op": "and", "args": [
          { "op": "==", "slot": "biome",   "field": "tag.land", "value": true },
          { "op": "<",  "slot": "ecology", "field": "water",    "value": 0.2 } ] } },
    { "id": "event.predator_wave", "band": "Year", "min_cells": 4,
      "where": { "op": ">", "slot": "ecology", "field": "group.large_predator", "value": 0.65 } },
    { "id": "event.disease_bloom", "band": "Year", "min_cells": 3,
      "where": { "op": ">", "slot": "ecology", "field": "disease_load", "value": 0.5 } } ] }
```

| Field | Type | Rule |
|---|---|---|
| `id` | string | unique; becomes `StringCRC` `type` of the event; a CRC collision between two ids fails the load |
| `band` | `Season` \| `Year` \| `Decade` \| `Century` | the entry is evaluated on a Run where that band is due, once, at the end of the Run |
| `min_cells` | int >= 2 | below 2 a "cluster" would be a single cell (C13); the load fails |
| `where` | `ConditionExpr` JSON | evaluated per cell with the cell cursor over the working-field composite (below) |
| `max_clusters` | int, optional | cap per evaluation, default `max_clusters_per_entry` (64) |

Shipped values are the GDD defaults (`DROUGHT_WATER_THRESHOLD` 0.2 / `MIN_DROUGHT_SPREAD` 5, `PREDATOR_WAVE_DENSITY_THRESHOLD` 0.65 / `MIN_PREDATOR_WAVE_SPREAD` 4, `DISEASE_BLOOM_THRESHOLD` 0.5 / `MIN_DISEASE_BLOOM_SPREAD` 3). Drought is Season band because `water` is a Season mean; predator density and `disease_load` change at the Year steps (5 to 7), so those two are Year band.

**Validation (R1, load fails, health Failing):** missing or duplicate `id`; unknown `band`; `min_cells` < 2; `where` fails `ConditionExpr::LoadFromJson`; a leaf names an unknown field in a registered slot (`ConditionExpr::Validate(const IConditionContext&, ...)`). **Disabled, not failed (U1):** an entry whose leaf names a slot that is not registered is disabled with one Warning and listed on the card. `group.large_predator` must exist as a functional-group tag in the shipped species; Task 3 tests that the shipped catalogue validates against the shipped roster.

```cpp
struct ClusterEntry { Dia::Core::StringCRC id; EcologyBand band; uint32_t minCells; uint32_t maxClusters; Dia::Condition::ConditionExpr where; bool disabled; };
struct EventCatalogue { DynamicArray<ClusterEntry> clusters; };
bool LoadEventCatalogue(const Json::Value&, const Dia::Condition::IConditionContext& fields, EventCatalogue& out, LoadReport& report);
```

### Cluster detection

Run once per enabled entry whose band is due, at the end of the Run, after the change set.

1. **Mask.** For cells `0..N-1` in order, set `mask[c] = entry.where.Evaluate(ctx)` with `ctx.SetCell(c)`. `ctx` is a `CompositeCellFields` built over the **working** fields (see Cross-feature needs). The scan is serial (the context has a cursor).
2. **Components.** Scan cells in index order. For an unvisited masked cell, flood fill over `HexTopology::NeighbourAt(cell, 0..5)` with an explicit stack and a `visited` scratch array (one `uint8_t` per cell, reused). The first cell found is the **lowest index in its component**, so it is the deterministic `anchorCell`. `kNoCell` neighbours are skipped (hard edges, no wrap, C10).
3. **Emit.** A component with `cellCount >= min_cells` becomes a `ClusterEvent`; its cells are sorted ascending and appended to `clusterCells`. Components beyond `max_clusters` are counted in `DroppedClusters()` and logged once (Warning).
4. Clusters of one entry come out in anchor order because components are discovered in index order.

Cluster cell lists are read through `GetLastEvents()` (`ClusterCells(event)`). Cost: `entries × cells` condition evaluations per due Run. The `WorldCellFields` lookup is a linear scan over at most 128 registered fields, so three entries at Large (about 20k evaluations) is expected to cost well under 1 ms; AC17 measures it. If it does not (Open Design Question 2), the fallback is to resolve each leaf's `FieldReader` once at load.

### Public API (indicative)

```cpp
namespace Draoi::HexWorld::Ecology {
    // EcologySimulation additions (Feature 2's class):
    const EcologyEvents& GetLastEvents() const;                       // committed
    const EventCatalogue& GetEventCatalogue() const;
    // Internal, called by the scheduler (Feature 4) at the end of Run:
    void DetectEvents(EcologyBand highestDueBand);                       // FinalizeRecolonizations, change set, clusters
    bool LoadEventCatalogue(const Json::Value&, const Dia::Condition::IConditionContext&, EventCatalogue&, LoadReport&);
    EcologyRecords::eventCatalogue;                                   // member added next to species, graph, rules
}
```

### Cross-feature needs (recorded, not designed here)

- **Feature 2** `RegisterCellFields` must be callable for a **given** `EcologyFields` (working or committed), so the sim can build a second composite over the working copy for detection and for Feature 11's spawn conditions. The `ecology` slot must offer `ecology.water`, `ecology.disease_load` and `ecology.group.<tag>` (sum of juvenile plus adult over consumers carrying the tag).
- **Feature 4** calls `AddRecolonization` from its lifeboat and legacy passes and `DetectEvents` once at the end of each Run, after step 12 and after Feature 5's resolver output.
- **Feature 1** owns `LoadReport`, the disabled-on-absent-slot helper the catalogue loader reuses, and the `WorldAssetKinds` array size.

## Acceptance Criteria

### Container
- AC1. `Clear()` empties every array and keeps capacity (no allocation on the next fill of the same size).
- AC2. A Run with no due band leaves `GetLastEvents()` empty; the previous Run's events are gone after it.
- AC3. Events are filled in `Run` and visible through `GetLastEvents()` only after `Commit()`; `Step()` and `Capture`/`Run`/`Commit` give identical containers.
- AC4. The container is not saved and a load leaves it empty.

### Clusters
- AC5. Five connected cells with `water < 0.2` raise one `event.drought_front` with `cellCount` 5; four connected cells raise none (`min_cells` 5).
- AC6. `anchorCell` is the lowest index in the component, for a component whose cells wrap rows (odd-q columns) and for one touching the map edge.
- AC7. Two components of one entry give two events, ordered by anchor; two entries give events ordered by catalogue index.
- AC8. Connectivity is 6-neighbour hex: two cells that touch only through a missing neighbour (hard edge) are not joined; no wrap across the map edge.
- AC9. `ClusterCells` is ascending, has exactly `cellCount` entries, and every cell passes `where`.
- AC10. Predator wave and disease bloom raise on the Year band only; drought front on the Season band, including a Season that is also a Year boundary (evaluated once).
- AC11. `max_clusters` is honoured: the excess is counted in `DroppedClusters()`, the first clusters by anchor are kept.
- AC12. Detection gives identical events with `SerialExecutor` and 1, 3 and 17 ranges (the pass is serial, but the state it reads is not).

### Change set, recolonization, containers
- AC13. A cell whose state changed, one whose biome changed, and one whose both changed each give exactly one `CellChange` with correct old and new values; a cell that changed and returned within the Run gives none; unchanged cells give none.
- AC14. A lifeboat founding that survives the Run gives one `Recolonization`; a founding whose species is gone by the end of the Run is dropped; order is cell-index order.
- AC15. `AddSeasonal` and `AddSuccessionTriggered` store records with their cell lists unchanged and in call order; `SeasonalCells` returns exactly the cells passed.

### Catalogue
- AC16. The shipped `event_catalogue.json` loads against the shipped roster and graph with no warnings and has three entries with the GDD constants.
- AC17. Detection of the three shipped entries at Large (6,656 cells, Release) is measured and reported (ballpark target 1 ms).
- AC18. Each validation fault fails the load naming file, entry and field: missing `id`, duplicate `id`, unknown `band`, `min_cells` 1, bad `where` JSON, unknown field in a registered slot.
- AC19. An entry naming an unregistered slot is disabled with exactly one Warning, never raises, and does not fail the load.
- AC20. A catalogue with a fourth entry (a data-only addition, e.g. high `fire_intensity`) raises its clusters with no code change.
- AC21. `records {action: reload}` on a changed catalogue (Feature 9 command) swaps it at the next step boundary and never mid-Run (the package contract: `Initialise` or `SetEventCatalogue` between Runs).

## Files Touched

| File | Layer | Notes |
|---|---|---|
| `Draoi/HexWorld/DraoiHexWorldEcology/EcologyEvents.h/.cpp` | Draoi | container, record types |
| `Draoi/HexWorld/DraoiHexWorldEcology/EventCatalogue.h/.cpp` | Draoi | entry types, `LoadEventCatalogue` |
| `Draoi/HexWorld/DraoiHexWorldEcology/EventDetection.h/.cpp` | Draoi | `DetectEvents`, change set, flood fill, finalize recolonizations |
| `Draoi/HexWorld/DraoiHexWorldEcology/EcologySimulation.h/.cpp` | Draoi | `GetLastEvents`, catalogue member, `DetectEvents` call point (Feature 2/4 file, small edit) |
| `Draoi/HexWorld/DraoiHexWorldEcology/DraoiHexWorldEcology.vcxproj(.filters)` | Draoi | via `dia docs vcxproj-add` |
| `Draoi/Tests/DraoiTests/Ecology/TestEcologyEvents.cpp`, `TestEventCatalogue.cpp`, `TestClusterDetection.cpp` | Tests | |
| `Cluiche/Assets/CoW/Global/Ecology/event_catalogue.json` | Assets | shipped three entries |
| `Cluiche/CoW/World/AssetBundle/WorldAssetKinds.h`, `Cluiche/CoW/Tests/AssetBundle/TestWorldAssetKinds.cpp` | CoW | one new row and its assertion |

Draoi edits are inside the new package, pre-approved (U4). No Dia file is added or changed.

## Binding Decisions

| ID | How it applies |
|---|---|
| PD-004 | No STL in public API: `DynamicArray` throughout |
| PD-011 to PD-014 | Pure package; no bus, no publishing, no files |
| R1 (system spec) | Catalogue faults fail loudly; only an absent slot disables an entry (U1) |
| U1 | Disabled-on-absent-slot rule for catalogue entries |
| U3 (spirit) | Catalogue as records, because sidecars hold scalars only |
| C13 | Clusters need >= 2 cells; recolonization event defined here |
| A12, S3 | Event names `Ecology<Thing>`; `EcologySuccessionTriggered` |

## Test Plan

`dia run googletest --layer draoi --filter="EcologyEvents*:EventCatalogue*:ClusterDetection*" --shards 2`; CoW `--layer cow --filter="WorldAssetKinds*"` for the new row.

| File | ACs |
|---|---|
| `TestEcologyEvents.cpp` | 1 to 4, 13 to 15 |
| `TestClusterDetection.cpp` | 5 to 12, 17, 20 (hand-built 8x8 hex grids with a fake field context) |
| `TestEventCatalogue.cpp` | 16, 18, 19, 21 |
| `TestWorldAssetKinds.cpp` | the new row (part of AC16) |

## GDD differences

1. Cluster types and thresholds are catalogue records, not sidecar params (sidecars cannot hold lists of objects). Same constants, same defaults.
2. `RECOLONIZATION` is its own record (`EcologyRecolonized`, C13), not an `EventThresholdCrossed` type.
3. Predator wave and disease bloom are detected on the Year band, because the fields they read change there. The GDD evaluates every tick.
4. Detection uses the end-of-Run state once per due entry, not per tick.
5. Changed cells are compared start to end of the Run, so a flip and flip back is not an event.

## Open Design Questions

1. **Persistent clusters re-raise every evaluation.** A multi-year drought publishes a drought front every Season. Onset suppression (raise only when no cluster of that type overlapped last time) needs saved state: a per-entry cell bitset in `cow.ecology` (Feature 8). Raise-always matches the GDD and leaves de-duplication to D4 (anchor and type). Which does the user want?
2. **Condition cost.** If AC17 shows more than ~1 ms at Large, resolve leaf `FieldReader`s once at load instead of per-cell `ConditionExpr::Evaluate`. This is a package-internal change.
3. **Edge cells and `anchorCell`.** Lowest index is stable but is the north-west-most cell, not the centre. Should the event also carry a centroid cell for D4 and the overlay? Cheap to add (`cellCount`-weighted mean snapped to the nearest member).

## Status

`Approved` (2026-12-18, user, batch approval U12). Plan: `ecology-events.plan.md`.
