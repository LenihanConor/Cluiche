# System Spec: FactoryRuntime

## Parent Application
@docs/specs/applications/cluicheeditorfactory/cluicheeditorfactory.md

**Research:** @docs/research/cluiche_editor_factory/summary.md (stack layers 3, 4 and 5)

## Purpose

FactoryRuntime is the deterministic core of the factory. It has two halves in one spec:

- **Execution core:** owns the identity and state of everything the factory does, executes activities through adapters, survives interruption, and emits the structured record that Fabric reads.
- **Governance:** decides whether an action may happen, before it happens: which models, what each activity may touch, how much effort it may take, which actions need approval, and what is escalated to the human. It also guards test integrity so a passing result means what it claims. Prompts and the UI never enforce policy on their own (FAC-005).

(Consolidated 2026-12-05: the former FactoryPolicy system is the Governance half, and the test-integrity gate moved here from the former EditorVerification system.)

**Core concepts (paper §4):**
- A **product** is the plug-in being built.
- A **production plan** is the chosen work, a versioned artifact.
- A **run** executes one plan version.
- An **activity** is a planned unit of work.
- An **attempt** is one execution of an activity.
- **Artifacts**, **decisions**, **evidence** and **approvals** all refer to identified versions of that work.

**Seam (FRT-005):** the executor never contains policy logic. It asks a separate policy module, through one narrow interface, before every dispatch and side effect, and obeys the answer. The policy module executes nothing. The halves share a spec, not a code path.

## Responsibilities

### Execution core

- **IDs and state machine**:
  - for products, plans, runs, activities and attempts;
  - activity states: planned, queued, executing, waiting, failed, completed, cancelled, superseded;
  - cancellation is explicit and has two states, requested then confirmed.
- **Run journal**:
  - append-only JSONL per run under `Cluiche/out/CluicheEditorFactory/runs/<run-id>/`;
  - a single writer (the executor), fsync on significant steps, and a parser that tolerates a torn last line;
  - kept behind a `RunStore` interface so a DBOS backend can be swapped in later (C4).
- **Event contract**:
  - versioned record types for milestones, attempts, tool and adapter calls, decisions, artifacts, resource changes and control actions;
  - field names follow the OTel GenAI attribute vocabulary where applicable;
  - this is the single input to Fabric and to trace export.
- **Execution**:
  - dependency-aware scheduling of plan activities;
  - **one build/editor slot** plus concurrent non-build activities (FAC-012);
  - unrelated work continues while a decision is pending.
- **Recovery**:
  - on restart, reload runs that are still pending;
  - skip attempts that are completed and recorded;
  - before retrying any attempt with external effects, **reconcile** it first. Probes:
    - **git:** look for a commit trailer `Idem-Key: <key>`;
    - **file writes:** check the path and content hash;
    - **AI calls:** look for a keyed result file. If there is none, mark the attempt uncertain and count it against the activity's attempt limit.
  - builds and tests just re-run;
  - a new effect type cannot be registered without a probe.
- **Failure classification and retry**:
  - classes: transient, implementation defect, invalid assumption, architecture violation, stale knowledge, inadequate evidence, permission, resource exhaustion;
  - bounded retries, and only when there is a reason to expect progress;
  - repeated identical failures escalate instead of repeating (the stop rule is the effort limit below);
  - the failure history is preserved;
  - factory-adapter faults are kept distinct from product defects.
- **Adapters**:
  - **Claude worker:** `claude -p --output-format json`, with `--bare`, `--permission-mode dontAsk`, scoped `--allowedTools` (generated from policy, see Worker permissions), `--max-turns`, a wall-clock timeout, and `--json-schema` for the judgement profile;
  - **`dia` CLI:** builds, tests, checks, scaffold, vcxproj-add;
  - **git:** a factory branch, commits with idem-key trailers, and a diff against the target revision;
  - each adapter returns structured results and honours fault-injection flags only under the factory test flag.
- **Redirection**: human redirection creates a new plan or artifact version. Downstream work and approvals that depend on the changed input are marked stale; unrelated results are kept. History is never rewritten.
- **CLI surface**: one small `dia factory` group (FAC-013).
  - Launch: `run --request <brief>` starts a run; `fabric` opens the Fabric app.
  - Control: `status`, `pause`, `resume`, `cancel`, `retry`, `approve`, `show`.
  - Every action Fabric can take is also available here (FAC-006). `dia launch` is not used.
- **Trace export**: an adapter from the journal to Chrome trace JSON, reusing `dia perf convert`'s writer, with one track per activity lane.

### Governance

- **Policy file**: a versioned, repo-checked file (format left to the feature spec) covering:
  - provider and model allowlist per activity profile, with escalation rules (Opus needs approval);
  - effort limits per activity profile and per run;
  - write roots and denied paths per profile;
  - data-handling rules for what may leave the machine;
  - approval rules (what is routine, significant or critical);
  - refinement-round limits;
  - quality-ambition presets.
- **Effort limits** (FAC-004: no cost accounting):
  - per attempt: a turn cap (passed as `--max-turns`) and a wall-clock timeout enforced by the executor, which kills the process tree on expiry;
  - per activity: a maximum number of attempts; repeated identical failures stop early;
  - per product: a maximum number of autonomous refinement rounds (default 3);
  - per run: a maximum number of concurrent AI activities (FAC-012);
  - checked before dispatch and enforced during it; at a limit, new AI work pauses and a blocking request is raised;
  - records turns, attempts, elapsed time and human attention as separate measures.
- **Approvals**:
  - bound to a specific action and artifact version;
  - invalidated when the scope or the material arguments of an action change;
  - persist across restart;
  - "no response" is never approval;
  - delegation is explicit and scoped, by individual decision or by category.
- **Attention requests**:
  - classified as blocking, decision, optional review or informational;
  - carry what is needed, why now, the recommendation, alternatives, the affected work and the consequence of waiting;
  - prioritised by impact and grouped.
- **Worker permissions**: generate each attempt's `--allowedTools`, write roots and deny rules from policy. Tests, oracles, acceptance journeys and specs are always denied to construct profiles.
- **Test-integrity gate**, which extends `dia docs precommit`:
  - diff rules on test, oracle and journey files in the candidate;
  - detection of removed cases and weakened assertions;
  - an abort / flag-for-human tool available to workers;
  - a mismatch between a claimed and an observed result fails the gate.
- **Overrides**: human overrides of models or effort limits are explicit, scoped and audited, and never rewrite global policy silently.
- **Untrusted content**: repository text, tool output and retrieved documents are data. Instructions embedded in them are never treated as policy changes or approvals.

## Non-Responsibilities

- Deciding *what* to do. That is the planner and activity definitions in FactoryCatalogue.
- Choosing which activities a plan contains. Governance only validates the plan's limits and approval boundaries.
- Editor journeys, their format and evidence (EditorAutomation). The integrity gate here only checks that journeys and tests were not weakened.
- The advisory AI evaluator (FactoryCatalogue).
- Presentation (Fabric renders the attention inbox; the CLI lists it too).
- Any money, token or billing accounting (FAC-004).
- Exactly-once effects across arbitrary tools. It guarantees at-least-once with reconcile, and nothing stronger.

## Features

Deferred by the user (2026-12-05). Expected breakdown (consolidated 2026-12-05 from five Runtime features and four Policy features, with the overlapping retry/limit and permission/adapter work merged, plus the integrity gate):

| # | Feature | Group | Summary | Spec | Status |
|---|---------|-------|---------|------|--------|
| 1 | Run model and journal | Execution core | IDs, state machine, `RunStore` JSONL backend, event contract v1 | — | Not specced |
| 2 | Executor, scheduling and effort limits | Execution core | Dependency scheduling, build slot, cancellation, redirection and staleness; turn caps, timeouts, attempt and refinement limits; pause and ask; separate measures | — | Not specced |
| 3 | Recovery and reconcile | Execution core | Restart and replay, three reconcile probes, failure classes, retry rules | — | Not specced |
| 4 | Adapters and worker permissions | Execution core | Claude worker profiles, `dia` CLI, git; structured results; fault flags; allowed tools, write roots and deny rules per attempt | — | Not specced |
| 5 | CLI control and trace export | Execution core | `dia factory …` commands, Chrome-trace export | — | Not specced |
| 6 | Policy file and validation | Governance | Schema, allowlists, caps, write roots, approval rules, presets; the policy-module interface the executor calls (FRT-005) | — | Not specced |
| 7 | Approvals and attention requests | Governance | Version-bound approvals, staleness, delegation, request classes, untrusted-content handling | — | Not specced |
| 8 | Test-integrity gate | Governance | Precommit diff rules, weakening detection, abort tool, claimed vs observed | — | Not specced |

## Decisions

| ID | Decision | Status | Binding |
|----|----------|--------|---------|
| FRT-001 | The JSONL journal is the authoritative run state, behind a `RunStore` interface. SQLite is added only as an index if queries need it; DBOS is a later swap | Accepted | Yes |
| FRT-002 | Only git, file-write and AI-call effects need reconcile probes. Every other step must be safe to re-run | Accepted | Yes |
| FRT-003 | One worker adapter type (`claude -p`) with two profiles: judgement (schema output, read-only, low turns) and construct (scoped write roots, higher cap) | Accepted | Yes |
| FRT-004 | Workers never commit or edit plan status. The executor commits on the factory branch and records state | Accepted | Yes |
| FRT-005 | The executor and the policy module are separate code units behind one narrow interface: the executor never decides policy, the policy module never executes. (Added by the 2026-12-05 consolidation to keep the old Runtime/Policy seam testable) | Accepted | Yes |
| FPO-001 | Every AI attempt is dispatched with a turn cap and a timeout, and the executor refuses dispatch when the activity's attempts or the product's refinement rounds are exhausted. No attempt runs unbounded | Accepted | Yes |
| FPO-002 | Hard allow/deny uses Claude permission and deny rules plus executor checks. Hooks are at most a second layer, configured to fail closed | Accepted | Yes |
| FPO-003 | Construct profiles can never write to tests, oracles, acceptance journeys or specs. Changing those needs a separate judgement activity plus approval | Accepted | Yes |

FPO-* IDs were carried over from the former FactoryPolicy spec so existing citations still resolve.

## Inherited Binding Decisions

| ID | Decision | How it constrains FactoryRuntime |
|----|----------|----------------------------------|
| FAC-003 | Deterministic executor, AI workers | All authoritative state lives here; nothing is read back from model prose |
| FAC-004 | No cost accounting; effort limits | Every AI attempt runs with a turn cap and timeout; attempts are counted; the limits design |
| FAC-005 | Enforcement at boundaries; untrusted content is data | No prompt-only rules |
| FAC-006 | Observability is produced by execution | The event contract is complete enough for Fabric; there is a CLI for every control |
| FAC-007 | Automated real-editor quality | The integrity gate protects the minimum-journey rule |
| FAC-010 | Risk-based acceptance; the user merges until policy changes | The approval rule for integration |
| FAC-011 | Ambition sets effort | Default limits per ambition in the policy file |
| FAC-012 | Single build slot | Builds and editor sessions are serialised |
| FAC-016 | Rule-based model selection, Opus needs approval | Allowlist and escalation |
| PD-009 | Output under `Cluiche/out/` | Journal location |

## Open Design Questions

1. **Headless flag stability.** The worker adapter relies on documented `claude -p` flags (spike c). If one is missing or behaves differently, does the judgement profile fall back to a thin SDK call, which would mean two adapters?
2. **Resuming AI calls.** If an attempt is uncertain, do we re-run it fresh or `--resume` its session? Resuming saves context and time, but the resumed session's turn count includes earlier turns, so limits must count them once.
3. **Journal granularity.** How much tool-level detail does a construct attempt record (every tool call from stream-json, or the final result only)? It trades diagnostic power against size and redaction burden.
4. **Limit defaults.** Turn caps and timeouts per profile have no data behind them yet. Start generous and tighten from the first runs' recorded turns and times, or start tight and accept more pauses?
5. **Subscription usage windows.** If AI runs hit plan usage limits mid-run, the worker fails with a rate or usage error. Should that be classified as a transient failure (wait and retry) or a blocking request?
6. **What makes a change "significant"?** Classifying significant versus critical decisions mechanically (touching a shared header, a new dependency, a UX deviation) will be imperfect. How much classification stays rules-only, and how much does the planner propose for the policy to check?

## Status

`Approved` (2026-12-05, user). Amended 2026-12-05 (user) to absorb the former FactoryPolicy system and the test-integrity gate from the former EditorVerification system.
