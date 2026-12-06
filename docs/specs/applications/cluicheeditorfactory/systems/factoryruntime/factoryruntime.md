# System Spec: FactoryRuntime

## Parent Application
@docs/specs/applications/cluicheeditorfactory/cluicheeditorfactory.md

**Research:** @docs/research/cluiche_editor_factory/summary.md (stack layers 3 and 4)

## Purpose

FactoryRuntime is the deterministic core of the factory. It owns the identity and state of everything the factory does, executes activities through adapters, survives interruption, and emits the structured record that Fabric and qualification read.

**Core concepts (paper §4):**
- A **product** is the plug-in being built.
- A **production plan** is the chosen work, a versioned artifact.
- A **run** executes one plan version.
- An **activity** is a planned unit of work.
- An **attempt** is one execution of an activity.
- **Artifacts**, **decisions**, **evidence** and **approvals** all refer to identified versions of that work.

## Responsibilities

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
  - repeated identical failures escalate instead of repeating;
  - the failure history is preserved;
  - factory-adapter faults are kept distinct from product defects.
- **Adapters**:
  - **Claude worker:** `claude -p --output-format json`, with `--bare`, `--permission-mode dontAsk`, scoped `--allowedTools`, `--max-turns`, a wall-clock timeout, and `--json-schema` for the judgement profile;
  - **`dia` CLI:** builds, tests, checks, scaffold, vcxproj-add;
  - **git:** a factory branch, commits with idem-key trailers, and a diff against the target revision;
  - each adapter returns structured results and honours fault-injection flags only under the factory test flag.
- **Redirection**: human redirection creates a new plan or artifact version. Downstream work and approvals that depend on the changed input are marked stale; unrelated results are kept. History is never rewritten.
- **CLI surface**: one small `dia factory` group (FAC-013).
  - Launch: `run --request <brief>` starts a run; `fabric` opens the Fabric app.
  - Control: `status`, `pause`, `resume`, `cancel`, `retry`, `approve`, `show`.
  - Every action Fabric can take is also available here (FAC-006). `dia launch` is not used.
- **Trace export**: an adapter from the journal to Chrome trace JSON, reusing `dia perf convert`'s writer, with one track per activity lane.

## Non-Responsibilities

- Deciding *what* to do. That is the planner and activity definitions in FactoryCatalogue.
- Deciding *whether* an action is allowed. FactoryRuntime calls FactoryPolicy before every dispatch and side effect, and never decides policy itself.
- Editor journeys and evidence semantics (EditorVerification).
- Presentation (Fabric).
- Exactly-once effects across arbitrary tools. It guarantees at-least-once with reconcile, and nothing stronger.

## Features

Deferred by the user (2026-12-05). Expected breakdown:

| # | Feature | Summary | Spec | Status |
|---|---------|---------|------|--------|
| 1 | Run model and journal | IDs, state machine, `RunStore` JSONL backend, event contract v1 | — | Not specced |
| 2 | Executor and scheduling | Dependency scheduling, build slot, cancellation, redirection and staleness | — | Not specced |
| 3 | Recovery and reconcile | Restart and replay, three reconcile probes, failure classes, retry rules | — | Not specced |
| 4 | Adapters | Claude worker profiles, `dia` CLI, git; structured results; fault flags | — | Not specced |
| 5 | CLI control and trace export | `dia factory …` commands, Chrome-trace export | — | Not specced |

## Decisions

| ID | Decision | Status | Binding |
|----|----------|--------|---------|
| FRT-001 | The JSONL journal is the authoritative run state, behind a `RunStore` interface. SQLite is added only as an index if queries need it; DBOS is a later swap | Accepted | Yes |
| FRT-002 | Only git, file-write and AI-call effects need reconcile probes. Every other step must be safe to re-run | Accepted | Yes |
| FRT-003 | One worker adapter type (`claude -p`) with two profiles: judgement (schema output, read-only, low turns) and construct (scoped write roots, higher cap) | Accepted | Yes |
| FRT-004 | Workers never commit or edit plan status. The executor commits on the factory branch and records state | Accepted | Yes |

## Inherited Binding Decisions

| ID | Decision | How it constrains FactoryRuntime |
|----|----------|----------------------------------|
| FAC-003 | Deterministic executor, AI workers | All authoritative state lives here; nothing is read back from model prose |
| FAC-004 | No cost accounting; effort limits | Every AI attempt runs with a turn cap and timeout; attempts are counted |
| FAC-006 | Observability is produced by execution | The event contract is complete enough for Fabric; there is a CLI for every control |
| FAC-012 | Single build slot | Builds and editor sessions are serialised |
| PD-009 | Output under `Cluiche/out/` | Journal location |

## Open Design Questions

1. **Headless flag stability.** The worker adapter relies on documented `claude -p` flags (spike c). If one is missing or behaves differently, does the judgement profile fall back to a thin SDK call, which would mean two adapters?
2. **Resuming AI calls.** If an attempt is uncertain, do we re-run it fresh or `--resume` its session? Resuming saves context and time, but the resumed session's turn count includes earlier turns, so limits must count them once.
3. **Journal granularity.** How much tool-level detail does a construct attempt record (every tool call from stream-json, or the final result only)? It trades diagnostic power against size and redaction burden.

## Status

`Approved` (2026-12-05, user).
