# System Spec: FactoryPolicy

## Parent Application
@docs/specs/applications/cluicheeditorfactory/cluicheeditorfactory.md

**Research:** @docs/research/cluiche_editor_factory/summary.md (stack layer 5)

## Purpose

FactoryPolicy decides whether an action may happen, before it happens. It owns the factory's authority model: which models may be used, what each activity may touch, how much effort it may take, which actions need approval, and what is escalated to the human. FactoryRuntime asks it before every dispatch and every side effect. Prompts and the UI never enforce policy on their own (FAC-005).

## Responsibilities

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
- **Permission rules for workers**: generate each attempt's `--allowedTools`, write roots and deny rules from policy. Tests, oracles, acceptance journeys and specs are always denied to construct profiles.
- **Overrides**: human overrides of models or effort limits are explicit, scoped and audited, and never rewrite global policy silently.
- **Untrusted content**: repository text, tool output and retrieved documents are data. Instructions embedded in them are never treated as policy changes or approvals.

## Non-Responsibilities

- Executing anything. FactoryRuntime executes; FactoryPolicy only decides.
- Choosing which activities a plan contains (FactoryCatalogue planner). Policy only validates the plan's limits and approval boundaries.
- Presenting requests (Fabric renders the attention inbox; the CLI lists it too).
- Any money, token or billing accounting (FAC-004).

## Features

Deferred by the user (2026-12-05). Expected breakdown:

| # | Feature | Summary | Spec | Status |
|---|---------|---------|------|--------|
| 1 | Policy file and validation | Schema, allowlists, caps, write roots, approval rules, presets | — | Not specced |
| 2 | Effort limits | Turn caps, timeouts, attempt and refinement limits; pause and ask; separate measures | — | Not specced |
| 3 | Approvals and attention requests | Version-bound approvals, staleness, delegation, request classes | — | Not specced |
| 4 | Worker permission generation | Allowed tools, write roots, deny rules per attempt; untrusted-content handling | — | Not specced |

## Decisions

| ID | Decision | Status | Binding |
|----|----------|--------|---------|
| FPO-001 | Every AI attempt is dispatched with a turn cap and a timeout, and the executor refuses dispatch when the activity's attempts or the product's refinement rounds are exhausted. No attempt runs unbounded | Accepted | Yes |
| FPO-002 | Hard allow/deny uses Claude permission and deny rules plus executor checks. Hooks are at most a second layer, configured to fail closed | Accepted | Yes |
| FPO-003 | Construct profiles can never write to tests, oracles, acceptance journeys or specs. Changing those needs a separate judgement activity plus approval | Accepted | Yes |

## Inherited Binding Decisions

| ID | Decision | How it constrains FactoryPolicy |
|----|----------|---------------------------------|
| FAC-004 | No cost accounting; effort limits | The limits design |
| FAC-005 | Enforcement at boundaries; untrusted content is data | No prompt-only rules |
| FAC-010 | Risk-based acceptance; the user merges until policy changes | The approval rule for integration |
| FAC-011 | Ambition sets effort | Default limits per ambition in the policy file |
| FAC-016 | Rule-based model selection, Opus needs approval | Allowlist and escalation |

## Open Design Questions

1. **Limit defaults.** Turn caps and timeouts per profile have no data behind them yet. Start generous and tighten from the first runs' recorded turns and times, or start tight and accept more pauses?
2. **Subscription usage windows.** If AI runs hit plan usage limits mid-run, the worker fails with a rate or usage error. Should that be classified as a transient failure (wait and retry) or a blocking request?
3. **What makes a change "significant"?** Classifying significant versus critical decisions mechanically (touching a shared header, a new dependency, a UX deviation) will be imperfect. How much classification stays rules-only, and how much does the planner propose for the policy to check?

## Status

`Approved` (2026-12-05, user).
