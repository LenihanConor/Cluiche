# Feature Spec: Inspector Topic Coverage

**Parent:** @docs/specs/applications/dia/systems/diainspectordatacontract/diainspectordatacontract.md
**Status:** Done (2026-12-16)
**Depends on:** Features 1–4

## Summary

After this feature, a missing data source or a mismatched topic name fails a check instead of showing an empty panel. The game reports which topics it publishes. The editor already reports which topics each inspector subscribes to. A check compares the two per game and stage, and fails unless the gap is listed with a reason and an owner.

## Problem

Nothing tells you an inspector has no publisher in a given game. The Blackboard inspector was empty in every game, `app.state` was never published, and the AI inspector subscribed to names the game never sent. Each was found by hand.

## Design

- **Game side:** a Main query `debug.topics` on the game's `QueryRegistry` returns `{topics: [{name, mode, count, lastPublishMs}]}` for every topic published since start. `DebugServer` records this when it publishes; that covers sources, the inspector stream and direct `PublishTopic` callers such as Perf.
- **Editor side:** each inspector's `<prefix>.get_state` already lists its subscribed topics (Feature 1).
- **Check:** a Feature 5 style E2E check `topic_coverage` in `Cluiche/Tests/E2E/editor_checks.py`. Against a live game (F6 fixture) it loads every live inspector and waits a bounded time. It then fails for each subscribed topic missing from `debug.topics`, and for each topic with a publisher but no data in the inspector, unless the pair is listed in `Cluiche/Tests/E2E/inspector_topic_gaps.json`.
- **Gaps file:** entries keyed by stage name (every covered stage is a CluicheTest stage) and `<inspector prefix>/<topic>`, each with a reason and an owner (backlog row or spec). A listed gap that no longer reproduces fails too, so the file cannot go stale.
- **Journey:** `scenarios/cluicheeditor/topiccoverage/test_topic_coverage.py`, run for `cluichetest/DummyStage` and `cluichetest/ArenaTestStage` at first.

## Acceptance Criteria

| # | Criterion |
|---|-----------|
| AC1 | `debug.topics` lists every topic published since start, including direct `PublishTopic` callers (GoogleTest) |
| AC2 | The check fails on an unlisted missing publisher and on an unlisted name mismatch (harness unit tests with fakes) |
| AC3 | A listed gap passes; a listed gap that no longer reproduces fails |
| AC4 | The coverage journey passes on both stages with the gaps file stating every remaining gap (at least the three in Initial Known Gaps), each with an owner |
| AC5 | Seeding the old AI names in a fake reproduces the mismatch as a failure (the regression this feature exists for) |

## Initial Known Gaps

The gaps file starts with these entries (decided 2026-12-16, user: fold into the gap list, no separate backlog rows). Each is listed for every covered stage and fails the check once it stops reproducing, so it must be removed when fixed.

| Inspector | Topic or command | Reason | Owner |
|-----------|------------------|--------|-------|
| `scalarfield_inspector` | `scalarfield.state` | No game publishes it; the data lives in the ScalarField test stage | This feature's gap list; fix is a SimPU publisher module in that stage |
| `asset_runtime_inspector` | `asset_runtime.transitions`, `asset-runtime-get-all-states`, `asset-runtime-get-stage-deps` | `RegisterAssetRuntimeCommands` is called only from tests and nothing publishes the transitions topic; the plug-in uses commands, not state topics | This feature's gap list; fix is to register the commands in a game and publish transitions |
| `ai_inspector` | `ai_budget.state`, `utility_ai.state`, `rules.state`, `htn.state` | `AIDecisionTestStage` hosts no `AIBudgetModule` or AI entities, and the plug-in has no UI (Feature 4 AC3 blocked) | Feature 4; backlog row "DiaAIInspector UI" |

## Binding Decisions

| Decision | How this feature complies |
|----------|---------------------------|
| IDC-005 | Editor topic lists come from the base-class `get_state` |
| EVR-002 | Pass/fail is native state with bounded waits |
| EVR-005 | The journey is an ordinary pytest test with the `journey` marker |

**Sign-off (AD-001), given 2026-12-16 with the approval:** `DebugServer` (Dia) gains published-topic bookkeeping and a `debug.topics` query. No new Dia header.

## Open Design Questions

1. **A static check as well?** A `dia check` that greps `RegisterGameTopic` names against game-side `GetTopic()` names would catch mismatches without running a game. It is cheap, but name strings are spread across constants. Recommendation: add it only if the runtime check proves too slow for precommit use.
2. **Which stages to cover.** Coverage is per stage, because content inspectors depend on stage content. Start with two stages. Add a stage when a content inspector's journey lands (F7).

## Resolved Design Decisions

- **Gaps keyed by bare stage name (2026-12-16).** Every covered stage belongs to CluicheTest, so `<app>/` added nothing; revisit when a second app is covered.
- **AssetRuntime is not covered (2026-12-16).** It is not a `LiveConnectionPluginBase` and talks through commands, so it has no `get_state` topics. Its commands and `asset_runtime.transitions` stay listed under Initial Known Gaps as prose; a future `debug.commands` coverage would need its own feature.
- **Journeys run with `allow_log_errors` (2026-12-16).** Loading `DiaAIInspector` logs one `ERR_UNKNOWN_URL_SCHEME` error (backlog row "DiaAIInspector UI"); the check asserts that is the only editor log error, but the assertion cannot read the log while the editor holds it, so it can be a no-op. Remove the marker when the AI UI lands.
- **Real first-run gaps (2026-12-16).** Beyond the three planned entries, the first live run proved economy topics (no economy sim on these stages), `app.event` (event-only) and `entity.inspect` (answers a request only) have no data on Dummy and Arena. They are listed with reasons; EntityTestStage and EconomyTestStage journeys cover them.

## Status

Done (2026-12-16). Plan: [topic-coverage.plan.md](topic-coverage.plan.md). Evidence: full GoogleTest 24,524 passed; `cluicheeditor/default` E2E includes both coverage journeys (editor-startup timeouts under machine load can show as INCONCLUSIVE skips; they pass alone).
