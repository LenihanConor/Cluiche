# Ecology Readiness Audit (2026-12-18)

**Scope:** DraoiHexWorldEcology (F1–F12) and DraoiHexWorldEcologySuccession (F1–F5), audited against code at `c717da59f` before writing feature specs and plans. Herds and EcologyTestbed are out of scope; their gaps are listed at the end for later.

Each gap ends in one of three ways: **Fixed** (applied to the system spec body), **Decided** (a design decision; folded into the system spec and its Resolved Design Decisions), or **Routed** (owned by a named feature or spec). "U" marks a decision the user made on 2026-12-18; everything else is a default taken during the audit.

## User decisions (2026-12-18)

| # | Decision |
|---|---|
| U1 | **Composite cell-field context in DraoiHexWorld core.** A generic `CompositeCellFields` (`Draoi/HexWorld/DraoiHexWorld/`) chains several `IConditionContext`s, with later contexts overriding earlier slots. Ecology builds one from WorldGen's (`terrain`, `biome`), Hydrology's (`hydro`), its own (`ecology`, plus a live `biome` slot built from `EcologyFields::biome` that overrides WorldGen's, so `biome.tag.*` is correct after a transition) and Succession's (`succession`) when present. **Rule loading:** a rule whose conditions name a slot that is not registered (Succession or Hydrology absent) is **disabled** with one Warning per rule and shown on the card; an unknown field in a registered slot, an unknown biome or any schema fault fails loudly (health Failing, R1). |
| U2 | **Curves are a DiaAttribute value kind.** A new Dia feature spec, `docs/specs/applications/dia/systems/diaattribute/curve-kind.md`, adds `AttributeKind::Curve` (a sidecar value holding a `ResponseCurve` definition, settable by key, hashed, packable) and a bell shape (`kBell`) to `Dia::UtilityAI::ResponseCurve`. It is a Dia change and needs its own approval (not covered by U4). Ecology F1 depends on it. |
| U3 | **Per-pool nutrient rates live on the pool records** in `flow_graph.json` (`leach_rate`, `transport_rate`, `flood_silt_rate`, per-biome `weathering` map keyed by biome id). A new pool stays a data change. Tuned through `records {action: reload}`, not params or packs. The ash target pool stays a parameter (a pool id string, validated at compile). |
| U4 | **Draoi pre-approval** for: the new packages `DraoiHexWorldEcology` and `DraoiHexWorldEcologySuccession` (all files), `CompositeCellFields` in DraoiHexWorld core, and extending Hydrology's `hydro` slot (`HydrologyFieldContribution`) with `inundated`, `mean_flow`, `inundated_weeks`, `exposed_weeks`, `low_flow_weeks`, `glacier_weeks`, `glacier_free_weeks`. Plans record "pre-approved by the user 2026-12-18 (U4)". Any other Draoi edit, and every Dia edit, still stops and asks. |
| U5 | **Steps 5–7 run every Season** (predation and carrion, starvation and disease, reproduction), at the GDD's per-Season rates, with breeding windows by season. The Year band keeps step 8 full move, 11 guardrails, Year succession rules + resolver, `OnYear`, S2. Seasonal visitors and runs breed, starve and are hunted like any consumer while present, so the Season "feast" pass and births booked at departure/spawn are dropped. GDD deviation (fold back through the GDD session). Layer 2 timing: the Season band brackets steps 3–7 and S1. Feature 4 measures the larger Season band against 16 ms. |
| U6 | **Extend DiaRules for succession counters.** New Dia feature spec `docs/specs/applications/dia/systems/diarules/counter-rules.md`: per-rule `on_fail` actions and per-instance rule state (a counter per rule per instance, increment/decay/threshold), evaluated over an `IConditionContext` with a cursor, batch-friendly for 6,656 cells × 18 rules. Succession rules become a DiaRules `RuleSet` plus ecology's extra fields (`from`, `to`, `source`, `direction`, `band`). Ecology F5 evaluates through it. A Dia change; this approval covers writing the spec, the spec's approval covers the code. |
| U7 | **Engine limit edits approved** (user 2026-12-18): `Bus::kMaxTypes` 32 → 64 (Dia; owner Eco F7), `WorldCellFields::kMaxFields` 128 → 256 (Draoi core; owner Eco F2), a `%.9g` float writer in `HexWorldSaveCodec` keeping bit-exact round trips (Draoi core; owner Eco F8). The drafts' workarounds (one envelope type, field truncation, 17-digit floats) are dropped. |
| U8 | **DiaScalarField for the pressure fields** (`prey_scent`, `predator_scent`, `dragon_scent`, `carrion_scent`, `water_gradient`) through an odd-q `CFieldTopology` adapter in the ecology package over `HexTopology`; serial; determinism tested. Owner Eco F4. |
| U9 | **Two more Dia edits approved:** a DIA_DEBUG-only `ConditionExpr::EvaluateLeaves` per-leaf trace in DiaCondition (owner: DiaRules counter-rules; feeds Succession debug rows), and `Mailbox::kMaxTypes` 32 → 64 if it is tied to `Bus::kMaxTypes` (owner: Eco F7 task 3). |
| U10 | **`ResponseCurve` moves down to DiaMaths** (with `kBell`); DiaAttribute's `Curve` kind uses it directly; all users move to the new header. Replaces the `CurveDef` mirror + parity test. Owner: Dia curve-kind. |
| U11 | **Counter-rules perf gates accepted:** 1 ms per band's rules, 4 ms for all 18 at Large in Release; the load-time field-reader cache is the fallback. |
| U12 | **Batch approval:** all 19 feature specs Approved 2026-12-18 by the user; plans Not Started. |

## Defaults taken (fold into specs)

| # | Gap (where) | Resolution | Owner |
|---|---|---|---|
| A1 | Hydro slot lacks the week counters, `inundated`, `mean_flow` (Eco Status; Succ:160, 479). Named owner Hydrology F3 closed without it | Ecology F1 first task extends `HydrologyFieldContribution` (U4), because F1 validates the shipped hydrology rules against the `hydro` slot | Eco F1 |
| A2 | `soilMoisture` is the raw store, not wetness (Eco:111) | Ecology computes wetness exactly as `HydrologySnapshot::SoilMoisture` does (store / effective soil capacity, 1.0 on inundated cells). F7 task 0 picks the accessor | Eco F7 |
| A3 | `Inundated()` returns last week's value during a step (Eco:98, 114) | **Accept the one-week lag**: ecology reads the committed `Inundated()`. Documented in Inputs. Floods still use the same-step working `flooded` | Eco F7 |
| A4 | No CoW seam for ecology to read hydro and weather working copies | CoW `IHydroWorkingView` and `IWeatherWorkingView` (pattern: `HydrologyInputResolver.h` `IWeatherWorkingView`), reached through `ModuleRef` | Eco F7 |
| A5 | Weather temperature is normalised [0, 1]; seasonal `temperature_above: 8.0` and the `temperature_<season>` maps assumed degrees (Eco:328, 141) | All ecology temperatures are normalised [0, 1] (example becomes `0.55` / `0.35`). When `EcologyModule` is present its provider is the baseline source of truth; Weather's own table is the fallback with no provider | Eco F1, F7 |
| A6 | Biome envelope is `draoi.biomes`, keyRef `draoi.biomes/biomes[].id`, not `cow.biomes` (Eco:141) | Fixed | Eco F1 |
| A7 | `WorldAssetKinds.h:31–36`: `cow.ecology_params`/`cow.ecology_start` ids, stale `Ecology/biomes.json` row (asserted by `TestWorldAssetKinds.cpp`), succession rules under `Succession/` not `Ecology/Succession/`, no `flow_graph.json` row (array size 14) | Ecology F1 first task fixes all rows and the test | Eco F1 |
| A8 | `JsonDefinitionLoader` deserialises through DiaReflect; nothing in CoW/Draoi uses it; the spec's `LoadSpecies(const Json::Value&)` takes raw JSON | Records load as raw `Json::Value` through package validators, like `BiomeRegistry`. Sidecar validation via `dia validate schema` stays | Eco F1 |
| A9 | Built Hydrology offers layers through `IHexWorldFieldOffer`, not direct `CellLayerRegistry::Register` (Eco:441) | Follow Hydrology: `EcologyFieldOffer` | Eco F9 |
| A10 | `RandomStreamModule` has its own save participant | The package owns two `RandomStream` values (`ecology`, `ecology.tokens`) seeded from the ecology seed and saved in `cow.ecology`; no `RandomStreamModule` stream | Eco F2, F8 |
| A11 | World board has 32 slots shared with Weather | Ecology writes at most 3 board values (one `EcologyWorldSummary` POD: state counts, nutrient total, group totals for up to 8 tags) | Eco F7 |
| A12 | Step 12 "evidence" has no content; Layer 3 is deferred | Step 12 is a declared no-op (like step 9) until Layer 3. Succession's "before step 12" sentence is removed | Fixed |
| A13 | Hydrology status lines stale (Eco:585, 646: "F3 in progress") | Hydrology is Done (F1–F6 + coupled spin-up) | Fixed |
| A14 | `IEcologyBandHooks` is owned by no feature; `AfterMigration` takes a `const` view but Herds' T4/T5 write carrion, trampling and `route_memory` | Eco F4 owns the hooks and the call-order tests; `AfterMigration(TimeBand, EcologyFields&)` | Eco F4 |
| A15 | No feature publishes `BiomeTransitionComplete`/`BiomeRecoveryProgressed`, and nothing subscribes to `BiomeTransitionComplete` (Weather has `QueueBiomeChange`; Hydrology has a stage biome edit) | Succession F4 publishes (through `EcologyModule`) and wires the Weather and Hydrology subscribers | Succ F4 |
| A16 | `OnYear(sim)` text vs `OnYear(view, out)` signature | The signature wins | Fixed |
| A17 | Feature 7 still "needs Hydrology Feature 3 (null arrays before it)" | Hydrology is built; F7 fills every array | Fixed |
| A18 | Curves in the sidecar (Eco:150) | U2 | Dia curve-kind, Eco F1 |
| A19 | Per-pool maps (Eco:151, 309–313) | U3 | Eco F1, F10 |

### Succession

| # | Gap | Resolution |
|---|---|---|
| S1 | `Biome.AlpineMountain`, `Biome.TundraBoreal` don't exist (Succ:150–151, 171, 348) | `Biome.Alpine`, `Biome.Tundra` |
| S2 | "pure CoW-Shared logic" (Succ:19) | Draoi package + CoW adapter |
| S3 | Old name `BiomeSuccessionTriggered` (Succ:90) | `EcologySuccessionTriggered` |
| S4 | "All five rules" (Succ:176); `glacier_weeks` for retreat (Succ:172) | Six; `glacier_free_weeks` |
| S5 | `SuccessionSaveParticipant` (Succ:175), "save participant" (F4) | Records inside `cow.ecology` |
| S6 | Recovery rules have source "(recovery)", not in the enum | New source `RECOVERY` |
| S7 | `forest_drought` reads `ecology.drought_stress > 6` (a [0, 1] transient) | `ecology.drought_years > 6`; F1 checks A3 TechnicalSpec §4 and notes it if the GDD differs |
| S8 | "River cell" and "Ocean/Lake role" have no slot field | `ecology.river_overlay` (registered) and `biome.tag.water` |
| S9 | Staging allows glaciation only from Tundra and Alpine; rules use `from: land` | Staging row: any `land` biome → Alpine or Tundra by glaciation; retreat bypasses staging |
| S10 | Health Degraded on a bad rule (Succ:295) vs ecology R1 | Failing, as ecology (U1 covers absent slots) |
| S11 | Stale "amendments 1–4" references (Succ:387, 392) | Replaced by ecology feature numbers |
| S12 | `HydrologySnapshot` as the source of the hydro signals (Succ:164) | The `hydro` slot (A1) |
| S13 | No file or format for `SuccessionData` (staging, legacy, visual/recovery params, bonuses) | Scalars in sidecar `Global/Ecology/Succession/succession_parameters.schema.json` (format `draoi.succession_params`); staging and legacy tables as records `Global/Ecology/Succession/succession_data.json` (envelope `cow.succession_data`), raw JSON + package validator |
| S14 | Legacy rows for Lake ↔ land were TBD | No deltas; the role-change re-initialisation does the work. Marker none |
| S15 | Who registers the `succession` slot: Succ:60 says ecology, the API puts it on `SuccessionSimulation` | `SuccessionSimulation::RegisterCellFields` registers it; ecology adds that context to its composite when a resolver registers |
| S16 | "inspector" in debug (Succ:7, 31) | Detail rows through `CellDetailRegistry`; DiaCellLayers owns the inspector |

## Cross-feature reconciliation (after drafting, 2026-12-18)

| # | Conflict or orphan | Resolution | Owner |
|---|---|---|---|
| R1 | Ash pool: F10 `ash_target: true` vs F1 `receives_ash` (no string params, so U3's "ash pool parameter" is impossible) | `receives_ash: true` on exactly one pool record, validated at compile | F1, F10 |
| R2 | Succ F1 needs fire rules at `band: Season` (`fire_intensity` decays fast); F5 rejects Season | Rules may use any band Season..Century | F1, F5 |
| R3 | Package band enum named differently (F2/F3 vs F4) | `Draoi::HexWorld::Ecology::EcologyBand {Season, Year, Decade, Century}` owned by F2; hook signatures use it (CoW `TimeBand` stays CoW) | F2, all |
| R4 | `state_streak`: U8+128 (F3) vs F32 (F8) | `int8_t` in fields, saved as F32 with an integer range | F2, F8 |
| R5 | Seam additions asked by Succession: `OnCommit()`, `ruleId` on triggers, `FORCED` source, slot registration | `ISuccessionResolver` gains `OnCommit()` and `RegisterCellFields(CompositeCellFields&)` (default no-op); `Trigger{cell, ruleId, to, source}`; sources include `RECOVERY` and `FORCED` | F5, Succ F2 |
| R6 | Dry riverbed marker band | Year band, 5-year marker held while dry (GDD A3 §10b, CHANGE-050) | system specs, Succ F1 |
| R7 | Stale parent facts | Health weights 0.4/0.4/0.2 (A1 Tuning §14); `fuel` on grass, shrub, tree; `cover` on shrub, tree; per-biome starts and `biomeGrowth` on node records (extends U3); cluster catalogue is records `event_catalogue.json` (`cow.event_catalogue`) | system spec, F1, F6 |
| R8 | Stale parent placement facts | `EcologyFieldOffer` in CoW; state distribution is card + metrics + world board, not a history aggregate; `route_memory` and `tended*` are saved state; module instances go in stage manifests (not `cow_main.diaapp`); `minMeanFlow` default dropped | system spec |
| R9 | Year counters `drought_years`, `years_since_fire`, `years_low_herbivore_inflow`, `local_extinction_flags` | Owned by F4 | F3, F4 |
| R10 | Nexus/hearth flags have no source | Succ F2 `Initialise` takes optional `SuccessionSites`; Succ F4 fills it from a CoW `WorldGenerationModule` site accessor | Succ F2, Succ F4 |
| R11 | New saved fields from F4/F5/F11 (`recovering_count`, latest `passability`, `low_flow_weeks`, `frozenWeeks`, `lowFlowMax`) | Each owner adds them to the Draoi saved-field list; F8 saves whatever the list holds | F2, F4, F11, F8 |
| R12 | Layer 2 timing with U5 | Season band brackets steps 3–7 + S1; Year band has no population bracket (T4 lifecycle only) | system spec, F4 |

## Out of scope today (for the Herds and EcologyTestbed passes)

- Herds: stream name `DraoiHexWorldEcology.tokens` vs `ecology.tokens`; events still in `cow_worldsim.diagamemessages` and not `Ecology<Thing>`-named; header claims and the owed EcologyTestbed amendment. `AfterMigration` mutability is fixed here (A14).
- EcologyTestbed: Draft, needs re-approval; `HexWorldTestbedHost` is not built (HydrologyTestbed F1 Not Started); line 286 claims everything built; pinned-climate ownership (Eco F12 owns presets, the testbed consumes them); no Hydrology SimRunner adapter precedent for Living mode.
- BACKLOG rows 100–102 carry stale status ("Hydrology F3", testbed "Approved"); updated with this pass.
- Hydrology's own system spec feature table still says Approved for Done features and links a missing plan.
