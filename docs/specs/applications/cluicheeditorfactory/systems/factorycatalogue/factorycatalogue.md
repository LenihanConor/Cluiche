# System Spec: FactoryCatalogue

## Parent Application
@docs/specs/applications/cluicheeditorfactory/cluicheeditorfactory.md

**Research:** @docs/research/cluiche_editor_factory/summary.md (stack layers 6 and 7)

## Purpose

FactoryCatalogue holds what the factory knows how to do and what it knows about Cluiche. It covers:
- the **activity catalogue**;
- the **production planner**, which turns a request into a plan built from catalogue activities;
- **context assembly**, which gives each attempt exactly the knowledge and artifacts it needs;
- the **curated knowledge** those draw on.

It makes the factory adaptive without being unpredictable: the AI plans the work, and deterministic infrastructure validates and runs it.

## Responsibilities

- **Activity definitions**: one small versioned file per activity. Each declares:
  - required inputs;
  - the worker profile (judgement or construct) or a deterministic executor;
  - the instruction source, i.e. a referenced `.claude/skills/*` file plus a **headless overlay** that replaces interactive steps such as asking the user or committing;
  - output schema;
  - completion evidence;
  - knowledge inputs;
  - permissions;
  - cap.

  Every activity is testable in isolation. The skill content hash is pinned in each attempt record.
- **Initial catalogue**, covering the paper's activities:
  - understand and challenge;
  - consult and discover;
  - research and explore;
  - design and prototype, including the HTML mockup practice;
  - construct;
  - verify;
  - evaluate and refine;
  - deliver and learn.

  Orchestrator skills (`implement.md`, `dispatch.md`) are absorbed into the executor, not invoked.
- **Production planner**: a judgement activity that turns a request into a schema-typed plan. The plan covers:
  - outcome and critical journeys;
  - acceptance criteria, written before construction;
  - ambition;
  - selected activities with dependencies;
  - skipped activities, each with a one-line reason;
  - increments for complex products;
  - effort estimate against the ambition's limits, with likely insufficiency disclosed;
  - approval boundaries.

  The planner also routes live-game requests to the Inspector tier (FAC-002). Plan revisions after a failure return to the activity that can fix the cause.
- **Plan validation**: deterministic checks that the plan uses only catalogue activities, includes the mandatory checks, respects policy limits and declares acceptance before construction.
- **Context assembly**: deterministic. It assembles the activity's declared knowledge inputs, relevant contracts, nearby example plug-ins, current requirements and decisions, affected code paths and failure evidence. It passes structured outputs between activities, never conversation histories, and records which knowledge and artifact versions went into each attempt.
- **Curated knowledge**:
  - Frontmatter fields `authority`, `validation` (current / stale / disputed / proposed) and `validated_on` on existing specs, module.md and steering docs.
  - 3–5 new plug-in pattern docs (for example an inspector over EditorAPI, list/detail, editor with undo and persistence, connection-loss handling), together with the exemplar plug-ins they cite.
  - Staleness detection reuses `dia check spec-sync` and checks the commits that touched each entry's cited sources.
  - When documentation and code disagree, the conflict is surfaced, not resolved silently.
- **Conditional AI evaluator** (moved here from the former EditorVerification system): a judgement activity defined in the catalogue, used for novel interactions, material visual change or insufficient inherited evidence. It returns findings with severity, evidence, user impact and proposed disposition, and may answer "unknown". It never produces an unexplained score, and it is advisory only: it never gates on its own (EVR-002).
- **Inherited evidence**: the planner may reuse an earlier result only for the exact component versions and conditions it covered. A new composition is always verified fresh.
- **Controlled improvement**: recurring failures, recurring expensive AI work and repeated discoveries become proposals. Verifiable facts are applied automatically after validation. Changes to standards, prompts, overlays or catalogue behaviour need approval, and are versioned and reversible. Improvement work never consumes a plug-in's effort limits unless authorised.

## Non-Responsibilities

- Running activities or enforcing limits (FactoryRuntime, including its governance half).
- The scenario library, journey format and evidence bundle (EditorAutomation). The planner selects from that library; it does not own it.
- Per-user Claude memory. That is never factory knowledge (FAC-015).
- Rewriting the existing skills. They are referenced, and edited only through normal approved changes.

## Features

Deferred by the user (2026-12-05). Expected breakdown:

| # | Feature | Summary | Spec | Status |
|---|---------|---------|------|--------|
| 1 | Activity definition format and initial catalogue | Definition schema, headless overlays, skill pinning, first activities | — | Not specced |
| 2 | Production planner and plan validation | Plan schema, acceptance-first, skip reasons, increments, routing | — | Not specced |
| 3 | Context assembly | Declared inputs, examples, failure evidence, provenance records | — | Not specced |
| 4 | Curated knowledge and validation | Frontmatter fields, pattern docs, staleness checks, conflict surfacing | — | Not specced |
| 5 | Controlled improvement | Proposals, automatic fact updates, approval for standards | — | Not specced |
| 6 | Conditional AI evaluator | Rubric, findings format, unknown option, inheritance rules (moved from the former EditorVerification, 2026-12-05) | — | Not specced |

## Decisions

| ID | Decision | Status | Binding |
|----|----------|--------|---------|
| FCA-001 | Activity instructions reference existing skills plus a headless overlay; skills are not copied or rewritten for the factory | Accepted | Yes |
| FCA-002 | Acceptance criteria and critical journeys are fixed in the plan before any construct activity is dispatched | Accepted | Yes |
| FCA-003 | No new knowledge store: validation state lives in frontmatter on the existing documents, plus a few pattern docs | Accepted | Yes |

## Inherited Binding Decisions

| ID | Decision | How it constrains FactoryCatalogue |
|----|----------|------------------------------------|
| FAC-002 | Editor plug-ins only; live views go to the Inspector | Planner routing rule |
| FAC-008 | Adaptive process from a curated catalogue; mandatory checks never skipped | Plan validation |
| FAC-009 | Reuse first; framework changes escalate | Planner must propose, not silently extend, shared code |
| FAC-015 | Curated, validated knowledge | Knowledge rules |
| Memory: editor mockups | An HTML mockup comes before editor UI work | The design activity produces a mockup when the plan includes UI design. Whether a human must approve it follows FAC-010 |

## Open Design Questions

1. **Overlay drift.** Skills change for interactive reasons. How do we detect that a skill edit broke its headless overlay: a catalogue test per activity run in the fast readiness tier, or a hash change that forces review?
2. **Who writes the pattern docs?** Writing them by hand gives quality, and having the factory draft them gives speed. Drafting them as the first "deliver and learn" output of qualification would test the improvement loop early.
3. **Planner calibration.** The first plans will over- or under-select activities. Should the first N real requests require plan approval regardless of risk, to build evidence for the skip rules?

## Status

`Approved` (2026-12-05, user). Amended 2026-12-05 (user) to absorb the conditional AI evaluator from the former EditorVerification system.
