# Feature Spec: HydrologyTestbed History & Graphs

**Parent:** @docs/specs/applications/cow/systems/hydrologytestbed/hydrologytestbed.md (Feature 5)
**Status:** Deferred (2026-12-14) to HexWorldInspector F2, @docs/specs/applications/cow/systems/hexworldinspector/time-series-and-events.md

**Rewritten 2026-12-14.** This replaces the 2026-11-24 design and its 2026-12-04 amendment. Earlier text is in git history.

## Summary

HydrologyTestbed has **no history, scrub, graph or export work of its own**, the same as WeatherTestbed Feature 5 (deferred 2026-12-13).

- **Recording.** DraoiHexWorldHydrology Feature 5 records its eight layers as DiaCellHistory aggregates and emits its five event types. World Step's `HistoryDriverModule` samples once per applied step. The stage hosts both, so nothing is added here.
- **Seeing it.** Series, scrubbing (including scrubbing a flood from its peak back to its onset), events and export belong to the Inspector (HexWorldInspector F2), which reads the running game.
- **Headless.** The SLOW tests keep their weekly summary in the report detail. A full series export from a run, if needed, is an Inspector or runner request, not testbed work.

## Resolved Design Decisions

1. **Deferred to the Inspector** (2026-12-14). *Replaced:* a `hydrologytestbed.series` event per week, a `dia.cell_history` export from the card and from each headless run, and a scrub-from-peak-to-onset acceptance test in the stage. *Why:* history belongs to the Inspector (PD-015 tool tiers). DraoiHexWorldHydrology's readiness amendment (2026-12-13) also cut the `hydro.totals` event, and WeatherTestbed made the same move.

## Status

**Status:** `Deferred`. No plan and no code. If HexWorldInspector F2 needs a hydrology-specific hook, it's specced there.
