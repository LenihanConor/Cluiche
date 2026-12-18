# DraoiHexWorldEcology — GDD Conflicts to Resolve

**For:** the DraoiHexWorldEcology `/spec-system` interview (agenda). Found 2026-10-18 while reading how DraoiHexWorldEcology connects to World Generation, DraoiHexWorldEcologySuccession, DraoiHexWorldWeather, S-2 and EcologyTestbed.

**Sources:** GDD `08_SystemsDeepDive/A1_Ecology/` (EcologySystem, TechnicalSpec), `A3_BiomeSuccession/` (BiomeSuccession, TechnicalSpec), `10_PrototypeStrategy/S2_SingleCellEcology.md`, `S3_LivingEcology.md`, `02_WorldLore/GeographyAndRegions.md`; Cluiche [worldgenerationpipeline.md](../worldgeneration/worldgenerationpipeline.md), [draoihexworldweather.md](../draoihexworldweather/draoihexworldweather.md).

**All resolved 2026-10-18** in [draoihexworldecology.md](draoihexworldecology.md) (Architecture + Deviations from GDD A1). The GDD owns intent (AD-003). Resolutions that change GDD intent are recorded as spec deviations and folded back into the GDD.

## How the pieces connect

```
World Generation ──WorldStructure (GetCurrentWorld, SD-S1-010)──► DraoiHexWorldEcology ◄── GameSpeedController (ticks)
DraoiHexWorldWeather  ──WeatherUpdated{week} + WeatherSnapshot──────► DraoiHexWorldEcology
DraoiHexWorldWeather  ◄─IBiomeSeasonalBaseline (DraoiHexWorldEcology implements)─────── DraoiHexWorldEcology
DraoiHexWorldEcology  ──BiomeSuccessionTriggered(cell, target, source)──► DraoiHexWorldEcologySuccession ──legacy writes──► DraoiHexWorldEcology cell state
S-2: DraoiHexWorldEcology equations on one cell, sliders write cell state; no DraoiHexWorldEcologySuccession, no DraoiHexWorldWeather, no neighbours
EcologyTestbed: World Generation world + DraoiHexWorldEcology + DraoiHexWorldEcologySuccession + DraoiHexWorldWeather, no dragons; WeatherTestbed must pass first
```

Design consequence: the per-cell tick logic must be pure and callable without the module, event wiring or neighbours (S-2), and also run grid-wide fed by DraoiHexWorldWeather (EcologyTestbed).

## Conflicts

| # | Topic | Conflict | Owner | Status |
|---|-------|----------|-------|--------|
| C1 | Biome vocabulary | World Generation and A1 §5 use the GDD's 8 biomes (Grassland, Temperate Forest, ...). `species.json` examples, S-2 and EcologyTestbed use lore region names as biomes (VerdantLowlands, Stormridge, Barren, Ancient Interiors) | GDD | Resolved in spec |
| C2 | Succession-output biomes | DraoiHexWorldEcology also needs Scrub, Burned/Ashland, Desertified Plain. World Generation never produces them, but DraoiHexWorldWeather's `IBiomeSeasonalBaseline` must cover them once they appear. Burned/Ashland vs Volcanic/Ashland naming collides | Spec | Resolved in spec |
| C3 | Water cells | No DraoiHexWorldEcology rules for Ocean/Lake cells (aquatic-only ecology, or none?) | GDD | Resolved in spec |
| C4 | Ecology state derivation | Thriving/Stable/Stressed/Collapsed (A1 §4) has no defined formula anywhere. S-2 uses five states (adds Depleted, Recovering) | GDD | Resolved in spec |
| C5 | Tick cadence | TechnicalSpec §1b: one tick = one season. §7/§11: Season/Year/Decade/Century bands with delta_scale 1/4/40/400. GameSpeedController ticks daily with bands. §6 says every cell finishes step N before N+1; §11 pseudo-code loops cell-outer | GDD + Spec | Resolved in spec |
| C6 | `year_quality` | Parked by DraoiHexWorldWeather (PARK-A4-001). DraoiHexWorldEcology contradicts itself: §1c rainfall-only, schema calls it a temperature modifier. S-2 has a year-quality selector but no DraoiHexWorldWeather, so it needs a stand-in rainfall source | GDD | Resolved in spec |
| C7 | Succession counters | `succession_pressure` is not in the CellState schema, yet DraoiHexWorldEcologySuccession polls it yearly. Only desert and grassland counters are written; forest, wetland, tundra and rainforest triggers in DraoiHexWorldEcologySuccession have no DraoiHexWorldEcology counter. `pressure_source` is never assigned | GDD + Spec | Resolved in spec |
| C8 | EcologyTestbed's DraoiHexWorldEcologySuccession model | EcologyTestbed describes DraoiHexWorldEcologySuccession as Barren→Pioneer→Established→Mature→Ancient + Degraded, which matches nothing in locked DraoiHexWorldEcologySuccession (biome transitions + SEEDING/ESTABLISHING/COMPLETE recovery) | GDD (EcologyTestbed) | Resolved in spec |
| C9 | DraoiHexWorldEcologySuccession ticking and ownership | DraoiHexWorldEcologySuccession "does not subscribe to SimulationTick" but runs yearly recovery and seasonal visual updates. DraoiHexWorldEcologySuccession writes legacy modifiers directly into DraoiHexWorldEcology's CellState; field ownership must be explicit | Spec | Resolved in spec |
| C10 | Grid topology | DraoiHexWorldEcology written in axial coords and assumes off-map edges (off-map recolonization). World Generation uses Dia's flat-top odd-q `HexTopology`, hard edges, Small 66×42 | Spec | Resolved in spec |
| C11 | Missing world inputs | DraoiHexWorldEcology needs `slope`, `soil_fertility`, `soil_depth`, `river_overlay`, `corridor_node`, route memory. World Generation has river cells (`waterSource`/`downstream`), `Pass` flag, elevation; no soil; Feature 9 (Regions and Sites) not specced. Decide World Generation-supplied vs DraoiHexWorldEcology per-biome defaults | Spec | Resolved in spec |
| C12 | Stale references | EcologyTestbed's 200×200 perf target; DraoiHexWorldEcology backlog row's DiaSaveGame blob API (rejected 2026-10-15, saves are JSON); S-2 cites wrong DraoiHexWorldEcology sections (§3/§4/§7 → §4/§5, §9, §10) | GDD + Backlog | Resolved in spec |
| C13 | S-2 event FSMs | Drought front, herd migration, predator wave, disease bloom are connected-cell clusters and cannot fire on one cell. "Recolonization" event is not defined in A1 §10 | GDD (S-2) | Resolved in spec |
| C14 | Population units | S-2 sliders are integers 0–500; DraoiHexWorldEcology stores 0–1 fractions of `max_density_per_cell` | Spec | Resolved in spec |

**Out of scope for now:** dragon-facing inputs (step 9, hunts, Full Fight, tended tag) and population tokens. No S-2/EcologyTestbed consumer; DraoiHexWorldEcology can define the interface without building them.

**Highest-impact:** C4 (ecology state), C5 (tick cadence), C7 (succession counter ownership).
