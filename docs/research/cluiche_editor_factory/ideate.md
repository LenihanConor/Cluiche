# Research: Ideate — CluicheEditorFactory

**Input:** docs/research/cluiche_editor_factory/explore.md

The user chose factory-first, so every capability in the paper eventually ships. The candidates below are therefore **whole-factory architectures**: different ways to realise the same mandate, varying along the explore.md axes (worker, run store, enforcement point, host). The choice made here becomes the architecture for `/spec-app CluicheEditorFactory`.

Every candidate also needs the **shared enablers** listed after them. These are not choices, they are prerequisites.

## Candidates

### Candidate 1: Headless Wrapper Factory
**Home module/system:** New `dia factory` package in DiaCLI (Python). Fabric extends `dia_console`.
**Size:** L
**Description:**
- **Executor:** a deterministic Python executor owns runs, activities and attempts in a SQLite step journal (append-only steps, idempotency keys, input hashes, saved outputs, a `reconcile()` probe for git, file and paid-call effects).
- **AI activities:** each runs as a `claude -p --output-format json` subprocess with `--max-budget-usd`, a turn cap, `dontAsk` permission mode and a per-activity allowlist and write roots. Existing skills (spec, plan, implement, review) are reused as activity instructions, each wrapped in a definition: inputs, outputs, evidence, permissions and budget.
- **Ledger:** reserves budget before dispatch and settles from the returned cost, charging the full reservation if the cost is missing.
- **Fabric:** `dia_console` gains run, decision and artifact endpoints plus V1 views: a list, a simple network graph, artifact viewers, an attention inbox, and a "View in Perfetto" link through a `dia perf convert` adapter.

**Activity profiles (folded in from the former C3).** There is one worker type and one adapter, with a profile per activity:
- **Judgement profile** (plan, decide, evaluate, diagnose): `--json-schema` typed output, a cheaper model, a low turn cap, read-only tools.
- **Construct profile** (build, repair): full tools inside the activity's write roots, a higher cap.

**Accounting stance (user decision, 2026-12-05):** Claude Code's `total_cost_usd` is accepted as an **estimate**; there is no exact token accounting. The hard limit comes from the per-call `--max-budget-usd` cap, reserved in the ledger before dispatch. With serial paid dispatch, a run's worst case is the sum of its caps. If a result's cost is missing or zeroed, the full cap is charged. Fabric labels all money figures as estimated.

**Cost cuts accepted (user, 2026-12-05):**
- **Cut 1: the editor channel reuses DiaDebugServer (see E1).**
  - **Fact:** DiaDebugServer has a DiaAPI command gateway, and `EditorActionRegistry` already cross-registers editor actions as DiaAPI commands.
  - **Inference:** linking DiaDebugServer into CluicheEditor therefore exposes the actions to the existing Python `DiaClient`.
  - **Constraints:** a configurable port separate from the game's 9002; bind to localhost only and run only under `--automation`.
  - **To verify:** gateway-to-`EditorActionQueue` threading, and synchronous responses.
  - **Later:** state reads through query actions, adding them where plug-ins need them. The MCP server on :7777 stays possible later as another adapter.
- **Cut 4: no new knowledge store.**
  - Add `authority:` / `validation:` / `validated_on:` frontmatter to existing specs, module.md and steering.
  - Write 3–5 new plug-in pattern docs.
  - Check staleness with `dia check spec-sync` plus dated manual validation.
  - Use repo-checked knowledge only; never per-user memory.
- **Cut 5: activity definitions reference existing skills.**
  - Small YAML definitions point at the skill text.
  - A **headless overlay** replaces interactive steps: return the schema instead of asking, and leave commits to the executor.
  - The skill content hash is pinned per run.
  - Orchestrator skills (`implement`, `dispatch`) are absorbed by the executor rather than invoked.
- **Cut 6: JSONL journal.**
  - Append-only JSONL per run under `Cluiche/out/CluicheEditorFactory/runs/<id>/`, with a single writer, fsync on significant steps and torn-line-tolerant parsing.
  - Add a SQLite index only if Fabric queries need it.
  - Reconcile probes cover only git (an `Idem-Key` commit trailer), file writes (path plus content hash) and paid calls (a keyed result file, otherwise charge the cap and mark uncertain).
  - Builds and tests just re-run. Any new effect type must ship with a probe.
  - The journal sits behind an interface so C4 (DBOS) stays a swap.
- **Cut 7: qualification as pytest in the E2E harness.**
  - A fast tier uses mocked AI adapters; a slow tier uses real calls on a small budget and is required before "ready".
  - Fault flags are honoured only under a factory test flag and listed in one place.
  - The qualification suite becomes the factory's regression suite.
- **Not cut: Playwright stays (cut 2 declined).**
  - Playwright `connectOverCDP` with a pinned version and a vendored CEF `Browser.*` patch.
  - Raw CDP stays as the documented fallback.

**Primary value:** reuses the most existing machinery (skills, `dia` CLI, `dia_console`, DiaDebugServer, perf tooling), so the factory is mostly glue, contracts and enforcement.

### ~~Candidate 2: SDK-Native Factory~~ — dropped 2026-12-05
Its main justification was exact token accounting. The user accepted estimated accounting, so rebuilding Claude Code's tool, skill and context runtime buys nothing.

### ~~Candidate 3: Hybrid Worker Factory~~ — folded into C1 2026-12-05
Its typed judgement calls are available through headless `--json-schema` (to confirm in a spike), so it became C1's judgement profile.

### Candidate 4: DBOS-Backed Factory
**Home module/system:** `dia factory` in DiaCLI + DBOS (SQLite backend)
**Size:** L
**Description:** C1 or C3, but the run store and recovery come from DBOS:
- workflows are decorated functions;
- each activity is a checkpointed step;
- recovery replays completed steps on startup;
- workflow IDs serve as idempotency keys.

This avoids hand-rolling and testing the journal. In exchange, orchestration code must be deterministic, uncaught errors leave a run in ERROR (not recovered automatically), a third-party dependency enters DiaCLI, and Fabric reads DBOS tables or a mirrored event stream.

**Primary value:** recovery semantics proven elsewhere, without writing our own.

### Candidate 5: Enforced Skills (session-centric)
**Home module/system:** `.claude/` settings, hooks and skills + DiaCLI ledger commands
**Size:** M
**Description:** Keep the interactive Claude Code session as the orchestrator and harden it:
- permission rules and deny lists for tests and specs;
- `PreToolUse`/`PostToolUse` hooks that append to a JSONL ledger and refuse over-budget subagent dispatch;
- extended precommit test-integrity gates;
- editor E2E;
- Fabric reads the ledger.

This is cheapest, but the model still drives execution and resume is a human re-entering the session. It fails the paper's "deterministic executor" and "no authoritative state from model reports" requirements, so on its own it is only a stepping stone.

**Primary value:** fastest improvement to today's workflow; a fallback if the factory is paused.

### Candidate 6: Temporal-Orchestrated Factory
**Home module/system:** Local Temporal dev server + Python SDK worker in DiaCLI
**Size:** XL
**Description:** Run the factory as Temporal workflows. You get durable history, retry policies, signals for approvals, timers and the Temporal Web UI (timeline, compact history, task failures) for free as an engineering-level view. Fabric becomes a layer over Temporal's visibility API. It adds a Go/Java server process to a single-user Windows desktop and a heavy concept load, and the paper explicitly cautions against adopting distributed infrastructure to match a diagram.

**Primary value:** the strongest durability and the most built-in observability, at the highest operational weight.

### Candidate 7: Editor-Hosted Factory
**Home module/system:** CluicheEditor plug-in (evolve DiaChatPlugin) + DiaPython orchestrator
**Size:** L
**Description:** The factory lives inside CluicheEditor. DiaChatPlugin's Python orchestrator becomes the executor, Fabric is a dockable plug-in, and EditorAPI actions are called in-process, so no external channel is needed for assertions. It reuses the Anthropic backend and the knowledge precedent. The fatal problem: the factory has to rebuild and relaunch the editor it lives in, and needs a second editor instance under test. The paper also requires the UI to disconnect without harming a run.

**Primary value:** best in-editor ergonomics and direct action access. Included to make the rejection explicit.

## Shared enablers (required by every candidate)

| # | Enabler | Size | Notes |
|---|---------|------|-------|
| E1 | **External editor command and state channel**: link DiaDebugServer into CluicheEditor and use its DiaAPI gateway over the cross-registered editor actions (cut 1) | S–M | Largest gap. Lets journeys assert native state, not just DOM. Reuses `DiaClient`. Probably no new Dia header; confirm when specced |
| E2 | **CDP for automation**: a `--remote-debugging-port` switch wired to `SetRemoteDebuggingPort()` in all configs, a per-run user-data folder, and a stdout readiness line | S | Then spike Playwright-with-patch vs raw CDP |
| E3 | **Editor E2E journeys** in `Cluiche/Tests/E2E`: `dia launch cluicheeditor --automation`, journey format, Playwright (pinned, vendored CEF patch) for UI, ARIA-snapshot and same-machine screenshot gates, `DiaClient` state assertions, JSON evidence report | M | Builds on the existing pytest harness. Adds a Playwright for Python dependency, which ships its own driver; the CEF patch applies to that driver's `crBrowser.js`. This is a conscious exception to the e2e_testing minimal-deps rule |
| E4 | **Scaffold refresh**: `dia scaffold plugin` emits `EditorPluginBase` + Vite/TS UI + Vitest + E2E journey stub + sln and editor link wiring + module.md | S | Every plug-in starts on-pattern; less AI spend |
| E5 | **Test-integrity gate**: precommit diff rules on test, oracle and acceptance files; acceptance journeys owned outside the builder's write roots; an abort/flag tool | S | Directly answers S20/S21 |
| E6 | **Plug-in linkage limits**: the `kMaxPlugins = 16` cap and static-lib link lists | S–M | Decide: raise the cap, or move to manifest-driven loading |

## Coverage Map

- **Worker axis:** headless with activity profiles (C1), session (C5), in-editor Python (C7). The own-SDK-loop option was dropped with C2.
- **Run-store axis:** hand-rolled journal (C1), DBOS (C4), Temporal (C6), ledger only (C5).
- **Host axis:** `dia_console` (C1, C4), Temporal UI (C6), editor plug-in (C7).
- **Scope:** from M (C5, a stepping stone) through L (C1, C4, C7) to XL (C6).
- C4 is orthogonal to C1: it swaps the run store.
- E1–E6 cover the editor-side gaps from explore.md (command channel, CDP, E2E, scaffold drift, test weakening, plug-in cap) independently of the architecture choice.
