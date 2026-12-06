# System Spec: FactoryQualification

## Parent Application
@docs/specs/applications/cluicheeditorfactory/cluicheeditorfactory.md

**Research:** @docs/research/cluiche_editor_factory/summary.md (stack layer 9)

## Purpose

FactoryQualification proves the **factory** is ready for routine production. It tests the factory itself, not just whether one generated plug-in happened to work. It uses representative reference plug-ins, controlled fault injection and known expected outcomes, including at least one real editor integration. Once the factory is qualified, the suite stays as its regression suite.

A failed mandatory qualification means the factory is incomplete. It is never a reason to relabel a requirement optional (paper §12).

## Responsibilities

- **Two test tiers** in `Cluiche/Tests/E2E`:
  - **fast**: AI adapters mocked, deterministic, run on every factory change;
  - **slow**: real `claude -p` calls under tight effort limits and the real editor; required before declaring ready, and after major factory changes.
- **Fault injection**: adapter-level flags for provider failure, process kill mid-attempt, lost acknowledgement after a commit or AI call, build failure, flaky journey, and over-limit dispatch. The flags are honoured only under the factory test flag and listed in one place.
- **Reference plug-ins**: a small set of known cases with expected outcomes, at least a read-only inspector and an editing plug-in with undo and persistence. The count and choice are settled in the feature spec (open question 1).
- **Coverage of the ten qualification areas** (paper §12):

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

- **Thresholds from discovery**: responsiveness, data volumes, storage and retention, and overhead are set from measured baselines and approved, never invented.
- **Release evidence**: observed results, remaining limitations, operating and recovery instructions, configuration guidance and the validated knowledge baseline.

## Non-Responsibilities

- Plug-in-level verification during normal runs (EditorVerification).
- Long-term regression of plug-ins themselves. Their journeys live with each plug-in.
- Sanitizer and Release benchmarking. These run only on request (memory: sanitizer on request; quick-and-dirty perf).

## Features

Deferred by the user (2026-12-05). Expected breakdown:

| # | Feature | Summary | Spec | Status |
|---|---------|---------|------|--------|
| 1 | Tiers and fault-injection framework | Fast/slow tiers, flag registry, adapter hooks | — | Not specced |
| 2 | Reference plug-ins and expected outcomes | Choice of cases, seeded defects, fixtures | — | Not specced |
| 3 | Area scenarios | Scenarios for each of the ten areas | — | Not specced |
| 4 | Readiness report | Release evidence bundle and the user's sign-off | — | Not specced |

## Decisions

| ID | Decision | Status | Binding |
|----|----------|--------|---------|
| FQU-001 | Qualification is pytest in the existing E2E harness, and it becomes the factory's permanent regression suite | Accepted | Yes |
| FQU-002 | Mocked adapters alone cannot declare readiness: the slow tier with real calls and a real editor must pass | Accepted | Yes |

## Inherited Binding Decisions

| ID | Decision | How it constrains FactoryQualification |
|----|----------|----------------------------------------|
| FAC-001 | Factory first; complete, not perfect | Routine production starts only after qualification passes |
| FAC-007 | Real-editor quality | At least one real editor integration in qualification |
| Memory: verification cadence | Narrow runs while iterating; full runs at close-out | Slow tier runs at close-out, not on every change |

## Open Design Questions

1. **How many reference plug-ins?** Two (read-only inspector plus editor with undo) or three (adding a live-data view)? Under PD-015 a live-data view is arguably Inspector-tier, which argues for two.
2. **Slow-tier cadence.** Real calls use plan quota and time on every slow run. How often does it run (per factory release, weekly, on demand)?
3. **Repository-integrity scenarios.** With builds serialised (FAC-012), how much concurrent-change isolation is worth demonstrating: the user editing the tree during a run, or only factory-internal concurrency?

## Status

`Approved` (2026-12-05, user).
