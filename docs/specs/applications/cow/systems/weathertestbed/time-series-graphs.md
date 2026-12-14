# Feature Spec: WeatherTestbed Time-Series Graphs

**Parent:** @docs/specs/applications/cow/systems/weathertestbed/weathertestbed.md (Feature 5)
**Status:** Deferred (2026-12-13) to HexWorldInspector F2, @docs/specs/applications/cow/systems/hexworldinspector/time-series-and-events.md
**Plan:** [time-series-graphs.plan.md](time-series-graphs.plan.md) (Deferred)

**Consolidated 2026-12-14.** The gap pass (2026-11-16), the DraoiHexWorldHydrology rename (2026-11-17) and the tool-tier amendments (2026-12-04) are folded in. Earlier text is in git history.

## Summary

WeatherTestbed has **no history, graph or export work of its own**.

- **Recording.** DraoiHexWorldWeather's layers are DiaCellHistory aggregates (world plus World Generation region groups), sampled once per applied step by World Step's `HistoryDriverModule`. The stage hosts both.
- **Seeing it.** Series, season bands, scrubbing, compare and `cells.history.export` belong to the Inspector (HexWorldInspector F2), which reads the running game.
- **Headless.** `SLOW_WeatherTestbedVerdict` keeps its own trace through the runner. The showcase's `summary.json` and `index.html` carry the per-beat series a person reviews.

## Resolved Design Decisions

1. **No in-game graph panel and no WeatherTestbed aggregate ring** (2026-11-16). *Replaced:* the system spec's weekly aggregate ring and in-game line graphs. *Why:* DiaCellHistory already records aggregates, and graphs need room the game view doesn't have.
2. **No Export history button on the card** (PD-015 live-only cards, 2026-12-04). The Inspector posts `cells.history.export` itself.
3. **Headless history export moved out** (2026-12-04), to the shared runner and Inspector if they ever need it.
4. **Deferred entirely** (2026-12-13). Nothing remains for WeatherTestbed.

## Status

**Status:** `Deferred`. Nothing to build here.
