# Feature Spec: DraoiHexWorldEcology Data & Flow Graph

**Parent:** @docs/specs/applications/cow/systems/draoihexworldecology/draoihexworldecology.md (Feature 1)
**Status:** Approved (2026-12-18, user, batch approval U12)
**Design source:** GDD `C:\GitHub\DesignDocs\COW\Output Docs\GDD\08_SystemsDeepDive\A1_Ecology\`: `A1_TechnicalSpec.md` §1a (species schema, predation graph), §1b (seasonal baselines), §4 to §5 (data used by the equations), §9 and §15.3 (succession rule table); `A1_TuningParameters.md` §1 to §18 (constants); `A3_BiomeSuccession/A3_TechnicalSpec.md` §4, §6 (rule conditions). Audit: @docs/specs/applications/cow/systems/draoihexworldecology/ecology-readiness-audit.md (U1, U2, U3, U4, A1, A5, A6, A7, A8).
**Depends on:** DiaAttribute Curve Kind (@docs/specs/applications/dia/systems/diaattribute/curve-kind.md; only the curve rows and tasks wait for it); DiaRules Counter Rules (@docs/specs/applications/dia/systems/diarules/counter-rules.md; only the rule loader and rule tasks wait for it); built: DraoiHexWorld core (`WorldCellFields`, `BiomeRegistry`, `CellVocabulary`), DraoiHexWorldHydrology (`HydrologyFieldContribution`), DraoiHexWorldWeather (baseline temperature table, for the parity check), DiaAttribute `ParameterFile` / `ParamBinding`, DiaCondition `ConditionExpr`. No other ecology feature.

## Summary

Everything ecology reads from data, before any cell is simulated. Pure Draoi package code plus the shipped CoW content.

- **Schemas, validators and loaders** for `species.json`, `flow_graph.json` and `succession_rules.json`, loading raw `Json::Value` into typed tables with a `LoadReport` (A8). `succession_rules.json` is a DiaRules `RuleSet` document with ecology's extra fields on each rule (U6).
- **`CompileFlowGraph`**: node tables by kind, `eats` edges in CSR form both ways, an evaluation order by derived trophic level.
- **`EcologyParameters`** and the sidecar `draoi.ecology_params`: 60 scalar rows, 15 per-biome maps, 9 curves (Curve kind). Per-pool nutrient rates live on the pool records (U3).
- **`CompositeCellFields`** in DraoiHexWorld core (U1) and the disabled-rule behaviour, so succession rules can be validated against several cell-field sources.
- **Two fixes owed first**: the `hydro` slot gains the week counters, `inundated` and `mean_flow` (A1), and `WorldAssetKinds` is corrected (A7).
- **The shipped content**: the roster (15 resident consumers, one seasonal visitor, one fish-run species), the flow graph (4 producers, 17 consumers, 2 detritus, 1 pool) and the initial 18 succession rules.

```
species.json ──┐                       ┌─► CompiledFlowGraph (CSR, trophic order) ──► F2..F11
flow_graph.json┼─► validate + load ────┤
(pool rates)   │      LoadReport       └─► SpeciesRoster
succession_rules.json ─► LoadSuccessionRules(CompositeCellFields) ─► DiaRules RuleSet + ecology fields | disabled rules (1 Warning each)
ecology_parameters.schema.json ─► ParameterFile ─► ParamBinding ─► EcologyParameters (+ CurveDef x9)
```

## Goals

1. Code never names a species, producer, pool, detritus or functional group (system Goal 1). A richer web is a data change.
2. Every record fault fails loudly with the file, record and field named (R1). There is no fallback roster or graph.
3. The compiled graph is a flat, deterministic index table the hot loops read, with no hash lookups.
4. The parameter sidecar is the only place a parameter's kind, range, default and description live (Parameter Files rule). Fit and health terms are curves of the Curve kind.
5. Succession rules are one DiaRules `RuleSet` (guard, counter) plus ecology fields, validated against a composite of several cell-field sources; a rule that names a slot nobody registered is disabled with one Warning, anything else wrong fails.
6. The shipped content is complete, loads clean, and matches the GDD roles so Feature 3's role-equivalence golden can use it.

## Non-Goals

- **Cell state, initialise, equations, passes, events, nutrient steps, seasonal mechanics** (Features 2 to 6, 10, 11): this feature validates and compiles their data; it simulates nothing. The seasonal block is validated for shape here; Feature 11 owns what it does.
- **`EcologyFields`, `RegisterCellFields`** (Feature 2). This feature ships the *vocabulary* of ecology condition fields (`EcologyConditionFields`) so rules can be validated; Feature 2 registers real readers and a test asserts it covers the vocabulary.
- **The final content of the succession rules** (Succession Feature 1). The initial 18 rules ship here so the stack runs before Succession exists.
- **Save, commands, layers, card** (Features 8, 9).
- **Dragon, Full Fight and clan-combat constants** (step 9, S-4): not shipped as rows (see GDD differences).
- **Layer 2 token data** (Herds). Species carry `tokenised: false` until Herds turns it on.

## Design

### Package layout

`Draoi/HexWorld/DraoiHexWorldEcology/`, namespace `Draoi::HexWorld::Ecology`. New package (pre-approved, U4). Depends on `DraoiHexWorld` core, `DraoiHexWorldWeather`, `DraoiHexWorldHydrology`, Dia (`DiaAttribute`, `DiaCondition`, `DiaCore`, `DiaMaths`). No `SimModule`, bus, save participant, file or envelope I/O, no scheduler (PD-011 to PD-014): loaders take parsed `Json::Value`.

| File | Contents |
|---|---|
| `EcologyIds.h` | `NodeKind`, `NodeIndex`, `kNoNode`, `EdgeKind`, `LifeStage`, `Reach` |
| `LoadReport.h/.cpp` | `LoadIssue`, `LoadReport` |
| `SpeciesRoster.h/.cpp` | `Species`, `SpeciesRoster`, `LoadSpecies` |
| `FlowGraph.h/.cpp` | `FlowGraphRecords`, `LoadFlowGraph`, `CompiledFlowGraph`, `CompileFlowGraph` |
| `SuccessionRuleTable.h/.cpp` | `SuccessionRule` (ecology fields), `SuccessionRuleTable` (owns the `Dia::Rules::RuleSet`), `LoadSuccessionRules` |
| `EcologyConditionFields.h/.cpp` | the ecology condition vocabulary (names only) |
| `EcologyParameters.h/.cpp` | `EcologyParameters`, `BindEcologyParameters` |
| `Testing/` | `EcologyTestRecords.h` (a three-species neutral graph as JSON text), `EcologyTestParams.h`, `Data/` neutral fixtures |

### Shared types and `LoadReport`

```cpp
enum class NodeKind : uint8_t { Pool, Producer, Consumer, Detritus };
using NodeIndex = uint32_t;  constexpr NodeIndex kNoNode = 0xFFFFFFFFu;

struct LoadIssue {
    enum class Severity : uint8_t { Warning, Error } severity;
    Dia::Core::Containers::String64  file;       // "species.json", "flow_graph.json", "succession_rules.json"
    Dia::Core::Containers::String64  record;     // record id, or "" for the file
    Dia::Core::Containers::String64  field;      // dotted field path inside the record
    Dia::Core::Containers::String256 reason;
};
struct LoadReport {
    Dia::Core::Containers::DynamicArray<LoadIssue> issues;
    bool     HasErrors() const;   uint32_t ErrorCount() const;   uint32_t WarningCount() const;
    void     Error(const char* file, const char* record, const char* field, const char* fmt, ...);
    void     Warn (const char* file, const char* record, const char* field, const char* fmt, ...);
};
```

A loader returns `false` iff the report has an Error. It collects **all** problems it can in one pass (up to 256 issues) so an author fixes a file in one go, and it never aborts half-way into a partly filled output (the output is only assigned on success). Unknown keys in a record are Errors (typos fail), except under `ui`/`notes` free-form keys.

### `species.json` (`cow.species`, version 1)

Envelope `{ "format": "cow.species", "version": 1, "species": [ ... ] }`. A species record (GDD §1a, flattened names; `diet` is not here, it is `eats` edges in the flow graph):

| Field | Type, range | Notes |
|---|---|---|
| `id` | string, unique over species **and** all graph nodes | bare id (`deer`), becomes the consumer node id |
| `display_name` | string | |
| `habitat` | `land` \| `aquatic` | |
| `functional_groups` | string[], at least 1 (CH-A1R-03) | tags; a species with none fails |
| `tokenised` | bool, default false | Layer 2 |
| `population.birth_rate` | float [0, 1] | per Season at full food |
| `population.juvenile_maturation_seasons` | int [1, 16] | |
| `population.juvenile_mortality_multiplier` | float [1, 4] | |
| `population.adult_mortality_rate` | float [0, 0.5] | |
| `population.starvation_rate` | float [0, 0.5], optional | default = `adult_mortality_rate` (the GDD's predator equation uses a separate one) |
| `population.reproduction_lag_seasons` | int [0, 8] | |
| `population.max_density_per_cell` | float (0, 1] | fraction scale (C14) |
| `population.breeding_season` | `{start, end}` season names | wraps allowed (Autumn to Spring); optional: absent means the species never breeds on the map (the run species) |
| `population.seasonal_activity` | `{spring, summer, autumn, winter}` floats [0, 2] | clamped by the `migration.activity_floor`/`activity_peak` parameters at use, so the validator only enforces the range |
| `competition` | `[{species, coefficient [0, 1]}]` | asymmetric; `species` must exist; self-reference is an Error |
| `social.type` | `solitary` \| `herd` \| `pack` \| `pair` | |
| `social.min_viable_population` | float [0, 0.5] | Allee threshold |
| `social.cohesion` | float [0, 1] | |
| `social.pack_hunt_bonus` | float [1, 2], default 1.0 | pack only; a non-pack species with a bonus above 1 is a Warning |
| `social.migration_as_group` | bool | |
| `migration.mobility`, `route_memory_weight` | floats [0, 1] | |
| `migration.decision_weights` | object of `food`, `water`, `cover`, `predator_avoidance`, `prey_scent`, `carrion_scent`, `route_memory`, `dragon_avoidance`, each [0, 1] | absent = 0; need not sum to 1 (Feature 4 normalises) |
| `scent.emission_rate` | float [0, 1] | |
| `scent.contributes_to` | `prey_scent` \| `predator_scent` \| `carrion_scent` | |
| `role.body_size` | `small` \| `medium` \| `large` | |
| `role.dragon_hunting_yield` | float [0, 3] | declared, unused until S-4 |
| `affinity` | `[{biome, weight (0, 1]}]` | `biome` is a biome id or `tag:<tag>`; unlisted biomes are excluded (weight 0); an explicit id beats a tag, two tags take the larger weight; unknown id or tag is an Error (A6: ids resolve against the `draoi.biomes` registry, `ResolveOrFallback` is **not** used here) |
| `seasonal` | optional block | the system spec's shape (`kind` visitor/run, `arrive`, `depart`, `entry`, `reservoir`, `stragglers`, `spawn`, `run_reach`); validated structurally here (exactly one of `season` / `temperature_above` / `temperature_below` per arrive and depart; temperatures normalised [0, 1] (A5); `reservoir.initial <= cap`; `cohort_years` int [0, 6]; `spawn.conditions` parsed as a condition and validated by Feature 11 against its slots); Feature 11 finalises the semantics and the shipped numbers |

`LoadSpecies(const Json::Value&, const Draoi::HexWorld::BiomeRegistry&, SpeciesRoster& out, LoadReport&)`. Species are stored in file order; `SpeciesRoster::Find(StringCRC)` returns the index or `kNoSpecies`. Two ids that collide in CRC (a hash collision) are an Error naming both.

### `flow_graph.json` (`cow.flow_graph`, version 1)

Envelope `{ "format": "cow.flow_graph", "version": 1, "nodes": [...], "edges": [...] }`.

**Nodes.** Common: `id` (unique), `kind`, `tags[]` (strings; fire fuel and group totals read them).

| Kind | Fields |
|---|---|
| `producer` | `habitat` (`land`\|`aquatic`), `band` (`Season`\|`Year`\|`Decade`), `growth_rate` (float [0, 1], per band), `start` and `growth_scale` (per-biome maps, below), `wilt_vulnerable` (bool, default true) |
| `consumer` | `species` (a species id; **node id = species id**); the node is created from the species record, so a consumer node record is just `{ "id", "kind": "consumer" }` and an unreferenced species is an Error |
| `detritus` | `start` (per-biome map, default all 0) |
| `pool` | `leach_rate` [0, 0.5], `transport_rate` [0, 1], `flood_silt_rate` [0, 1], `weathering` (per-biome map, per Season [0, 0.05]), `start` (per-biome map, [0, 1]), `receives_ash` (bool; **exactly one pool** has it, else Error) |

**Per-biome node maps** (`start`, `growth_scale`, `weathering`) are objects keyed by biome id with an optional `"*"` default (omitted default = 0 for `start` and `weathering`, 1 for `growth_scale`). An unknown biome id is an Error; values are range-checked. This is U3 extended to the per-biome producer and pool start values (see GDD differences): a new producer or pool is then a data change with no sidecar edit.

**Edges.** `{ "kind", "from", "to" | "to_tag", ... }`.

| Kind | From to | Fields | Rules |
|---|---|---|---|
| `eats` | consumer to producer, consumer or detritus | `preference` (0, 1], `efficiency` (0, 1], `life_stage` `adult`\|`juvenile`\|`both` (default both, who is eaten), `reach` `cell`\|`coastal` (default `cell`) | `to_tag` expands at load to one edge per node carrying the tag (nodes in file order); an explicit edge to the same node wins; a tag matching nothing is an Error; `reach: coastal` requires a land eater and an aquatic food |
| `uptake` | producer to pool | `rate` [0, 1] (pool per unit biomass grown), `half_saturation` (0, 1] | exactly one per producer |
| `returns` | producer or consumer to detritus | `on` `death`\|`waste`, `fraction` [0, 1] | for each node, the `death` fractions sum to 1.0 (+-1e-6) so books close; a consumer's `waste` fractions (unassimilated intake) sum to 1.0 when present |
| `decay` | detritus to pool | `rate` [0, 1] per Season | one per detritus; scaled later by the water and temperature fit curves |

**Validation (Errors, load fails):** every edge endpoint exists and is of an allowed kind; every consumer has at least one `eats` edge; every producer exactly one `uptake` edge; every producer and consumer has a `returns` edge with `on: death`; every detritus has exactly one `decay` edge; ids unique across kinds; an aquatic consumer never eats a land-only producer; `receives_ash` count is 1; every `habitat: aquatic` producer has a positive `start` somewhere. **Warnings:** a producer or detritus node nothing eats (top predators legitimately have no eaters, so consumers are exempt), a pool nothing takes up, a consumer whose only foods never share a biome with it (checked through the affinity weights), an `eats` cycle (reported once with the cycle ids, allowed).

### `CompileFlowGraph`

```cpp
bool CompileFlowGraph(const Json::Value& flowGraph, const SpeciesRoster& species, const BiomeRegistry& biomes,
                      CompiledFlowGraph& out, LoadReport& report);
```

Builds, deterministically and only on success:

- **Node tables.** Node indices are assigned by kind (pool, producer, consumer, detritus) then file order; `NodeCount(kind)`, `Find(StringCRC)`, `KindOf`, `IdOf`, `FirstOf(kind)` (a kind's nodes are contiguous), `Tags(node)` and `HasTag(node, StringCRC)`. Consumer `species` index.
- **Edge tables.** `eats` in CSR both ways: `FoodOf(eater)` (edges sorted by food index) and `EatersOf(food)` (sorted by eater index), each `EdgeSpan` a `{const Edge* data; uint32_t count}` over one flat array; `Edge { NodeIndex other; float preference, efficiency; LifeStage stage; Reach reach; }`. Also `UptakeOf(producer)`, `DecayOf(detritus)`, `ReturnsOf(node)`, `PoolOf(producer)`.
- **Per-biome node maps** expanded to dense `[node][biome]` float tables over the registry (`Start(node, biome)`, `GrowthScale`, `Weathering`).
- **Trophic level and evaluation order.** Level of a producer or detritus = 0. A consumer's level = 1 + the preference-weighted mean level of its foods. `eats` cycles are broken first: a DFS from nodes in file order removes, for each back edge found, the **lowest-preference edge on the cycle** (ties: the edge later in file order); removed edges stay in the CSR tables (the graph is not changed) and are flagged `Edge::cycleBroken` and only ignored for the level calculation. `EvaluationOrder()` lists consumer nodes by ascending level, ties in node-index order. A `TrophicLevel(node)` accessor feeds the panel.
- **Derived pool data**: `AshPool()`, and per-producer `PoolOf`.

Compilation of the same input twice gives byte-identical tables (a test compares them); node order never depends on hash iteration.

### `succession_rules.json` (`cow.succession_rules`, version 1)

The file is a DiaRules `RuleSet` document (U6, @docs/specs/applications/dia/systems/diarules/counter-rules.md) with ecology's fields carried on each rule as DiaRules `extra`. Envelope `{ "format": "cow.succession_rules", "version": 1, "rules": [...] }`. A rule:

```json
{ "id": "grassland_drought",
  "from": "Biome.Grassland", "to": "Biome.Scrub", "source": "DROUGHT", "direction": "forward", "band": "Year",
  "guard":   { "op": "and", "conditions": [ ... ] },
  "counter": { "increment": 0.08, "decay": 0.04 } }
```

| Field | Owner | Rules |
|---|---|---|
| `id` | DiaRules | unique string (required: counter rules need an id) |
| `guard` | DiaRules | a DiaCondition tree (was `conditions`): interior `{ "op": "and"\|"or"\|"not", "conditions": [...] }`, leaf `{ "op": "<", "slot", "field", "value" }`; `kNoBiome` is written as 255 |
| `counter.increment` | DiaRules | float (0, 1] (ecology narrows DiaRules' "> 0") |
| `counter.decay` | DiaRules | float [0, 1]; 0 for `recovery` rules (Error otherwise) |
| `counter.threshold`, `counter.on_trigger` | DiaRules | omitted in the file. The loader supplies `threshold 1.0` and `on_trigger: hold`; an explicit value other than those is an Error (the counter holds at 1.0 until a transition resets it) |
| `from` | ecology extra | a biome id, or `tag:<tag>` (for example `tag:land`); unknown id or tag is an Error |
| `to` | ecology extra | a biome id, or `none` (marker-only, and the retreat rule whose target the resolver takes from saved state); unknown id is an Error. There is no `@saved` token |
| `source` | ecology extra | `DROUGHT`, `FIRE`, `OVERGRAZE`, `DISEASE`, `DRYING`, `COLD`, `INUNDATION`, `RECOVERY`. `FORCED` is reserved for the debug command and is an Error in a file |
| `direction` | ecology extra | `forward` or `recovery`; a `recovery` rule must have `source: RECOVERY` |
| `band` | ecology extra | `Season`, `Year`, `Decade`, `Century`; every band is legal (R2: the fire rules run at `Season`) |

```cpp
bool LoadSuccessionRules(const Json::Value&, const BiomeRegistry&, const CompositeCellFields& fields,
                         SuccessionRuleTable& out, LoadReport& report);
// SuccessionRuleTable: GetRuleSet() (Dia::Rules::RuleSet, all rules incl. disabled, file order = rule index),
//   Rules() (per rule index: SuccessionRule {id, fromSelector, to, source, direction, band, enabled, disabledSlot}),
//   ActiveRules(), DisabledRules() (id + reason), Find(id), EnabledMask() (uint8 per rule index; the ruleMask of EvaluateBatch)
```

**Loading in three steps.**
1. *Ecology fields.* Read each rule's `from`, `to`, `source`, `direction`, `band` from `RuleSet::GetRuleExtra(i)` (the loader first runs `RuleSet::LoadFromJson(root, errors)` on a **normalised copy** of the document, below), validate them against the registry and the enums, and map `RuleSet` load errors into `LoadReport` Errors naming file and rule id.
2. *Normalised copy.* For each rule the loader builds the DiaRules rule from the file rule: `guard` becomes `and [ fromTest, guard ]` (`fromTest` is `biome.index == <index>` for a biome id, or `biome.tag.<tag> == true` for a tag selector, read from the live `biome` slot), so a cell whose biome does not match fails on the first leaf and the rest is skipped; `counter` gets `threshold 1.0` and `on_trigger: hold`. The file on disk is never rewritten.
3. *Disabled rules (U1).* The loader walks each rule's raw guard tree and collects its `(slot, field)` leaves *before* `ConditionExpr` loading:
   - the slot is not declared by any context added to the composite (`CompositeCellFields::HasSlot` false): the **rule is disabled**. One Warning per rule (not per leaf): `file succession_rules.json, record <id>: disabled, slot '<slot>' is not registered`. The rule stays in the `RuleSet` (so rule indices are stable) with `EnabledMask()[i] = 0`, is listed in `DisabledRules()` and is never evaluated;
   - the slot is declared but `fields.Has(slot, field)` is false: **Error** (unknown field in a registered slot);
   - a rule with leaves in several missing slots still gets one Warning (naming the first).
   Then each enabled rule's guard is checked with `ConditionExpr::Validate(fields, errors)`; failures are Errors. Disabled rules are shown on the card (Feature 9) and counted in a metric; they are not a health fault.

The rule index is the position in the file. Feature 5 stores counters at `succession_pressure[ruleIndex * cellCount + cell]`, which is the `BatchState` layout of DiaRules counter rules.

### `CompositeCellFields` (DraoiHexWorld core, U1)

`Draoi/HexWorld/DraoiHexWorld/CompositeCellFields.h/.cpp`, namespace `Draoi::HexWorld`. A `Dia::Condition::IConditionContext` that chains several `WorldCellFields` (each system keeps its own; WorldGen's holds `terrain` and `biome`, Hydrology's `hydro`, ecology's `ecology` and a live `biome`, Succession's `succession`).

```cpp
class CompositeCellFields : public Dia::Condition::IConditionContext {
public:
    static constexpr uint32_t kMaxContexts = 8;
    // Appends a context; later contexts override earlier ones. `slots` lists the slot names it provides (used by HasSlot).
    bool Add(WorldCellFields& context, const Dia::Core::StringCRC* slots, uint32_t slotCount);   // false when full
    void Clear();                                   // forgets all contexts (does not clear them)
    bool HasSlot(Dia::Core::StringCRC slot) const;  // declared by any added context
    void SetCell(uint32_t cell);                    // forwards to every context
    float GetFloat(Dia::Core::StringCRC slot, Dia::Core::StringCRC field) const override;
    bool  GetBool (Dia::Core::StringCRC slot, Dia::Core::StringCRC field) const override;
    bool  Has     (Dia::Core::StringCRC slot, Dia::Core::StringCRC field) const override;
};
```

- **Override order.** Per `(slot, field)`: the **last added** context whose `Has` is true answers. Fields a later context does not define fall through to earlier ones. Ecology adds WorldGen's context first, then Hydrology's, then its own (whose `biome` slot registers `index` and every `tag.<tag>` from `EcologyFields::biome`, so `biome.tag.*` is live after a transition), then Succession's. Open Design Question 2 records the per-slot alternative.
- **Slots are declared by the caller** (a `WorldCellFields` has no way to list its slots and this feature does not change it).
- **Missing field reads** follow `WorldCellFields` (0 / false, Debug assert); callers validate through `Has` first.
- Held by pointer; the caller keeps the contexts alive and re-adds after a `Clear` (same lifetime rule as `RegisterBiomeFields`). Reads are on committed state only.

### The `hydro` slot extension (A1)

`Draoi/HexWorld/DraoiHexWorldHydrology/HydrologyFieldContribution.cpp` registers seven more fields into slot `hydro` (pre-approved, U4; **first task** because the shipped hydrology rules are validated against them):

| Field | Source | Reader |
|---|---|---|
| `inundated` | `HydrologySimulation::Inundated()` (u8; the committed value, one week behind during a step, A3 accepts it) | bool and float |
| `mean_flow` | `HydrologyFields::meanFlow` | float |
| `inundated_weeks`, `exposed_weeks`, `low_flow_weeks`, `glacier_weeks`, `glacier_free_weeks` | the `uint16_t` arrays of the same names | float (new `ReadU16Float` template beside `ReadByteFloat`) |

Same null and out-of-range behaviour as the existing readers (0 / false). `Draoi/HexWorld/DraoiHexWorldHydrology/Testing/HydrologyTestFields.h` (registers "every hydro.* field") and the "every field is registered" test are updated in the same task. `HydrologyPreset.cpp`'s fill vocabulary is a different list (preset conditions) and is not changed; the task confirms it.

### `WorldAssetKinds` fix (A7)

`Cluiche/CoW/World/AssetBundle/WorldAssetKinds.h` (CoW) and `Cluiche/CoW/Tests/HexWorldAssetBundle/TestWorldAssetKinds.cpp`:

| Row (folder, match) | Format id | Change |
|---|---|---|
| `Ecology/`, `ecology_parameters.schema.json` | `draoi.ecology_params` | was `cow.ecology_params` |
| `Ecology/Packs/`, `.ecology.json` (pack) | `draoi.ecology_params` | was `cow.ecology_params` |
| `Ecology/`, `species.json` | `cow.species` | unchanged |
| `Ecology/`, `flow_graph.json` | `cow.flow_graph` | **new row** |
| `Ecology/`, `biomes.json` | `draoi.biomes` | **removed** (stale: biomes are `Global/World/biomes.json`, owned by World Generation; no code looks this row up) |
| `Ecology/StartStates/`, `.ecostate.json` | `draoi.ecology_start` | was `cow.ecology_start` |
| `Ecology/Succession/`, `succession_rules.json` | `cow.succession_rules` | folder was `Succession/` |

The array stays at 14 rows (one removed, one added). The test's `kExpected` table, row order and the lookup tests (`FindKindByPath("Ecology/Succession/", "succession_rules.json")`, `("Ecology/", "flow_graph.json")`, `("Ecology/", "biomes.json") == nullptr`) are updated, and `TestCatalogueFormatIdTypes.cpp` and `WorldAssetCatalogueCheck.cpp` are checked for the old ids. The files are catalogued in `Cluiche/Assets/CoW/assets.catalogue.json` (as Weather's are).

### `EcologyParameters` and the sidecar

Sidecar `Cluiche/Assets/CoW/Global/Ecology/ecology_parameters.schema.json`, `format: dia.value_schema`, `for: draoi.ecology_params`, version 1. `EcologyParameters` is a standard-layout struct (member rule as Hydrology: key `group.some_name` to member `groupSomeName`); `BindEcologyParameters(ParamBinding<EcologyParameters>&, uint32_t biomeCount)` binds everything; per-biome maps use the capacity `BindMap` form over `BiomeRegistry::kMaxBiomes`. No defaults, no compiled fallback in the struct.

**Scalar rows (60).** Hard range is the validation range, wider than the GDD's tuning range. Constants are the GDD's first-run values (AD-003). Rows owned by later features are included now so the sidecar is complete at first load; a later feature that needs a new key adds its row in its own task.

| Group, key | Default | Range | GDD |
|---|---|---|---|
| `veg.seed_bank_resilience` | 0.6 | 0.1 to 1 | TP §1 |
| `veg.drought_wilt_rate` | 0.08 | 0 to 0.5 | TP §1 |
| `species.predation_rate` | 0.08 | 0 to 0.5 | `PREDATION_RATE` |
| `species.juvenile_vulnerability` | 2.0 | 1 to 4 | `JUVENILE_VULNERABILITY_MULTIPLIER` |
| `species.allee_penalty_rate` | 0.5 | 0 to 1 | `ALLEE_EFFECT_PENALTY_RATE` |
| `species.competition_strength` | 1.0 | 0 to 3 | `COMPETITION_EFFECT_STRENGTH` |
| `species.pack_hunt_bonus` | 1.25 | 1 to 2 | `PACK_HUNT_BONUS` (fallback when a pack species has none) |
| `species.herd_mobility_bonus` | 1.15 | 1 to 1.5 | `HERD_COHESION_MOBILITY_BONUS` |
| `pressure.prey_scent_herd_bonus` | 0.2 | 0 to 0.5 | TP §3 |
| `pressure.carrion_scent_decay` | 0.25 | 0 to 1 | `carrion_decay_rate` (the scent; carrion mass decays on the detritus edge) |
| `pressure.rain_washout` | 0.3 | 0 to 1 | `rain_washout_factor` |
| `migration.softmax_temperature` | 0.4 | 0.05 to 2 | TP §5 |
| `migration.activity_floor` | 0.3 | 0 to 1 | `seasonal_activity_winter_floor` |
| `migration.activity_peak` | 1.5 | 1 to 2.5 | `seasonal_activity_summer_peak` |
| `river.aquatic_ceiling` | 0.9 | 0.5 to 1 | TP §9 |
| `river.route_memory_weight` | 0.4 | 0 to 1 | TP §9 |
| `river.disease_multiplier` | 1.4 | 1 to 3 | TP §9 |
| `river.friction_reduction` | 0.4 | 0 to 1 | TP §9 |
| `river.floor_min`, `river.floor_max` | 0.2, 0.6 | 0 to 1 | `RIVER_FLOOR_MIN/MAX`; constraint `floor_min <= floor_max` |
| `corridor.route_memory_weight` | 0.35 | 0 to 1 | TP §10 |
| `corridor.friction_reduction` | 0.35 | 0 to 1 | TP §10 |
| `corridor.prey_concentration` | 0.25 | 0 to 1 | TP §10 |
| `seed.drift_rate` | 0.01 | 0 to 0.1 | `seed_drift_rate` |
| `seed.drift_source_threshold` | 0.3 | 0 to 1 | TP §7 |
| `seed.drift_max_accumulation` | 0.15 | 0 to 1 | TP §7 |
| `guard.recolonization_rate` | 0.02 | 0 to 0.2 | `off_map_recolonization_rate` |
| `guard.prey_floor` | 0.01 | 0 to 0.1 | `minimum_global_prey_floor` |
| `guard.refugia_strength` | 0.5 | 0 to 1 | TP §8 |
| `guard.refugia_slope_threshold`, `guard.refugia_tree_threshold` | 0.6, 0.7 | 0 to 1 | TP §14 |
| `guard.low_inflow_threshold` | 0.02 | 0 to 0.2 | TP §14 |
| `fire.base_ignition` | 0.002 | 0 to 0.05 | TP §14 |
| `fire.spread_rate` | 0.3 | 0 to 1 | `fire_spread_rate` |
| `fire.drought_full` | 4.0 | 0.5 to 20 | seasons at which the drought fit reaches 1.0 (TP §14) |
| `fire.temperature_full` | 0.7 | 0 to 1 | temperature at which the temperature fit reaches 1.0 (normalised, A5) |
| `nutrient.ash_fraction` | 0.5 | 0 to 1 | `ash_nutrient_fraction` |
| `disease.spread_rate` | 0.15 | 0 to 1 | `disease_spread_rate` |
| `health.weight_producers`, `weight_consumers`, `weight_water` | 0.4, 0.4, 0.2 | 0 to 1 | TP §14 |
| `health.band_thriving`, `band_stable`, `band_stressed` | 0.75, 0.50, 0.25 | 0 to 1 | constraint `stressed < stable < thriving` |
| `health.down_seasons`, `up_seasons`, `recovering_seasons` | 2, 4, 2 | int 1 to 4, 1 to 8, 1 to 4 | |
| `coast.reach` | 0.3 | 0 to 1 | `coastal_reach` |
| `flood.inundated_land_capacity` | 0.2 | 0 to 1 | `INUNDATED_LAND_CAPACITY` |
| `transition.seed_fraction` | 0.1 | 0 to 1 | system spec |
| `seasonal.bias` | 0.5 | 0 to 2 | `seasonal_bias` |
| `seasonal.run_low_flow_block` | 4 | int 1 to 13 | weeks |
| `event.drought.water_threshold`, `event.drought.min_spread` | 0.2, 5 | 0.05 to 0.5, int 2 to 20 | TP §12 |
| `event.predator_wave.density_threshold`, `.min_spread` | 0.65, 4 | 0.3 to 1, int 2 to 20 | TP §12 |
| `event.disease_bloom.threshold`, `.min_spread` | 0.5, 3 | 0.2 to 1, int 2 to 20 | TP §12 |
| `cause.events_per_region`, `cause.cells_per_event` | 3, 8 | int 1 to 16 | system spec |

The count above is the 60 rows when the paired rows are counted separately. `event.*` is a flat catalogue; Feature 6 may add cluster types by adding rows.

**Per-biome maps (15)**, `type: map`, `keyRef: draoi.biomes/biomes[].id`, complete over the registry (all 13 biomes), `valueType: float`:
`biome.rainfall_spring|summer|autumn|winter` ([0, 1], the pinned-climate baseline), `biome.temperature_spring|summer|autumn|winter` ([0, 1] normalised, A5; defaults **equal to Weather's `baseline.<season>` defaults**, a test checks it), `biome.soil_depth`, `biome.density`, `biome.producer_target`, `biome.consumer_target`, `biome.water_optimum`, `biome.temp_optimum`, `biome.temp_sensitivity`. Init-only keys (take effect at the next `Initialise`, refused by `params set`): `biome.soil_depth`, `biome.density`; `EcologyParameterRules` lists them (Hydrology pattern); Feature 2 adds its `init.*` keys.

Starting defaults (provisional where the GDD gives only one example, tuned in EcologyTestbed; `W` water_optimum, `P` producer_target, `C` consumer_target, `D` density, `S` soil_depth, `To` temp_optimum; sensitivity is 1.5 everywhere; temperatures are Weather's table and not repeated):

| Biome | Rain Sp/Su/Au/Wi | W | P | C | D | S | To |
|---|---|---|---|---|---|---|---|
| Ocean | 0.6/0.5/0.6/0.6 | 1.0 | 0.6 | 0.5 | 0.6 | 0 | 0.52 |
| Lake | 0.6/0.5/0.6/0.5 | 1.0 | 0.6 | 0.5 | 0.7 | 0 | 0.47 |
| Grassland | 0.8/0.4/0.6/0.5 | 0.5 | 0.7 | 0.6 | 1.0 | 0.6 | 0.56 |
| TemperateForest | 0.8/0.5/0.7/0.6 | 0.6 | 0.9 | 0.5 | 0.9 | 0.7 | 0.48 |
| Wetland | 0.9/0.7/0.8/0.7 | 0.8 | 0.7 | 0.6 | 0.8 | 0.5 | 0.48 |
| Desert | 0.1/0.05/0.1/0.1 | 0.15 | 0.1 | 0.1 | 0.15 | 0.2 | 0.78 |
| Alpine | 0.6/0.5/0.6/0.7 | 0.4 | 0.3 | 0.2 | 0.3 | 0.2 | 0.38 |
| Tundra | 0.3/0.3/0.3/0.3 | 0.3 | 0.2 | 0.15 | 0.25 | 0.3 | 0.14 |
| Rainforest | 0.9/0.85/0.9/0.85 | 0.8 | 1.0 | 0.6 | 1.0 | 0.8 | 0.85 |
| Volcanic | 0.3/0.2/0.3/0.3 | 0.3 | 0.1 | 0.05 | 0.05 | 0.3 | 0.7 |
| Scrub | 0.4/0.2/0.4/0.3 | 0.3 | 0.4 | 0.3 | 0.5 | 0.4 | 0.6 |
| BurnedAshland | 0.6/0.3/0.5/0.4 | 0.4 | 0.1 | 0.1 | 0.2 | 0.5 | 0.62 |
| DesertifiedPlain | 0.15/0.1/0.15/0.15 | 0.15 | 0.05 | 0.05 | 0.1 | 0.15 | 0.7 |

(`Biome.` prefix omitted. The Grassland rainfall row is the GDD's example; the rest are provisional.)

**Curves (9), Curve kind** (inputs are the equations' normalised inputs, owned by Features 3 to 5; Feature 1 ships GDD-equivalent defaults):

| Key | Input (Feature that owns the equation) | Default |
|---|---|---|
| `fit.water_growth` | `min(1, water / biome.water_optimum)` (3) | `linear` |
| `fit.temperature_growth` | `clamp(abs(T - biome.temp_optimum) * biome.temp_sensitivity, 0, 1)` (3) | `linear`, `invert: true` (= the GDD's `1 - d`) |
| `fit.decay_water` | water [0, 1] (10) | `linear` |
| `fit.decay_temperature` | temperature [0, 1] (10) | `linear` |
| `fit.ignition_drought` | `drought_stress / fire.drought_full` (4) | `linear` |
| `fit.ignition_temperature` | `temperature / fire.temperature_full` (4) | `linear` |
| `health.curve_producers` | `producers_total / biome.producer_target` (5) | `linear` |
| `health.curve_consumers` | `consumer_total / biome.consumer_target` (5) | `linear` |
| `health.curve_water` | `water / biome.water_optimum` (5) | `linear` |

`BindCurve` fills nine `CurveDef` members; the consumer builds `ResponseCurve::FromParts` once per snapshot. Authors may switch any of them to `bell` (for example a temperature fit with centre 0 over the distance input).

**Constraints.** `river.floor_min <= river.floor_max`; `health.band_stressed < health.band_stable`; `health.band_stable < health.band_thriving`.

### Shipped content

**Roster** (`Cluiche/Assets/CoW/Global/Ecology/species.json`). 15 resident consumers (the first block of the table), one seasonal visitor, one fish-run species. Values for deer and wolf are the GDD's §1a examples; the rest are **provisional starting values in the same ranges**, tuned in EcologyTestbed. Columns: `birth` birth_rate, `mat` maturation seasons, `jv` juvenile multiplier, `am` adult mortality, `lag`, `maxD` max density, `breed` breeding window, `act` seasonal_activity (Sp/Su/Au/Wi), `soc` social type with min_viable and cohesion, `mob` mobility, `scent` emission to field, `groups` functional groups (all also carry `herbivore` or `carnivore` as shown).

| id | habitat | groups | birth | mat | jv | am | lag | maxD | breed | act | soc (min_viable, cohesion) | mob | scent |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| rabbit | land | small_prey, herbivore, grazers | 0.30 | 2 | 2.0 | 0.06 | 1 | 1.0 | Spring-Autumn | 1/1/1/0.7 | solitary (0.05, 0) | 0.3 | 0.15 prey |
| deer | land | large_prey, herbivore | 0.12 | 4 | 2.5 | 0.02 | 2 | 1.0 | Spring-Summer | 1/1/1/0.6 | herd (0.2, 0.8) | 0.5 | 0.3 prey |
| elk | land | large_prey, herbivore, grazers | 0.10 | 4 | 2.5 | 0.02 | 2 | 0.8 | Spring-Summer | 1/1/0.9/0.5 | herd (0.2, 0.8) | 0.6 | 0.3 prey |
| moose | land | large_prey, herbivore, browsers | 0.08 | 5 | 2.5 | 0.025 | 2 | 0.5 | Spring | 1/1/1/0.6 | solitary (0.1, 0) | 0.4 | 0.25 prey |
| mountain_goat | land | large_prey, herbivore, grazers, browsers | 0.09 | 4 | 2.5 | 0.02 | 2 | 0.5 | Spring-Summer | 1/1/0.9/0.7 | herd (0.2, 0.7) | 0.5 | 0.2 prey |
| wild_cattle | land | large_prey, herbivore, grazers | 0.08 | 6 | 2.5 | 0.02 | 3 | 0.9 | Spring | 1/1/1/0.6 | herd (0.2, 0.9) | 0.5 | 0.3 prey |
| boar | land | omnivores, herbivore, carnivore | 0.14 | 3 | 2.5 | 0.03 | 2 | 0.6 | Spring | 1/1/1/0.7 | herd (0.1, 0.5) | 0.4 | 0.2 prey |
| fox | land | mesopredators, carnivore | 0.08 | 4 | 3.0 | 0.04 | 2 | 0.3 | Spring-Summer | 1/1/1/0.8 | solitary (0.05, 0) | 0.6 | 0.1 predator |
| wolf | land | mesopredators, carnivore | 0.06 | 6 | 3.0 | 0.03 | 3 | 0.6 | Summer-Autumn | 0.9/1/1/0.8 | pack (0.15, 0.9), hunt bonus 1.5 | 0.7 | 0.2 predator |
| cougar | land | large_predators, carnivore | 0.04 | 6 | 3.0 | 0.03 | 3 | 0.2 | Summer-Autumn | 1/1/1/0.9 | solitary (0.05, 0) | 0.6 | 0.2 predator |
| bear | land | omnivores, large_predators | 0.04 | 8 | 3.0 | 0.02 | 3 | 0.3 | Summer | 0.9/1/1/0.1 | solitary (0.05, 0) | 0.4 | 0.25 predator |
| raven | land | scavengers, carnivore | 0.15 | 2 | 2.0 | 0.05 | 1 | 0.5 | Spring | 1/1/1/0.8 | herd (0.1, 0.4) | 0.8 | 0.05 carrion |
| otter | land | mesopredators, carnivore | 0.08 | 3 | 2.5 | 0.04 | 2 | 0.3 | Spring-Summer | 1/1/1/0.8 | pair (0.05, 0.3) | 0.5 | 0.1 predator |
| small_fish | aquatic | small_prey, herbivore | 0.35 | 2 | 2.0 | 0.10 | 1 | 1.0 | Spring-Summer | 1/1/1/0.4 | herd (0.1, 0.6) | 0.3 | 0.1 prey |
| pike | aquatic | mesopredators, carnivore | 0.10 | 4 | 3.0 | 0.05 | 2 | 0.5 | Spring | 0.9/1/1/0.4 | solitary (0.05, 0) | 0.4 | 0.1 predator |
| wild_goose (visitor) | land | small_prey, herbivore, waterfowl | 0.20 | 2 | 2.0 | 0.05 | 1 | 0.5 | Spring | 1/1/0.9/0.3 | herd (0.1, 0.8) | 0.8 | 0.15 prey |
| salmon (run) | aquatic | large_prey, carnivore, migratory_fish | 0.0 | 3 | 2.0 | 0.05 | 3 | 0.6 | none (breeds by the run) | 1/1/1/0.3 | herd (0.1, 0.6) | 0.6 | 0.15 prey |

Also set on every row: `migration.route_memory_weight` 0.3 (predators 0.4), `decision_weights` by template (herbivore: food 0.4, water 0.2, cover 0.15, predator_avoidance 0.15, dragon_avoidance 0.1; predator: prey_scent 0.5, carrion_scent 0.2, dragon_avoidance 0.3; scavenger: carrion_scent 0.6, prey_scent 0.1, dragon_avoidance 0.3), `role.body_size`, `role.dragon_hunting_yield` (deer 0.8, wolf 0.3), `tokenised: false`, `population.starvation_rate` 0.12 on predators (the GDD's separate predator rate; herbivores omit it).

Affinity (biome ids without the prefix; `tag:aquatic` means Ocean, Lake, Wetland): rabbit Grassland 1.0, Scrub 0.8, TemperateForest 0.5, Wetland 0.3, Tundra 0.2; deer Grassland 1.0, TemperateForest 0.9, Scrub 0.5, Wetland 0.4, Rainforest 0.4; elk Grassland 1.0, TemperateForest 0.6, Scrub 0.5, Alpine 0.4; moose Wetland 1.0, TemperateForest 0.8, Tundra 0.3, Rainforest 0.3; mountain_goat Alpine 1.0, Tundra 0.5, Scrub 0.3, Volcanic 0.2; wild_cattle Grassland 1.0, Scrub 0.5, Wetland 0.4; boar TemperateForest 1.0, Rainforest 0.8, Scrub 0.6, Grassland 0.5, Wetland 0.4; fox Grassland 0.8, TemperateForest 0.8, Scrub 0.8, Tundra 0.4, Wetland 0.3, Desert 0.2; wolf Grassland 1.0, TemperateForest 0.8, Tundra 0.5, Scrub 0.4, Alpine 0.3; cougar TemperateForest 1.0, Scrub 0.7, Alpine 0.6, Rainforest 0.5, Grassland 0.4; bear TemperateForest 1.0, Rainforest 0.6, Alpine 0.4, Wetland 0.4, Tundra 0.3, Grassland 0.3; raven Grassland 0.6, TemperateForest 0.6, Scrub 0.6, Wetland 0.5, BurnedAshland 0.5, Desert 0.4, Tundra 0.4, Alpine 0.4; otter Wetland 1.0, Rainforest 0.3, Grassland 0.2, TemperateForest 0.2; small_fish `tag:aquatic` 1.0; pike Lake 1.0, Wetland 0.6; wild_goose Wetland 1.0, Grassland 0.8, Lake 0.5, Scrub 0.3; salmon Lake 1.0, Wetland 0.5.

Competition (asymmetric): deer to elk 0.7, moose 0.5, wild_cattle 0.4; elk to deer 0.6, wild_cattle 0.5; wild_cattle to deer 0.4, elk 0.5; wolf to cougar 0.6, fox 0.3; cougar to wolf 0.5; small_fish to pike none.

Seasonal blocks (provisional; Feature 11 finalises). `wild_goose`: `kind: visitor`, arrive `{ "season": "Spring" }`, depart `{ "season": "Autumn" }`, entry edges `["N", "S"]`, reservoir `{ initial 0.6, cap 1.0, offmap_survival 0.85, offmap_growth 1.0, cohort_years 1 }`, stragglers `die`. `salmon`: `kind: run`, arrive `{ "season": "Autumn" }`, depart `{ "season": "Winter" }`, entry `{ "water": "any" }`, reservoir `{ initial 0.6, cap 1.0, offmap_survival 0.85, offmap_growth 1.0, cohort_years 3 }`, `run_reach` 12, spawn `{ conditions: terrain.elevation > 0.3, die_after: true }`.

**Flow graph** (`flow_graph.json`). Nodes: pool `nutrient.soil` (`leach_rate` 0.02, `transport_rate` 0.1, `flood_silt_rate` 0.3, `weathering` `*` 0.005 with Desert 0.002, Rainforest 0.008, Volcanic 0.01, `receives_ash: true`, `start` per biome: Grassland 0.6, TemperateForest 0.6, Wetland 0.8, Desert 0.15, Alpine 0.25, Tundra 0.25, Rainforest 0.5, Volcanic 0.7, Scrub 0.4, BurnedAshland 0.5, DesertifiedPlain 0.1, Ocean 0, Lake 0); producers `producer.grass` (land, Season, `growth_rate` 0.15, tags `fuel`, `growth_scale` Grassland 1.3, Desert 0.3, Tundra 0.4, Alpine 0.5), `producer.shrub` (land, Year, 0.04, `fuel`), `producer.tree` (land, Decade, 0.02, `fuel`), `producer.aquatic` (aquatic, Season, 0.2); detritus `detritus.carrion`, `detritus.waste`; the 17 consumers (ids as the roster). Producer `start` (non-zero biomes only): grass Grassland 0.7, Wetland 0.4, Scrub 0.2, Alpine 0.2, Tundra 0.15, TemperateForest 0.15, Rainforest 0.1, Desert 0.05, BurnedAshland 0.05, DesertifiedPlain 0.02; shrub Scrub 0.4, TemperateForest 0.3, Rainforest 0.3, Grassland 0.1, Wetland 0.1, Alpine 0.1, Tundra 0.1, Desert 0.08; tree TemperateForest 0.7, Rainforest 0.8, Wetland 0.1, Scrub 0.1, Grassland 0.02, Alpine 0.05; aquatic Lake 0.6, Ocean 0.5, Wetland 0.3; detritus `start` 0.

Edges (preference/efficiency; `[j]` = juvenile only, `(c)` = coastal reach, `T:` = `to_tag`):

| Consumer | `eats` |
|---|---|
| rabbit | grass 1.0/0.7, shrub 0.4/0.5 |
| deer | grass 1.0/0.8, shrub 0.8/0.6, tree 0.3/0.2 |
| elk | grass 1.0/0.8, shrub 0.5/0.5 |
| moose | shrub 1.0/0.7, aquatic 0.6/0.6, tree 0.4/0.3 |
| mountain_goat | grass 1.0/0.7, shrub 0.6/0.6 |
| wild_cattle | grass 1.0/0.85, shrub 0.2/0.4 |
| boar | tree 0.8/0.6, grass 0.5/0.5, shrub 0.4/0.5, carrion 0.6/0.7 |
| fox | rabbit 1.0/0.9, carrion 0.4/0.6 |
| wolf | T:large_prey 1.0/0.6, rabbit 0.5/0.9, carrion 0.3/0.5 |
| cougar | T:large_prey 1.0/0.6, T:small_prey 0.4/0.8 |
| bear | salmon 1.0/0.7, small_fish (c) 0.5/0.6, shrub 0.8/0.5, deer[j] 0.4/0.5, carrion 0.6/0.6, grass 0.3/0.4 |
| raven | carrion 1.0/0.7, waste 0.3/0.4, rabbit[j] 0.2/0.5 |
| otter | small_fish (c) 1.0/0.8, salmon 0.8/0.8 |
| small_fish | aquatic 1.0/0.6, waste 0.5/0.4 |
| pike | small_fish 1.0/0.7 |
| wild_goose | grass 1.0/0.7, aquatic 0.5/0.5 |
| salmon | aquatic 0.2/0.3 (a token edge: spawning adults barely feed; it satisfies "every consumer eats" so books stay closed) |

`uptake` (rate, half_saturation 0.3): grass 0.05, shrub 0.08, tree 0.12, aquatic 0.05. `returns`: every producer `death` to `detritus.waste` 1.0; every consumer `death` to `detritus.carrion` 1.0 and `waste` to `detritus.waste` 1.0. `decay`: carrion 0.5, waste 0.25 (GDD §17).

**Initial succession rules** (`Cluiche/Assets/CoW/Global/Ecology/Succession/succession_rules.json`, in the DiaRules document format above; `conditions` of the system spec table are written as `guard`): the 18 rules of the Succession system spec table (@docs/specs/applications/cow/systems/draoihexworldecologysuccession/draoihexworldecologysuccession.md, "The shipped rules"), ids and conditions copied exactly, in table order. Increment, decay and band per rule (provisional where the GDD names only a threshold; Succession Feature 1 finalises):

| Rule | Band | Increment | Decay | Note |
|---|---|---|---|---|
| grassland_drought, scrub_desert, forest_drought | Year | 0.08 | 0.04 | GDD `desert_succession_increment` |
| grassland_fire, scrub_fire, forest_fire | Season | 1.0 | 1.0 | immediate; `Season` is a legal band (R2) |
| wetland_drying | Year | 0.2 | 1.0 | `1 / wetland_dry_years` with 5 years (provisional; Succession F1 owns the value) |
| tundra_cold, rainforest_canopy | Year | 0.05 | 0.05 | |
| scrub_recovery | Year | 0.04 | 0 | `direction: recovery`, `source: RECOVERY` |
| ash_recovery | Year | 0.05 | 0 | recovery |
| desert_recovery | Year | 0.005 | 0 | recovery |
| lake_inundation, lakebed_to_wetland, dry_riverbed_marker, glaciation_alpine, glaciation_tundra, glacial_retreat | Decade (`dry_riverbed_marker`: Year, R6) | 1.0 | 1.0 | hydrology rules; `dry_riverbed_marker` and `glacial_retreat` have `to: none` (retreat's target is the resolver's saved biome) |

**Ecology condition vocabulary** (`EcologyConditionFields`), the field names of slot `ecology`: the fixed fields `water`, `temperature`, `seed_bank`, `fire_intensity`, `disease_load`, `drought_stress`, `drought_years`, `years_since_fire`, `years_low_herbivore_inflow`, `river_overlay`, `health`, `ecology_state`; one field per compiled node named by its **full node id** (`producer.grass`, `nutrient.soil`, `detritus.carrion`, so the rules read `ecology.producer.grass`); `species.<id>` (one species' density); and `group.<tag>` (functional-group density). `EcologyConditionFields(const CompiledFlowGraph&, DynamicArray<String64>& names)` returns them; Feature 2's `RegisterCellFields` must register at least this set (its test checks).

### CoW adapter pieces (this feature)

`Cluiche/CoW/World/Ecology/` (namespace `CoW::Ecology`), mirroring `Cluiche/CoW/World/Hydrology/HydrologyParameterStore.h`:
- `EcologyParameterStore`: `Load(source, registry, err)` strict (sidecar through the catalogue alias, biome key list from the registry, packs applied), `Snapshot(EcologyParameters&)`, `Hash()`, `CheckSet` (uses `ParameterFile::CheckSet`, so curve keys work), `Set`, `ApplyPack`, `Reload`, `PreviewReload`, `LastDeferredKeys()`. No compiled defaults; a fault leaves it unloaded and names the key.
- `IEcologySidecarSource` (reads the sidecar text; the CoW implementation resolves the catalogue alias, tests use a string).
- `EcologyRecordStore`: reads the three record files through `PathStore` and the catalogue, checks the envelope (`format`, `version`) and calls the package loaders; `Reload()` is atomic (a failure keeps the old tables and reports the file, record and field). It owns the `LoadReport` and exposes `Records()` (`EcologyRecords`: roster, compiled graph, rule table).
- Catalogue entries and `dia validate schema` coverage for `ecology_parameters.schema.json`.

The module, stage, health and `records {action: reload}` command are Features 7 and 9.

## Public API

```cpp
namespace Draoi::HexWorld::Ecology {
    bool LoadSpecies(const Json::Value&, const BiomeRegistry&, SpeciesRoster& out, LoadReport&);
    bool LoadFlowGraph(const Json::Value&, const SpeciesRoster&, const BiomeRegistry&, FlowGraphRecords& out, LoadReport&);
    bool CompileFlowGraph(const Json::Value& flowGraph, const SpeciesRoster&, const BiomeRegistry&,
                          CompiledFlowGraph& out, LoadReport&);     // loads then compiles
    bool LoadSuccessionRules(const Json::Value&, const BiomeRegistry&, const CompositeCellFields&,
                             SuccessionRuleTable& out, LoadReport&);     // wraps Dia::Rules::RuleSet::LoadFromJson

    struct EdgeSpan { const Edge* data; uint32_t count; /* begin/end */ };
    struct CompiledFlowGraph {
        uint32_t NodeCount(NodeKind) const;   NodeIndex FirstOf(NodeKind) const;
        NodeIndex Find(Dia::Core::StringCRC id) const;           // kNoNode if absent
        NodeKind KindOf(NodeIndex) const;     Dia::Core::StringCRC IdOf(NodeIndex) const;
        bool HasTag(NodeIndex, Dia::Core::StringCRC) const;
        EdgeSpan FoodOf(NodeIndex eater) const;  EdgeSpan EatersOf(NodeIndex food) const;
        const NodeIndex* EvaluationOrder() const;   uint32_t ConsumerCount() const;   float TrophicLevel(NodeIndex) const;
        NodeIndex AshPool() const;   NodeIndex PoolOf(NodeIndex producer) const;
        float Start(NodeIndex, BiomeIndex) const;  float GrowthScale(NodeIndex, BiomeIndex) const;  float Weathering(NodeIndex pool, BiomeIndex) const;
    };

    struct EcologyParameters;   void BindEcologyParameters(Dia::Attribute::ParamBinding<EcologyParameters>&, uint32_t biomeCount);
    void EcologyConditionFields(const CompiledFlowGraph&, Dia::Core::Containers::DynamicArray<Dia::Core::Containers::String64>& names);
}
namespace Draoi::HexWorld { class CompositeCellFields; /* above */ }
```

Signatures are indicative; Feature 2 onward use these names.

## Acceptance Criteria

**CompositeCellFields (core)**
1. Reads resolve per `(slot, field)` from the last added context whose `Has` is true; a later context overrides an earlier one for the same `slot.field`; fields the later context lacks fall through; `Has` is the same lookup.
2. `SetCell` forwards the cursor to every context; reads at the cursor equal each context's own read.
3. `HasSlot` is true only for slots declared at `Add`; `Clear` forgets all; an `Add` past 8 returns false and changes nothing.
4. A live `biome` slot added after WorldGen's overrides `biome.index` and every `biome.tag.*` for the cursor cell, and reflects a changed backing array without re-adding.

**Hydro slot (A1)**
5. `hydro` registers `inundated` (bool and float, from `Inundated()`), `mean_flow`, `inundated_weeks`, `exposed_weeks`, `low_flow_weeks`, `glacier_weeks`, `glacier_free_weeks`; values at the cursor equal the simulation's (a hand-set array with distinct values per cell); a null or uninitialised simulation and out-of-range cells read 0 / false; the existing ten fields and the re-register-after-Clear behaviour are unchanged.
6. `HydrologyTestFields.h` registers the new fields; every existing Hydrology test still passes.

**WorldAssetKinds (A7)**
7. The table has 14 rows with the ids, folders and matches of the Design table (`draoi.ecology_params` twice, `cow.flow_graph` new, `Ecology/Succession/` for the rules, no `biomes.json` row); `TestWorldAssetKinds` pins every row and the lookups; no duplicate folder+match; no duplicate non-pack format id.
8. The catalogue contains every ecology file and sidecar; the catalogue check and `dia validate schema` pass on `ecology_parameters.schema.json`.

**Species**
9. A valid roster loads in file order; `Find` returns indices; every rejection returns false with an Error naming file, record and field: duplicate id, missing or empty `functional_groups`, unknown key, out-of-range value, bad enum, `competition` naming an unknown species or itself, `affinity` with an unknown biome id or tag or a weight outside (0, 1], bad `seasonal` shape (both `season` and a temperature, temperature outside [0, 1], `initial > cap`).
10. Warnings (load succeeds): `pack_hunt_bonus > 1` on a non-pack species. The report is returned complete (several faults in one file are all reported, up to 256).

**Flow graph**
11. `LoadFlowGraph` rejects: an edge to a missing node or of a disallowed kind, a consumer without `eats`, a producer without exactly one `uptake`, a producer or consumer without a `death` return, `death` fractions not summing to 1, a detritus without exactly one `decay`, duplicate ids across kinds, a consumer node naming no species or a species with no node, `reach: coastal` between two land nodes, a `to_tag` matching nothing, a pool with no or two `receives_ash`, a per-biome map naming an unknown biome id.
12. Warnings: a producer or detritus nothing eats, a pool nothing takes up, a consumer whose foods never share a biome with it, an `eats` cycle (reported once with the cycle ids).
13. `CompileFlowGraph` assigns node indices by kind then file order, builds `FoodOf` and `EatersOf` CSR tables that agree edge for edge, expands `to_tag` (explicit edge wins), builds dense `[node][biome]` tables from `start`, `growth_scale`, `weathering` (with `"*"` defaults), and compiling the same input twice gives identical tables.
14. Trophic level: producers and detritus 0; a herbivore 1 (single food) or above; a predator above its prey; an omnivore the preference-weighted mean + 1; an `eats` cycle is broken at the lowest-preference edge (tie: later in file order) for the level only, the edge stays in the tables flagged `cycleBroken`; `EvaluationOrder()` is ascending level, ties by node index; reversing the file order of two equal-level consumers changes only their index order, not validity.

**Succession rules**
15. A valid file loads in file order into one `Dia::Rules::RuleSet` plus the ecology fields; every rule has a counter (`threshold 1.0`, `hold`). Rejected with an Error naming the rule: duplicate id, unknown `from`/`to` biome or tag, bad `source`/`direction`/`band`, `source: FORCED`, `recovery` with `decay` > 0 or a source other than `RECOVERY`, `increment` outside (0, 1], an explicit `threshold` or `on_trigger` other than 1.0 / `hold`, a missing `counter` or `guard`, an unknown field in a registered slot, a malformed guard tree. `band: Season` is accepted for every rule kind (R2).
16. A rule with a leaf in a slot no added context declares is **disabled**: its `EnabledMask()` entry is 0, it is present in `DisabledRules()` with the slot named, it keeps its rule index, and exactly **one** Warning is raised for the rule however many leaves are missing, including a leaf nested under `and`/`or`/`not`; an unknown field in a declared slot is an Error, not a disabled rule.
16a. The normalised guard puts the `from` test first: a cell whose biome does not match is not evaluated past that leaf (checked with a counting context), a tag selector matches every biome carrying the tag, and the file on disk is unchanged by loading.

**Parameters**
17. `BindEcologyParameters` against the shipped sidecar and a 13-biome registry gives a clean `BindingReport` (no unbound, no unresolved, no count or kind mismatch), including the nine curves once Curve kind is built; `EcologyParameters` is standard-layout.
18. The shipped sidecar has the 60 scalar rows, 15 maps and 9 curves of the Design tables with the listed defaults and ranges; it loads strictly with `ParameterFile`; each constraint (`floor_min <= floor_max`, `stressed < stable < thriving`) rejects a violating `Set` naming both keys; `dia validate schema` is clean.
19. Every `biome.temperature_<season>` default equals Weather's `baseline.<season>` default for all 13 biomes and lies in [0, 1] (A5).
20. Curve defaults: each of the nine curves loads, set by key with a curve object applies, and its `ResponseCurve::FromParts` value at inputs 0, 0.5, 1 equals the GDD form (linear, and `1 - d` for the temperature growth fit).
21. `EcologyParameterRules` marks exactly `biome.soil_depth` and `biome.density` as init-only; `params set` of one is refused with a Warning and takes effect at the next `Initialise`.

**Shipped data**
22. `species.json` loads with zero Errors and zero Warnings: 15 resident consumers plus `wild_goose` (visitor) and `salmon` (run), every affinity biome exists in `Global/World/biomes.json`, every competition target exists.
23. `flow_graph.json` compiles with zero Errors: 4 producers, 17 consumers, 2 detritus, 1 pool, `AshPool()` is `nutrient.soil`; the only Warnings are listed in a pinned set; the evaluation order (ids) is pinned as a golden list.
24. `succession_rules.json` is a valid DiaRules document with the 18 ids of the Succession table in order, the three fire rules at band `Season`, and `dry_riverbed_marker` and `glacial_retreat` with `to: none`; loaded against a composite with `terrain`, `biome`, `hydro`, `ecology` and `succession` it has 0 disabled rules; without `succession` exactly `glaciation_alpine`, `glaciation_tundra` and `glacial_retreat` are disabled; without `hydro` exactly the six hydrology rules are disabled; with neither, the six; in each case one Warning per disabled rule and no Error.
25. `EcologyConditionFields` over the shipped graph contains every `ecology.*` field the 18 rules name.

**CoW adapter**
26. `EcologyParameterStore` loads the shipped sidecar against the real biome registry; `Snapshot` fills `EcologyParameters` with the sidecar defaults; `CheckSet`, `Set`, `ApplyPack`, `Reload` behave as Hydrology's store (strict set, atomic pack, init-only keys deferred); a broken sidecar leaves it unloaded and names the key; curve keys are settable.
27. `EcologyRecordStore` loads the three files, rejects a wrong `format` or `version` naming the file, and `Reload` is atomic: a fault leaves the previous tables in place and returns the report.

## Files Touched

| File | Layer | Change |
|---|---|---|
| `Draoi/HexWorld/DraoiHexWorld/CompositeCellFields.h/.cpp` | Draoi (core) | New (U1, pre-approved) |
| `Draoi/HexWorld/DraoiHexWorldHydrology/HydrologyFieldContribution.cpp` | Draoi | Edit: 7 hydro fields (A1, U4) |
| `Draoi/HexWorld/DraoiHexWorldHydrology/Testing/HydrologyTestFields.h` | Draoi | Edit: register the 7 fields |
| `Draoi/HexWorld/DraoiHexWorldEcology/*` (see Package layout), `dia.draoi.hexworldecology.architecture.module.md`, `.vcxproj` | Draoi | New package (U4) |
| `Draoi/Tests/DraoiTests/Ecology/TestEcologySpecies.cpp`, `TestEcologyFlowGraph.cpp`, `TestEcologyCompile.cpp`, `TestEcologyRuleFile.cpp`, `TestEcologyParameters.cpp` | Tests | New |
| `Draoi/Tests/DraoiTests/TestCompositeCellFields.cpp` | Tests | New |
| `Draoi/Tests/DraoiTests/Hydrology/TestHydrologyFieldContribution.cpp` | Tests | Edit |
| `Cluiche/CoW/World/AssetBundle/WorldAssetKinds.h` | CoW | Edit (A7) |
| `Cluiche/CoW/Tests/HexWorldAssetBundle/TestWorldAssetKinds.cpp`, `TestCatalogueFormatIdTypes.cpp` | Tests | Edit |
| `Cluiche/CoW/World/Ecology/EcologyParameterStore.h/.cpp`, `EcologySidecarSource.h`, `EcologyRecordStore.h/.cpp`, `EcologyParameterRules.h/.cpp` | CoW | New |
| `Cluiche/CoW/Tests/Ecology/TestEcologyParameterStore.cpp`, `TestEcologyRecordStore.cpp` | Tests | New |
| `Cluiche/CoW/Tests/Draoi/TestCoWEcologyShipped.cpp` | Tests | New (shipped data; pattern `TestCoWWeatherShipped.cpp`) |
| `Cluiche/Assets/CoW/Global/Ecology/ecology_parameters.schema.json`, `species.json`, `flow_graph.json`; `Global/Ecology/Succession/succession_rules.json` | Assets | New |
| `Cluiche/Assets/CoW/assets.catalogue.json` | Assets | Edit: aliases |
| `Cluiche/CoW/CoW.vcxproj`, `CoWTests.vcxproj`, `DraoiTests.vcxproj`, `DraoiHexWorld.vcxproj` (+ filters), `Cluiche.sln` | Via `dia docs vcxproj-add` / `dia scaffold module` |

**Draoi edits pre-approved by the user 2026-12-18 (U4):** the new package `DraoiHexWorldEcology`, `CompositeCellFields` in core, the `HydrologyFieldContribution` extension. The `HydrologyTestFields.h` change is the test-helper half of that extension. Anything else in Draoi (for example a `HasSlot` on `WorldCellFields`) would stop and ask. **No Dia edits** here: Curve kind and DiaRules Counter Rules (separate approvals) are dependencies, not changes in this feature.

## Binding Decisions

| ID | Decision | How this feature complies |
|---|---|---|
| PD-001 | StringCRC for ids | Node, species, rule, tag ids are `StringCRC`; the compiled graph stores indices |
| PD-004 | No STL containers in public APIs | `DynamicArray`/`DynamicArrayC`, `EdgeSpan`; jsoncpp only at the loader boundary |
| PD-011 to PD-014 | Draoi layer: plain libraries, no modules | The package loads parsed JSON; files, envelopes, catalogue and stores are CoW |
| AD-003 | GDD owns mechanics and constants | Constants from `A1_TuningParameters`; deviations under GDD differences |
| U1 | Composite cell fields; disabled rules | `CompositeCellFields`, one Warning per disabled rule |
| U2 | Curves are a DiaAttribute kind | The nine fit/health curves; those rows and tasks wait for Curve kind |
| U6 | Succession counters through DiaRules | The rule file is a `RuleSet` document; the loader wraps `RuleSet::LoadFromJson` and keeps ecology fields as `extra` |
| R2 | Rules may use any band Season..Century | The `band` field accepts all four; the shipped fire rules are `Season` |
| U3 | Per-pool rates on pool records | `leach_rate`, `transport_rate`, `flood_silt_rate`, `weathering` map |
| U4 | Draoi pre-approval | Scope listed in Files Touched; nothing beyond it |
| A1, A5, A6, A7, A8 | Hydro slot, normalised temperatures, `draoi.biomes` keyRef, WorldAssetKinds, raw-JSON loaders | Each has its own section above |
| R1 | Records fail loudly | Any Error blocks the load; no fallback roster or graph |

## Test Plan

| File | Suite | ACs | `--layer` |
|---|---|---|---|
| `TestCompositeCellFields.cpp` | `CompositeCellFields*` | 1 to 4 | draoi |
| `TestHydrologyFieldContribution.cpp` (extend) | `HydrologyFieldsContribution*` | 5, 6 | draoi |
| `TestWorldAssetKinds.cpp`, `TestCatalogueFormatIdTypes.cpp` | `WorldAssetKinds*`, `TestCatalogueFormatIdTypes*` | 7, 8 | cow |
| `TestEcologySpecies.cpp` | `EcologySpecies*` | 9, 10 | draoi |
| `TestEcologyFlowGraph.cpp`, `TestEcologyCompile.cpp` | `EcologyFlowGraph*`, `EcologyCompile*` | 11 to 14 | draoi |
| `TestEcologyRuleFile.cpp` | `EcologyRuleFile*` | 15, 16, 16a | draoi |
| `TestEcologyParameters.cpp` | `EcologyParameters*` | 17 (binding mechanics: standard layout, map capacity, curve binding, on a small fixture sidecar in `Testing/Data/`) | draoi |
| `TestCoWEcologyShipped.cpp` | `CoWEcologyShipped*` | 8, 17, 18, 19 (Weather parity), 20, 22 to 25 | cow |
| `TestEcologyParameterStore.cpp`, `TestEcologyRecordStore.cpp` | `EcologyParameterStore*`, `EcologyRecordStore*` | 21, 26, 27 | cow |

Package tests use the neutral fixtures in `Testing/Data/` and `BiomeTestRegistry.h`, never the shipped CoW assets. Shipped-data tests are CoW content tests, like Weather's.

## GDD differences

1. **Health weights** are GDD `A1_TuningParameters.md` §14 values (0.4, 0.4, 0.2); an earlier system-spec default of 1/3 was corrected on 2026-12-18 (R7).
2. **Ash target pool** is the pool record flag `receives_ash`, not a parameter: `ParameterFile` has no string kind (`AttributeSchema::KindFor` accepts float, int, bool, enum only), so "a pool id string in the sidecar" cannot be stored.
3. **Fuel tag on all three land producers**, not only trees: the shipped rules need Grassland and Scrub fires and the GDD's ignition defines fuel as grass + shrub + tree biomass (`A1_TechnicalSpec.md` §15.9).
4. **Per-biome producer and pool starts and growth scale** live on the node records (extending U3), not in the sidecar: the system spec put "pool starts, producer starts" in per-biome sidecar maps, which would make a new producer or pool a sidecar edit.
5. **`forest_drought`** reads `ecology.drought_years > 6` (S7). The GDD has `drought_stress > forest_drought_threshold`, and `A1_TechnicalSpec.md` §2 defines `drought_stress` as cumulative **seasons**, not a [0, 1] transient; `forest_drought_threshold` has no value in A3's tuning table. The 6 is provisional. Succession Feature 1 settles the unit.
6. **Not shipped as rows:** `YEAR_QUALITY_*` (testbed presets, C6), `EXTREME_WEATHER_*` (optional in the GDD, no feature owns it), dragon pressure and clan-combat constants (step 9, S-4), `tended_lapse_threshold`, `biome_succession_minimum_years` (Succession), the Layer 2 token constants (Herds), and the per-species `herd_event_threshold` / `min_route_length` (Herds).
7. **`wetland_drying` increment** is the number 0.2 (`1 / wetland_dry_years` at 5 years, the value Succession F1 owns), not a formula, because a rule increment is data and no succession parameter exists yet.
8. **`to_tag` edges** implement the GDD's "species to group" predation (§1a) inside the node-to-node graph.

## Open Design Questions

1. **Per-biome node data on records.** Starts, growth scales and weathering are on the node records (data-only roster) rather than in the sidecar (live-tunable through `params set` and packs). The cost: tuning them needs `records {action: reload}`, no packs. If tuning panels want sliders for producer starts, a later feature adds a sidecar override map per producer id.
2. **Composite override granularity.** Specified: per `slot.field` fall-through. The alternative is per slot (a later context that declares a slot hides that slot entirely from earlier ones), which prevents a half-overridden `biome` slot but needs every field re-registered. Per field is safer for partial contexts and costs nothing today because ecology's live `biome` slot registers the full tag set.
3. **Normalised guard.** The loader wraps every guard with the `from` test and injects `threshold`/`on_trigger`, so the file stays short but a debug row shows a leaf the author did not write. If that confuses authors, the file would carry the `from` test explicitly and `from` would become documentation only.

## Status

`Approved` (2026-12-18, user, batch approval U12). Plan: @docs/specs/applications/cow/systems/draoihexworldecology/ecology-data.plan.md. Sidecar curve tasks wait for the Dia Curve Kind feature to be Done; every other task can start earlier.
