# Research: Evaluate — CluicheEditorFactory

**Input:** docs/research/cluiche_editor_factory/ideate.md (after the 2026-12-05 edits)

## Why a stack, not scores

The ideate candidates are not rivals:
- C4 (DBOS) is a run-store swap inside C1.
- C5 (Enforced Skills) is C1's policy and test-integrity layer.
- C6 and C7 compete only for one layer each (run store and host).
- Enablers E1 to E6 sit under every option.

Weighted totals would hide that, so this record lists one decision per layer (user direction, 2026-12-05). An earlier scored draft ranked C1 first at 3.95, C4 at 3.40 and C5 at 3.35; it is superseded by this record.

## The stack

| # | Layer | Choice | Status | Rejected / deferred (why) |
|---|-------|--------|--------|---------------------------|
| 9 | Qualification | pytest tiers in `Cluiche/Tests/E2E`: fast (mocked AI adapters) and slow (real calls, small budget, required before "ready"). Fault flags honoured only under a factory test flag. Becomes the factory's regression suite | Decided (cut 7) | Bespoke qualification rig: duplicates the harness |
| 8 | Fabric (observability + control) | **Separate app with the same shape as `dia_console`** (user, 2026-12-05). It is its own package and command, using a FastAPI app on `127.0.0.1` with an ephemeral port in a pywebview native window, and closing the window must not affect runs. It reads the journal and calls the factory's control API. Views: run list, plan graph, artifact viewers, decisions, attention inbox, "View in Perfetto" via a `dia perf convert` adapter. Network view polished after qualification. It borrows `dia_console`'s shell and execution patterns, and extracts shared code only if both apps need it | Decided | Pages inside `dia_console`: the user wants them kept separate. Editor plug-in (C7): dies when the editor is rebuilt or relaunched mid-run. Temporal UI (C6): needs a Temporal server |
| 7 | Knowledge | `authority` / `validation` / `validated_on` frontmatter on existing specs, module.md and steering; 3–5 plug-in pattern docs; staleness via `dia check spec-sync` plus dated review; repo-checked only, never memory | Decided (cut 4) | New knowledge store: no new capability |
| 6 | Activity catalogue + planner + context | YAML activity definitions referencing existing skills, a headless overlay, and the skill hash pinned per run. The planner is a judgement-profile activity returning a schema-typed production plan. Context is assembled from each definition's declared knowledge inputs | Decided (cut 5) | Rewriting skills: duplicates the instructions |
| 5 | Policy + ledger | Policy file (model allowlist per profile, per-activity and per-run caps, write roots, approval rules). Ledger reserves each call's `--max-budget-usd` before dispatch and settles from `total_cost_usd`, charging the cap if missing. Permission deny rules on tests, oracles, specs and acceptance journeys. Precommit test-integrity gate | Default | Hooks as the enforcement point: they fail open on exit 1 or timeout (docs: use permission rules). Exact accounting: dropped by the user |
| 4 | Run state + recovery | JSONL journal per run under `Cluiche/out/CluicheEditorFactory/runs/<id>/`, behind an interface. Single writer. Idempotency keys. Reconcile probes for git, file writes and paid calls; builds and tests just re-run. The event contract is fixed here and consumed by Fabric | Decided (cut 6) | DBOS (C4): deferred swap if the journal proves fragile. Temporal (C6): server weight |
| 3 | Worker | `claude -p --output-format json` with a judgement profile (`--json-schema`, cheaper model, low turns, read-only) and a construct profile (full tools inside write roots). Estimated cost accepted | Decided | Own SDK loop (C2): exact accounting not required. Interactive session as orchestrator (C5): fails the deterministic-executor must |
| 2 | Verification | Playwright for Python over CDP (pinned version, vendored CEF patch) for the UI; `DiaClient` over the editor's DiaDebugServer for native state; ARIA-snapshot and same-machine screenshot gates; JSON evidence report; AI evaluator advisory only | Decided | Raw CDP: kept as fallback (cut 2 declined) |
| 1 | Editor enablers | E1 DiaDebugServer gateway in CluicheEditor (configurable port, localhost only, `--automation` only). E2 a `--remote-debugging-port` switch in every config. E4 scaffold refresh (`EditorPluginBase`, Vite/TS, Vitest, journey stub, sln/link wiring). E5 test-integrity gate. E6 raise `kMaxPlugins` | Decided (cut 1) | MCP server on :7777: possible later adapter |

## Open decisions

1. **Billing basis: API key or subscription.** It sets the ledger's units: dollars, or turns and sessions with dollars kept only as a comparison metric.

## Verify before specs (spike, about 2 days)

| Assumption | Layer | Spike check | If it fails |
|------------|-------|-------------|-------------|
| Playwright connects to a Debug editor through the patched CDP and drives a plug-in iframe | 2 | Click by `data-testid` in HelloEditorPlugin and take a screenshot | Raw CDP fallback |
| The DiaDebugServer gateway reaches cross-registered editor actions on the right thread and replies synchronously | 1 | Invoke an action from `DiaClient` and read state back | Add a gateway-to-queue bridge, or build the planned :7777 adapter |
| Headless flags behave as documented | 3, 5 | One run with `--max-budget-usd`, `--json-schema`, `dontAsk` + allowlist; check cost, `structured_output`, `permission_denials` | Per-call caps via turns; fall back to a thin SDK call for judgement |

## Build order (bottom-up)

1. The spike.
2. Layer 1 enablers.
3. Layers 3 to 5, fixing the event contract.
4. Layer 6.
5. Layer 2 journeys.
6. Layer 7 knowledge.
7. Layer 8 Fabric.
8. Layer 9 qualification with the two or three reference plug-ins.
