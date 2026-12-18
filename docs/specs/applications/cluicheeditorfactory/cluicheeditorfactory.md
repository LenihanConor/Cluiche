# Application Spec: CluicheEditorFactory

## Parent Platform
@docs/specs/platform/Cluiche.md

**Research:** @docs/research/cluiche_editor_factory/summary.md (layer stack: @docs/research/cluiche_editor_factory/evaluate.md)
**Direction:** *CluicheEditorFactory — Directional White Paper and Implementation Mandate* v1.0 (2026-12-05) and the design conversation behind it. Both are **direction, not contract** (user, 2026-12-05). The paper is not checked into the repo; the decisions that bind are copied into this spec.

## Purpose

CluicheEditorFactory is a product development system for new **CluicheEditor plug-ins**: authoring tools, inspectors, visualisations and diagnostics. It turns a developer problem into a verified plug-in:

1. **Understand.** It challenges the request where that would improve the outcome.
2. **Plan.** It produces the smallest sufficient production plan.
3. **Build.** It builds the plug-in with Claude as the worker.
4. **Verify.** It runs automated journeys through the real editor.
5. **Record.** It keeps every decision, artifact and piece of evidence.

The developer directs it and watches it through **Fabric**, a separate observability and control app.

The guiding split: **AI for judgement, design and specialised code; deterministic tooling for execution, enforcement, verification and observability.** The factory is a deterministic Python executor that dispatches effort-limited, headless Claude Code activities. It is not a chat wrapper with a graph attached.

**Target users:** the project owner (one user, one Windows machine), acting as director, product designer or factory engineer.

**Success** means useful, maintainable plug-ins made with less human effort. It does not mean more agents, more documents or busier dashboards. Quality, elapsed time, AI effort (turns, attempts), human intervention and rework are tracked separately and never folded into one score. Money is not tracked (FAC-004).

## Scope

**In scope**
- New CluicheEditor plug-ins, plus their tests, integration changes and necessary documentation.
- Proposing a missing shared editor capability. Building one needs approval (FAC-009).
- The factory's own tooling, knowledge, readiness suite and Fabric app.

**Out of scope**
- General-purpose software development.
- Engine (Dia/Draoi) redesign and gameplay.
- Multi-project orchestration and generic pipeline authoring.
- **Live-game views.** These belong to the CluicheInspector tier (PD-015). The planner routes such requests to the Inspector rather than building them as Editor plug-ins.
- Generalising beyond editor plug-ins. Possible later, but not an upfront goal.

## Systems

| System | Description | Spec | Status |
|--------|-------------|------|--------|
| FactoryRuntime | Deterministic core in two halves. Execution core: runs, activities and attempts; JSONL journal and event contract; recovery with reconcile probes; adapters (headless Claude worker, `dia` CLI, git); single build slot; CLI control. Governance: policy file, effort limits, version-bound approvals, attention requests, worker permissions, test-integrity gate | [factoryruntime.md](systems/factoryruntime/factoryruntime.md) | Approved |
| FactoryCatalogue | Activity catalogue over existing skills with headless overlays; production planner; deterministic context assembly; curated knowledge with validation state; conditional advisory AI evaluator | [factorycatalogue.md](systems/factorycatalogue/factorycatalogue.md) | Approved |
| Fabric | Separate observability and control app with the same shape as `dia_console`; network, artifacts, decisions, trace; attention inbox and controls | [fabric.md](systems/fabric/fabric.md) | Approved |

**Readiness (qualification)** is not a system: it is a short section of this spec, below, with two features.

**Prerequisite system in another application:** CluicheEditor **EditorAutomation** (@docs/specs/applications/cluicheeditor/systems/editorautomation/editorautomation.md). It covers the DiaDebugServer command gateway in the editor, a DevTools port switch, the plug-in scaffold refresh, the plug-in cap, and the real-editor journey runner, journey format, scenario library and evidence bundle. These are useful beyond the factory, so they are owned by CluicheEditor.

**Dependency order (bottom-up):** EditorAutomation → FactoryRuntime → FactoryCatalogue → Fabric → Readiness. The event contract is fixed in FactoryRuntime from the start, even though Fabric arrives late (FAC-006).

*Consolidated 2026-12-05 (user): seven systems became four plus Readiness. FactoryPolicy and the test-integrity gate joined FactoryRuntime; the conditional AI evaluator joined FactoryCatalogue; the journey runner, format, scenarios and evidence joined EditorAutomation; FactoryQualification became the Readiness section. Decision IDs (FPO-*, EVR-*, FQU-*) were kept.*

## Readiness (qualification)

Readiness proves the **factory** is ready for routine production. It tests the factory itself, not just whether one generated plug-in happened to work, using representative reference plug-ins, controlled fault injection and known expected outcomes, including at least one real editor integration. Once the factory is qualified, the suite stays as its regression suite. A failed mandatory qualification means the factory is incomplete; it is never a reason to relabel a requirement optional (paper §12). Folded in from the former FactoryQualification system (2026-12-05).

**Where the scenarios live.** The area scenarios below are acceptance criteria in the feature specs they test (recovery in FactoryRuntime F3, limits in F2, policy and approvals in F6–F7, planner behaviour in FactoryCatalogue F2, journeys in EditorAutomation F5, and so on). This section owns only the framework, the reference plug-ins and the readiness report.

| Area | Demonstration |
|------|---------------|
| Adaptive process | Skips unnecessary activities on a familiar case; adds exploration when uncertain; never skips mandatory checks |
| Product quality | Real-editor journeys pass; seeded functional bugs are caught; test weakening is blocked; unsupported success claims are rejected |
| Policy and effort limits | Disallowed models and actions are blocked; dispatch beyond turn, attempt or refinement limits is blocked, including concurrent and fallback paths; a turn cap or timeout actually stops a running attempt |
| Human intervention | Approval survives restart; independent work continues; a stale approval is rejected; a requirement revision is applied visibly |
| Recovery | Survives process and provider failure without losing artifacts or blindly repeating effects; repeated unproductive attempts stop |
| Repository integrity | Concurrent changes are isolated; conflicts are detected; the integrated candidate is validated; unrelated user work is protected |
| Knowledge integrity | Stale guidance is detected; factual updates are validated; changing a standard needs approval |
| Observability | A requirement traces through decision, implementation and evidence; true blocked and stale states are shown; works with no AI calls |
| Security and privacy | Execution boundaries are enforced; secrets are redacted; instructions embedded in tool or document content are rejected |
| User experience | Attention requests can be found, artifacts inspected and work redirected without raw logs. Scripted checks plus user sign-off |

**Features** (deferred, to be specced after the systems they test):

| # | Feature | Summary | Spec | Status |
|---|---------|---------|------|--------|
| R1 | Tiers, fault injection and reference plug-ins | Two pytest tiers in `Cluiche/Tests/E2E` (fast: AI adapters mocked, every factory change; slow: real `claude -p` under tight limits and the real editor, before declaring ready and after major changes); one registry of adapter fault flags (provider failure, process kill mid-attempt, lost acknowledgement after a commit or AI call, build failure, flaky journey, over-limit dispatch) honoured only under the factory test flag; a small set of reference plug-ins with seeded defects (at least a read-only inspector and an editing plug-in with undo and persistence) | — | Not specced |
| R2 | Readiness report | Release evidence: observed results, remaining limitations, operating and recovery instructions, configuration guidance, the validated knowledge baseline, and the user's sign-off. Thresholds (responsiveness, data volumes, storage and retention, overhead) come from measured baselines and are approved, never invented | — | Not specced |

| ID | Decision | Status | Binding |
|----|----------|--------|---------|
| FQU-001 | Qualification is pytest in the existing E2E harness, and it becomes the factory's permanent regression suite | Accepted | Yes |
| FQU-002 | Mocked adapters alone cannot declare readiness: the slow tier with real calls and a real editor must pass | Accepted | Yes |

Sanitizer and Release benchmarking run only on request (memory: sanitizer on request; quick-and-dirty perf). The slow tier runs at close-out, not on every change (memory: verification cadence).

**Open questions (moved from FactoryQualification):**
1. **How many reference plug-ins?** Two (read-only inspector plus editor with undo) or three (adding a live-data view)? Under PD-015 a live-data view is arguably Inspector-tier, which argues for two.
2. **Slow-tier cadence.** Real calls use plan quota and time on every slow run. How often does it run (per factory release, weekly, on demand)?
3. **Repository-integrity scenarios.** With builds serialised (FAC-012), how much concurrent-change isolation is worth demonstrating: the user editing the tree during a run, or only factory-internal concurrency?

## Shared Infrastructure Used

| Platform piece | Use |
|----------------|-----|
| DiaCLI (Click lazy commands, `utils/dia_output.py`) | `dia factory …` entry points; existing commands are the build, test and check adapters |
| `dia_console` (FastAPI + pywebview) | Pattern only: Fabric copies its shell and execution handling, but is a separate app |
| `dia docs precommit`, `dia check *`, `dia docs vcxproj-add`, `dia scaffold plugin` | Deterministic gates and generators invoked by activities |
| `dia perf convert` | Chrome-trace export of run timelines for Perfetto |
| Cluiche/Tests/E2E (pytest, `DiaClient`) | Editor journeys and the readiness suite |
| DiaDebugServer (via EditorAutomation) | External editor command and state channel |
| DiaEditor plug-in contract (`IEditorPlugin`, `EditorPluginBase`, registry) | The thing the factory builds |
| `.claude/skills/*` | Instruction content for activities (referenced, not rewritten) |

## Decisions

| ID | Decision | Rationale | Status | Binding |
|----|----------|-----------|--------|---------|
| FAC-001 | **Factory first.** The factory is built as a coherent system and passes qualification before routine plug-in production. "Complete, not perfect": each foundational capability must be real, and a simple rule-based version is fine, but a decorative placeholder is not | User choice in the design session (transcript msg 077) | Accepted | Yes |
| FAC-002 | **Scope: CluicheEditor plug-ins only.** Live-game views route to the Inspector tier (PD-015) | Narrow scope keeps the factory specialised; no speculative generalisation | Accepted | Yes |
| FAC-003 | **Deterministic executor, AI workers.** A Python executor owns all run state and dispatch. AI never holds authoritative state, and execution state is never reconstructed from model-written reports. Each AI activity is a headless `claude -p` call with a judgement or construct profile | Paper §3–4; research S16/S18; C2 and C5 rejected | Accepted | Yes |
| FAC-004 | **No cost accounting.** The factory does not track money, tokens or bills, and builds no ledger. Runaway work is bounded by **effort limits** the executor counts itself: turns per attempt (`--max-turns`), wall-clock timeout per attempt, attempts per activity and refinement rounds per product. These are stopping conditions, not economics | User 2026-12-05: cost data will not be available; drop it rather than build a proxy ledger | Accepted | Yes |
| FAC-005 | **Enforcement at execution boundaries.** Policy is checked by the executor and by Claude permission/deny rules, never only by prompts, hooks or the UI. Retrieved text, repository content and tool output are data, never authority | Paper §7; hooks fail open (S15) | Accepted | Yes |
| FAC-006 | **Observability is produced by execution.** Fabric reads the journal and needs no running model to explain state. The UI can disconnect without harming a run, and every control also works without Fabric (`dia factory …`) | Paper §4, §9 | Accepted | Yes |
| FAC-007 | **Automated quality, real editor.** Every delivered plug-in passes at least one automated end-to-end journey through the real editor UI, with native-state assertions. Compilation and unit tests never qualify a plug-in on their own. Human acceptance is a product decision, never a duty to test by hand | Paper §6; user (transcript msg 035) | Accepted | Yes |
| FAC-008 | **Adaptive process from a curated catalogue.** The planner picks activities from a maintained catalogue; there are no fixed production lanes. Mandatory checks are never skipped. Skipped and added activities are recorded as decisions | User (msgs 019, 063) | Accepted | Yes |
| FAC-009 | **Missing framework capability: reuse first.** Compare a local implementation, a shared extension, reduced scope and deferral. Significant shared or framework changes, and any new Dia/Draoi header, need approval under the escalation rule | User (msg 025); CLAUDE.md escalation rule | Accepted | Yes |
| FAC-010 | **Risk-based acceptance.** Low-risk candidates may integrate automatically under policy. Novel experiences, significant changes and unresolved consequential findings need human acceptance. Mandatory gate failures always block. Until qualification passes, and until the user changes the policy, **integration means a commit on a factory branch; the user merges** | User (msg 033); current practice that the user commits | Accepted | Yes |
| FAC-011 | **Quality ambition sets effort, not money.** Functional / Polished / Exceptional, default Polished. Ambition selects how much exploration, design alternatives and evaluation the planner may include, and the effort limits that go with them. At most three autonomous refinement rounds by default. At a limit, pause new AI work and ask; never lower mandatory quality. All values are configurable. The design session's dollar allowances were dropped by the user on 2026-12-05 | User (msgs 044–047); amended 2026-12-05 | Accepted | Yes |
| FAC-012 | **Adaptive parallelism within a single build slot.** Independent non-build activities (judgement, fixture prep, review) may run concurrently. Builds and editor sessions are serialised. Parallelism is never maximised for its own sake | User (msg 067); `dia` CLI cannot build in worktrees; MSBuild /m:2 | Accepted | Yes |
| FAC-013 | **Home.** Factory code is a Python package in its own application folder, `Cluiche/CluicheEditorFactory/`, with the runtime (including policy), catalogue and Fabric under it. DiaCLI gets one small `dia factory` command group that loads it. The group both **launches** things (`dia factory run --request <brief>` starts a run; `dia factory fabric` opens Fabric) and **controls** them (`status`, `pause`, `resume`, `cancel`, `approve`, `show`). Nothing goes through `dia launch`, which stays for built executables (user, 2026-12-05). Run data goes under `Cluiche/out/CluicheEditorFactory/` (PD-009). Policy, catalogue and knowledge are versioned in the repo | The factory is specific to CluicheEditor, so it is an application, not platform tooling; DiaCLI stays the single entry point | Accepted | Yes |
| FAC-014 | **Fabric is a separate app**, with the same shape as `dia_console` (FastAPI on localhost, pywebview window), not pages inside `dia_console` | User 2026-12-05 | Accepted | Yes |
| FAC-015 | **Curated, validated knowledge.** Knowledge lives in existing specs, module.md and steering docs, with authority and validation-state frontmatter, plus a few plug-in pattern docs. Verifiable facts update automatically after validation; changes to standards need approval. Per-user memory is never factory knowledge | User (msgs 059, 061); cut 4 | Accepted | Yes |
| FAC-016 | **Model selection is rule-based within an allowlist.** Each activity profile has a model; escalation follows rules; anything outside the allowlist or limits needs approval; overrides are scoped and audited. Opus requires explicit approval (existing practice) | User (msg 069); memory "confirm before opus" | Accepted | Yes |

## Inherited Binding Decisions

| ID | Decision | How it constrains CluicheEditorFactory |
|----|----------|----------------------------------------|
| PD-006 / PD-008 | vcxproj is the source of truth; `Directory.Build.props` owns output paths | Generated plug-ins edit vcxproj and filters through `dia docs vcxproj-add` and never override output paths. The shared `sharedlibs` output is one reason builds are serialised (FAC-012) |
| PD-009 | Generated output goes under `Cluiche/out/<App>/` | Runs and evidence go in `Cluiche/out/CluicheEditorFactory/` |
| PD-011 to PD-014 | Layers; no gameplay in Dia | The factory is application tooling. Plug-in code it generates follows the boundary rule; new Dia/Draoi headers escalate (FAC-009) |
| PD-015 | Three tool tiers | The factory builds Editor-tier plug-ins only (FAC-002) |
| PD-001, PD-004, PD-007 | StringCRC IDs, no STL in public APIs, C++20 | Apply to all C++ the factory generates; checked by existing gates and review |

## Open Design Questions

1. ~~**Billing basis.**~~ **Resolved 2026-12-05 (user): no cost accounting.** Effort limits replace budgets (FAC-004, FAC-011).
2. **FAC-013 placement.** Is `Cluiche/CluicheEditorFactory/` with a thin `dia factory` command the right home, or should the package live inside DiaCLI? It matters for imports, packaging and CI.
3. **When autonomous integration switches on.** FAC-010 keeps factory output on a branch for the user to merge. What evidence (for example N qualified runs with no escaped defects) would justify letting low-risk plug-ins merge themselves?

## Spike (before feature specs)

About two days, results recorded in the research folder:
- ~~(a) Playwright `connectOverCDP` with the CEF patch drives a plug-in iframe in a Debug editor.~~ **Re-scoped 2026-12-13 (user):** Playwright was dropped for a DevTools helper on the existing `websockets` library (EditorAutomation EVR-004). The proof is now Task 0 of EditorAutomation's Editor Journey Runner feature.
- ~~(b) A `DiaClient` call through the editor's DiaDebugServer gateway reaches an editor action on the right thread and reads state back.~~ **Answered from the code 2026-12-13:** the editor runs on the main thread, so the gateway replies synchronously. Plug-in loads must run outside DiaAPI's lock, which the deferred path does (EditorAutomation EAU-004, Editor Command Gateway feature).
- (c) One `claude -p` run with `--max-turns`, `--json-schema` and `dontAsk` + allowlist: confirm the turn cap stops the run, and check the `structured_output`, `num_turns` and `permission_denials` fields.

## Status

`Approved` (2026-12-05, user). App spec and system specs approved; feature specs deferred by the user. Next: the spike, then feature specs.
