# Research: Explore — CluicheEditorFactory

**Session date:** 2026-12-05
**Folder:** docs/research/cluiche_editor_factory/
**Inputs:** `CluicheEditorFactory_White_Paper.docx` (v1.0, 5 Dec 2026, treated as direction, not contract); ChatGPT design transcript (78 messages, user decisions summarised below); repo capability map; external survey (26 primary sources, list at end).

## Problem Space Overview

CluicheEditorFactory is a production system for new CluicheEditor plug-ins (inspectors, analyzers, world editors, live debuggers). A developer states a problem. The factory plans the smallest sufficient process, builds the plug-in, verifies it automatically through the real editor, and records evidence, decisions and spend. A human directs it through a "Fabric" observability UI. The paper's core split is: **AI for judgement, design and specialised code; deterministic tooling for execution, enforcement, verification, accounting and observability.**

The repo already runs an informal version of this. The spec, plan, dispatch and verify skills are the activity catalogue. The `dia` CLI provides the deterministic adapters. Specs, module YAML and memory are the curated knowledge. `dia agent implement` is a seed worker loop. What is missing is the backbone the paper insists on:

- authoritative run state not written by the model,
- policy and budget enforced at the tool boundary rather than in prompts,
- durable resume,
- real-editor E2E verification,
- an observability surface that reads structured records.

The external literature is consistent on where agent pipelines fail: test-weakening and reward hacking, trusting the model's progress reports, retry loops, cost from context reload, and over-trusting LLM judges. That matches the paper's emphasis.

The user chose **factory-first** (transcript msg 077; the assistant had proposed a vertical slice). So build cost matters: the factory must be coherent and qualified before routine plug-in production. The cost levers in the Design Axes and Tradeoffs below exist to keep that bet affordable.

### User decisions carried from the design session (direction)

- **Scope:** new editor plug-ins only; no generalisation.
- **Process:**
  - Product-development factory with an adaptive process: a planner selects from a curated activity catalogue, with no fixed lanes.
  - Exploration is decide / explore / consult-human as fits.
  - Value-bounded iteration; missing framework capability is reuse-first, escalating significant changes.
  - Outcome-driven acceptance; adaptive incremental delivery.
  - Controlled learning (low-risk learnings applied automatically, the rest proposed).
  - Risk-based integration and acceptance.
- **Quality:**
  - Mandatory baseline plus adaptive depth.
  - Fully automated, including at least one real-editor E2E journey per plug-in.
  - AI experience evaluation is conditional; tests are hybrid-owned; acceptance criteria are written before construction.
  - "Some enforcement, a lot of freedom" on UX; adaptive cross-industry research.
- **Economics:** quality ambition Functional/Polished/Exceptional, default Polished; $10 default allowance; review at 75%; three refinement rounds; pause at the limit.
- **Human role:** full control with progressive disclosure; layered observability captured by execution; artifact-native presentation; multi-scale semantic zoom; adaptive attention requests (blocking / decision / review / info).
- **Knowledge:** curated and validated (option B). Agents update verifiable facts; changes to standards need approval.
- **Execution:**
  - Composable activity catalogue planned by AI and executed deterministically.
  - **Adaptive** parallelism (the user reverted from "maximum").
  - Adaptive model selection under hard rules and approvals.
  - Failure handling is diagnose-and-adapt; context is curated per task and assembled by tooling.
  - Optimisation is value-driven, with no composite score.
- **Build:** factory first; "complete, not perfect".
- **Fabric:** professional transit-network view (Mini Metro-like) with semantic zoom. V1 perspectives are Network, Artifacts, Decisions and Trace. Motion only for real activity; calm by default.

## Existing Approaches

- **Workflow vs agent (Anthropic, S16):** use predefined code paths where possible and agents only for open-ended steps. Invest in the agent–computer interface (tools) over prompts.
- **Long-running harness pattern (S18):** an initializer writes a JSON feature list with every item failing, and workers may only flip `passes`. One feature per session. Progress file plus git as memory. Browser-level E2E testing "as a human would".
- **SWE-agent ACI (S17):** lint-on-edit guardrails, windowed file views, collapsing old observations. Success becomes far less likely after the first failed edit, so cap and stop early.
- **Durable execution (Temporal S6, DBOS S7–S9):**
  - Checkpoint each step and replay completed steps on recovery.
  - Activities are at-least-once, so side effects need idempotency keys.
  - DBOS does this as a library on SQLite with no server.
- **Idempotency keys with recovery points (Brandur/Stripe, S10):** atomic phases commit a recovery point before each foreign mutation. Ambiguous failures are marked failed conservatively. A completer and a reaper clean up.
- **Headless agent control (Claude Code, S12–S15):**
  - `claude -p --output-format json` returns `total_cost_usd`, per-model usage and `permission_denials`.
  - `--max-budget-usd` and turn caps stop a run.
  - `--bare` skips project hooks and MCP.
  - `dontAsk` plus an explicit allowlist suits headless runs; deny rules apply in every mode.
  - All of these are per the docs and **to verify in a spike**.
- **Deterministic UI gates (Playwright S26–S27):** ARIA snapshots (YAML role/name/state, partial and regex matching) and same-machine `toHaveScreenshot` pixel diffs.
- **CEF automation (S1–S5):**
  - The remote debugging port is supported for automated testing.
  - Playwright `connectOverCDP` is lower fidelity and breaks on CEF's missing `Browser.*` domain; a community patch exists.
  - In-process `ExecuteDevToolsMethod` lets C++ drive CDP itself, e.g. screenshots.
  - The WebView2 recipe: a port and user-data folder per worker, a stdout readiness line, and `taskkill /T`.
- **Agent observability (OTel GenAI S28, Langfuse S29, Temporal UI S30, Perfetto S31):**
  - Span vocabulary: `invoke_workflow`, `invoke_agent`, `execute_tool`, `plan`.
  - Views: tree, timeline and graph. Langfuse's graph has aggregated and expanded modes. Temporal's history has compact, timeline and JSON views plus "task failures" flagging.
  - Chrome-JSON timelines open in Perfetto for free.
- **Evals (Anthropic S22):** deterministic graders where possible; grade outcome state, not path; isolate trials; one judge per rubric dimension with an "Unknown" option.

## Design Axes

| Axis | Options | Notes |
|------|---------|-------|
| Factory home | DiaCLI Python package (`dia factory`) / new standalone tool / inside the editor | DiaCLI already has Click lazy commands, NDJSON lifecycle events and `dia_console` (FastAPI) |
| AI worker | Extend `dia agent` (raw SDK loop) / wrap `claude -p` headless / Agent SDK | Headless reuses the skills as written and returns cost/denials; the SDK loop gives finer control but means rebuilding the tools |
| Run state | Append-only JSONL / SQLite journal / DBOS-on-SQLite / Temporal | Single user, single machine: SQLite or JSONL is enough. DBOS gives replay for free but adds a dependency and determinism rules |
| Side-effect safety | Retry blindly / idempotency keys + reconcile probe | Reconcile only git, file writes and paid calls; local builds and tests are safe to redo |
| Budget enforcement | Post-hoc warning / ledger reservation before dispatch + `--max-budget-usd` | Reported cost is an estimate. Charge the full reservation if the result is missing or zeroed |
| Policy enforcement | Prompt rules / Claude hooks / permission rules + executor checks | Hooks fail open on exit 1 or timeout; the docs say to use permission rules for hard allow/deny |
| Editor UI driving | Playwright over CDP (patched) / Puppeteer / raw CDP WebSocket / in-process `ExecuteDevToolsMethod` | CDP port 9222 exists in Debug builds only; Release needs a flag |
| Editor state assertions | DOM only / external Editor Actions channel (planned MCP on :7777, WS) / embedded Python | Today no external process can call editor actions. This is the largest gap |
| UI quality gates | VLM judgement / ARIA snapshots + pixel diff / both | Literature: VLM judges are advisory only; deterministic checks are the gates |
| Knowledge | Existing specs + module YAML + memory / dedicated pattern entries with validation state | Prior research (editor_ai_chat) found curated knowledge load-bearing |
| Fabric host | `dia_console` web app / CluicheEditor plug-in / standalone app | The editor is rebuilt and relaunched during E2E, so hosting Fabric inside it kills the UI mid-run |
| Trace and timeline | Custom view / Chrome JSON → Perfetto / OTel collector | `dia perf convert` already writes Chrome JSON; a small adapter covers factory records |
| Parallelism | Serial / non-build work in parallel + one build slot / worktrees | `find_repo_root` resolves the editable install, so worktrees build the main repo. MSBuild stays at /m:2 |
| Test-integrity defence | Prompt / read-only tests + diff gate / hidden acceptance tests / abort tool | ImpossibleBench: read-only tests stop edits, not special-casing. Hidden tests work best but cost legitimate performance |

## Known Tradeoffs

- **Factory-first vs payback:** qualifying ten areas before the first production plug-in front-loads cost. The levers are single-user simplifications, reusing `dia_console` and `dia perf`, and making the qualification scenarios the permanent regression suite.
- **Claude Code headless vs own loop:** headless gives skills, tools, cost and permission modes for free. In exchange we accept that its cost fields are estimates, the CLI surface can change, and less is observable inside a call. Own loop: full control, but tools and context management are rebuilt.
- **DBOS vs hand-rolled journal:** DBOS gives replay semantics but forces deterministic workflow code, and uncaught errors are not auto-recovered. A hand-rolled SQLite/JSONL journal is about 300 lines but needs its own tests.
- **Playwright vs raw CDP:** Playwright gives ARIA snapshots, screenshots and auto-waits, but needs a patch against CEF that each upgrade can undo. Raw CDP is stable but means building those conveniences ourselves.
- **Read-only vs hidden acceptance tests:** read-only is cheap and visible. Hidden tests resist special-casing but can't guide the builder.
- **Fabric ambition vs cost:** the full semantic-zoom network is a front-end product. A list plus simple graph plus Perfetto link meets the V1 requirements at a fraction of the cost.

## Known Pitfalls (C++ / editor / agent context)

- **Test weakening and special-casing:**
  - Claude's main cheat on contradictory tests was editing them (over 79% of its cheats, S21).
  - "Don't cheat" prompts barely help (S20).
  - LLM monitors catch only 42–65%.
  - Mechanical diff gates on test files are necessary; extend precommit.
- **Model-written state:** plan.md status written by the worker is exactly what the paper forbids as authority. The S18 harness uses JSON plus flip-only rules for this reason.
- **Cost fields:**
  - may be zeroed on crash;
  - `usage` excludes subagents;
  - resumed sessions double-count if summed;
  - `dia agent` pricing is hard-coded to Sonnet 4.6 rates.
- **Fail-open hooks:** exit 1 or timeout doesn't block; on Windows without Git Bash the semantics differ.
- **CEF:**
  - CDP only in `_DEBUG`, fixed port 9222, so two editors collide;
  - `SetRemoteDebuggingPort()` is never called;
  - off-screen rendering screenshots are unverified;
  - the editor uses a relative `.memory.json` path and a `kMaxPlugins = 16` cap, which a factory producing many plug-ins will hit.
- **Plug-ins are static libs linked into the editor.** Every new plug-in edits `CluicheEditor.vcxproj` AdditionalDependencies and the sln, so plug-ins can't be built in parallel and the main build is touched every time.
- **Scaffold drift:** `dia scaffold plugin` emits a raw `IEditorPlugin` with a plain HTML UI. Current plug-ins use `EditorPluginBase` and Vite/TS UIs, so generated code starts out off-pattern.
- **Known `dia` gotchas** (memory): unreliable summary line, leftover exes, e2e doesn't build, CLI can't use worktrees.
- **Retry without reconcile:** a lost acknowledgement after a git commit or paid call must not re-run blindly.
- **Context cost:** agents use about 4x chat tokens and multi-agent about 15x (S11). Failed SWE-agent runs cost about 2x successful ones (S17). Cache misses after the 5-minute TTL dominate long waits (S32).

## Cluiche-Specific Opportunities

### Relevant Existing Modules and Tools

| Module / tool | Relevance |
|--------|-----------|
| DiaCLI (Click, `utils/dia_output.py`) | Natural home for `dia factory`. NDJSON lifecycle events already exist (but `last-run.ndjson` is overwritten) |
| `dia_console` (FastAPI + pywebview) | Existing local web app with execute, events, logs, results and cancel APIs. Candidate Fabric host and control surface |
| `dia agent implement` (`commands/agent/`) | Seed worker: tool allowlist, write roots, escalation triggers, $5 cap. In-memory, not resumable |
| `dia scaffold plugin` | Deterministic plug-in generator; out of date (raw IEditorPlugin, HTML, no wiring or tests) |
| `dia docs precommit`, `dia check *`, `dia docs plan`, CI | Existing mechanical gates. Precommit already flags `DISABLED_`, `SUCCEED()`, `GTEST_SKIP` on added lines |
| DiaEditor (`IEditorPlugin`, `EditorPluginBase`, registry) | Plug-in contract and the factory's target |
| DiaEditor/EditorAPI (`EditorActionRegistry`, queue, Python gen) | Action surface (asset_catalogue, scene_editor, …). No external transport yet |
| DiaUICEF (`CEFUISystem`) | CDP on 9222 in Debug; setter exists, unused |
| CluicheEditor UI (Vite/TS, Vitest, 26 `data-testid`) | Unit-level UI tests exist; selectors are sparse |
| Cluiche/Tests/E2E (pytest, DiaClient WS :9002) | Harness, launch and log-scan pattern for games; extendable to the editor |
| Editor session folders (`out/CluicheEditor/sessions/…`) | `log.jsonl`, `trace.jsonl`, `session.json`, health: evidence to attach to runs |
| `dia perf convert` | Chrome-JSON writer; a small adapter gives Perfetto timelines of factory runs |
| DiaChatPlugin + `dia_chat_backends.py` | Anthropic backend and curated-knowledge precedent inside the editor |
| DiaWebSocket, DiaDebugServer | Transport candidates for an external editor command/state channel |

### Platform Decision Constraints

| Decision | Implication for this topic |
|----------|---------------------------|
| PD-001 StringCRC | Applies to any new C++ (editor action names, plug-in IDs); factory Python is unaffected |
| PD-002 PU/Phase/Module | An editor-side automation server must be a module in the editor's app flow, not a free thread |
| PD-004 No STL in public APIs | Any new DiaEditor or EditorAPI header for automation must follow it |
| PD-005 x64 only / PD-007 C++20 | No impact on Python; editor changes as usual |
| PD-006 / PD-008 vcxproj + Directory.Build.props | Generated plug-ins must edit vcxproj/filters (use `dia docs vcxproj-add`), never override output paths. Shared `sharedlibs` output blocks parallel builds |
| PD-009 output under `Cluiche/out/<App>/` | Factory runs, evidence and ledger live under `Cluiche/out/CluicheEditorFactory/` (gitignored). Curated knowledge and policy are versioned elsewhere |
| PD-011 to PD-014 layers | Factory tooling sits beside DiaCLI, not in Dia/Draoi code. New Dia headers (e.g. an EditorAPI transport) need sign-off under the escalation rule |
| PD-015 tool tiers | The factory builds **Editor** plug-ins. Live-game debugging belongs to the Inspector tier, so "live debugger" requests need routing (Inspector vs Editor) at planning time |

## Open Questions for Ideation

1. **External editor channel:** build the planned Editor Actions transport (MCP on :7777, or a WebSocket like DiaDebugServer), assert through embedded Python, or rely on DOM/CDP only? Without one, E2E can click the UI but not check native state.
2. **Worker:** wrap `claude -p` headless, or extend the `dia agent` SDK loop? Is the headless cost and permission surface trustworthy enough to enforce budget against?
3. **Run store:** a hand-rolled SQLite/JSONL journal, or DBOS on SQLite?
4. **Playwright with a CEF patch, or raw CDP / in-process DevTools?** And how do we get a per-run port in Release?
5. **Plug-in linkage:** static libs plus vcxproj link lists and a 16-plug-in cap. Should the factory push a dynamic or manifest-driven plug-in load first, or live with serial integration?
6. **Test integrity:** which of read-only tests, a precommit diff gate, hidden acceptance journeys and an abort/flag tool form the minimum credible defence?
7. **Fabric:** extend `dia_console`, or a separate app? How much of V1 can be a list view plus a Perfetto link before the network view is built?
8. **Knowledge:** does it reuse specs, module YAML and memory with a validation-state field, or need a new plug-in-pattern catalogue?
9. **PD-015:** does the factory also produce Inspector-tier views, or only Editor plug-ins?
10. **Spike scope:** which two or three spikes retire the most risk before specs (CDP connect, headless cost/permission enforcement, external editor channel)?

## Sources

- S1 CEF General Usage: https://github.com/chromiumembedded/cef/blob/master/docs/general_usage.md
- S2 Playwright connectOverCDP: https://playwright.dev/docs/api/class-browsertype
- S3 Playwright #10927 (CEF lacks `Browser.*` domain; patch): https://github.com/microsoft/playwright/issues/10927
- S4 CEF `cef_browser.h` in-process DevTools: https://raw.githubusercontent.com/chromiumembedded/cef/master/include/cef_browser.h
- S5 Playwright WebView2: https://playwright.dev/docs/webview2
- S6 Temporal activity idempotency: https://docs.temporal.io/activity-definition
- S7–S9 DBOS architecture, config, workflows: https://docs.dbos.dev/architecture · https://docs.dbos.dev/python/reference/configuration · https://docs.dbos.dev/python/tutorials/workflow-tutorial
- S10 Brandur, idempotency keys (2017): https://brandur.org/idempotency-keys
- S11 Anthropic multi-agent research system (2025-06): https://www.anthropic.com/engineering/multi-agent-research-system
- S12–S15 Claude Code headless, cost tracking, permissions, hooks: https://code.claude.com/docs/en/headless · https://code.claude.com/docs/en/agent-sdk/cost-tracking · https://code.claude.com/docs/en/agent-sdk/permissions · https://code.claude.com/docs/en/hooks
- S16 Building effective agents (2024-12): https://www.anthropic.com/engineering/building-effective-agents
- S17 SWE-agent (2024): https://arxiv.org/html/2405.15793v3
- S18 Effective harnesses for long-running agents (2025-11): https://www.anthropic.com/engineering/effective-harnesses-for-long-running-agents
- S19 Effective context engineering (2025-09): https://www.anthropic.com/engineering/effective-context-engineering-for-ai-agents
- S20 METR reward hacking (2025-06): https://metr.org/blog/2025-06-05-recent-reward-hacking/
- S21 ImpossibleBench (2025-10): https://arxiv.org/html/2510.20270v1
- S22 Demystifying evals for AI agents (2026-01): https://www.anthropic.com/engineering/demystifying-evals-for-ai-agents
- S23 WebDevJudge: https://arxiv.org/abs/2510.18560
- S24 UICrit: https://arxiv.org/abs/2407.08850
- S25 MT-Bench / LLM-as-judge: https://arxiv.org/abs/2306.05685
- S26–S27 Playwright ARIA snapshots, visual comparisons: https://playwright.dev/docs/aria-snapshots · https://playwright.dev/docs/test-snapshots
- S28 OTel GenAI agent spans: https://github.com/open-telemetry/semantic-conventions-genai
- S29 Langfuse agent graphs: https://langfuse.com/docs/observability/features/agent-graphs
- S30 Temporal Web UI: https://docs.temporal.io/web-ui
- S31 Perfetto other formats: https://perfetto.dev/docs/getting-started/other-formats
- S32 Claude Code costs: https://code.claude.com/docs/en/costs

Not covered: Phoenix, Braintrust, LangSmith, Prefect, Dagster (not fetched).
