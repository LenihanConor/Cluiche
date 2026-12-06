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
- The factory's own tooling, knowledge, qualification suite and Fabric app.

**Out of scope**
- General-purpose software development.
- Engine (Dia/Draoi) redesign and gameplay.
- Multi-project orchestration and generic pipeline authoring.
- **Live-game views.** These belong to the CluicheInspector tier (PD-015). The planner routes such requests to the Inspector rather than building them as Editor plug-ins.
- Generalising beyond editor plug-ins. Possible later, but not an upfront goal.

## Systems

| System | Description | Spec | Status |
|--------|-------------|------|--------|
| FactoryRuntime | Deterministic executor: runs, activities and attempts; JSONL journal and event contract; recovery with reconcile probes; adapters (headless Claude worker with judgement and construct profiles, `dia` CLI, git); single build slot | [factoryruntime.md](systems/factoryruntime/factoryruntime.md) | Approved |
| FactoryPolicy | Policy file (model allowlist, effort limits, write roots, approval rules); effort limits enforced before and during dispatch; approvals bound to versions; permission and deny rules; attention requests | [factorypolicy.md](systems/factorypolicy/factorypolicy.md) | Approved |
| FactoryCatalogue | Activity catalogue over existing skills with headless overlays; production planner; deterministic context assembly; curated knowledge with validation state | [factorycatalogue.md](systems/factorycatalogue/factorycatalogue.md) | Approved |
| EditorVerification | Real-editor journeys (Playwright over CDP + `DiaClient` state assertions); evidence bundles; test-integrity gate; conditional advisory AI evaluator; standard scenario library | [editorverification.md](systems/editorverification/editorverification.md) | Approved |
| Fabric | Separate observability and control app with the same shape as `dia_console`; network, artifacts, decisions, trace; attention inbox and controls | [fabric.md](systems/fabric/fabric.md) | Approved |
| FactoryQualification | Proves the whole factory is ready: pytest tiers with fault injection across the ten qualification areas, using reference plug-ins; becomes the factory regression suite | [factoryqualification.md](systems/factoryqualification/factoryqualification.md) | Approved |

**Prerequisite system in another application:** CluicheEditor **EditorAutomation** (@docs/specs/applications/cluicheeditor/systems/editorautomation/editorautomation.md). It covers the DiaDebugServer command gateway in the editor, a DevTools port switch, the plug-in scaffold refresh and the plug-in cap. These change the editor and are useful beyond the factory, so they are owned by CluicheEditor.

**Dependency order (bottom-up):** EditorAutomation → FactoryRuntime → FactoryPolicy → FactoryCatalogue → EditorVerification → Fabric → FactoryQualification. The event contract is fixed in FactoryRuntime from the start, even though Fabric arrives late (FAC-006).

## Shared Infrastructure Used

| Platform piece | Use |
|----------------|-----|
| DiaCLI (Click lazy commands, `utils/dia_output.py`) | `dia factory …` entry points; existing commands are the build, test and check adapters |
| `dia_console` (FastAPI + pywebview) | Pattern only: Fabric copies its shell and execution handling, but is a separate app |
| `dia docs precommit`, `dia check *`, `dia docs vcxproj-add`, `dia scaffold plugin` | Deterministic gates and generators invoked by activities |
| `dia perf convert` | Chrome-trace export of run timelines for Perfetto |
| Cluiche/Tests/E2E (pytest, `DiaClient`) | Editor journeys and the qualification suite |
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
| FAC-013 | **Home.** Factory code is a Python package in its own application folder, `Cluiche/CluicheEditorFactory/`, with the runtime, catalogue, policy and Fabric under it. DiaCLI gets one small `dia factory` command group that loads it. The group both **launches** things (`dia factory run --request <brief>` starts a run; `dia factory fabric` opens Fabric) and **controls** them (`status`, `pause`, `resume`, `cancel`, `approve`, `show`). Nothing goes through `dia launch`, which stays for built executables (user, 2026-12-05). Run data goes under `Cluiche/out/CluicheEditorFactory/` (PD-009). Policy, catalogue and knowledge are versioned in the repo | The factory is specific to CluicheEditor, so it is an application, not platform tooling; DiaCLI stays the single entry point | Accepted | Yes |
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
- (a) Playwright `connectOverCDP` with the CEF patch drives a plug-in iframe in a Debug editor.
- (b) A `DiaClient` call through the editor's DiaDebugServer gateway reaches an editor action on the right thread and reads state back.
- (c) One `claude -p` run with `--max-turns`, `--json-schema` and `dontAsk` + allowlist: confirm the turn cap stops the run, and check the `structured_output`, `num_turns` and `permission_denials` fields.

## Status

`Approved` (2026-12-05, user). App spec and system specs approved; feature specs deferred by the user. Next: the spike, then feature specs.
