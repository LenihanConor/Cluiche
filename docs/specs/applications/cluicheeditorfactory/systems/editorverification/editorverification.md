# System Spec: EditorVerification

## Parent Application
@docs/specs/applications/cluicheeditorfactory/cluicheeditorfactory.md

**Research:** @docs/research/cluiche_editor_factory/summary.md (stack layer 2; sources S1–S5, S20–S27)
**Depends on:** CluicheEditor EditorAutomation (@docs/specs/applications/cluicheeditor/systems/editorautomation/editorautomation.md)

## Purpose

EditorVerification proves a candidate plug-in works through the **real editor**:
- launch the editor with representative data;
- interact through the actual UI;
- assert the resulting native state;
- capture evidence.

It also guards test integrity, so a passing result means what it claims, and it hosts the conditional, advisory AI experience evaluator.

## Responsibilities

- **Journey runner** in `Cluiche/Tests/E2E`:
  - launch with `dia launch cluicheeditor --automation` on a per-run DevTools port, user-data folder and gateway port;
  - wait for the readiness line;
  - drive the UI with **Playwright for Python** `connectOverCDP` (pinned version, vendored CEF `Browser.*` patch, iframe-aware helpers);
  - assert native state through `DiaClient` over the editor's DiaDebugServer gateway;
  - tear down the process tree.
- **Journey format**: machine-readable journeys with these parts:
  - scenario/fixture;
  - steps by stable `data-testid`;
  - expected UI state, as ARIA snapshot (partial and regex matching);
  - expected native state, as gateway queries;
  - optional same-machine screenshot baseline.

  Journeys are written from the plan's acceptance criteria **before construction**, and live outside construct write roots (FPO-003).
- **Standard scenario library**: reusable checks the planner selects by risk:
  - load and registration;
  - selection;
  - filtering;
  - empty data;
  - invalid or deleted selection;
  - large datasets;
  - edit, undo and redo, and persistence where supported;
  - no-mutation for read-only plug-ins;
  - reconnect where a connection exists.

  Synthetic and recorded fixtures reduce reliance on a running game.
- **Evidence bundle**: a JSON report per check. It records:
  - candidate revision, configuration, fixture and environment;
  - status: passed / failed / flaky / inconclusive / missing / stale;
  - screenshots, logs and the editor session folder.

  A retry never erases the original failure.
- **Test-integrity gate**, which extends `dia docs precommit`:
  - diff rules on test, oracle and journey files in the candidate;
  - detection of removed cases and weakened assertions;
  - an abort / flag-for-human tool available to workers;
  - a mismatch between a claimed and an observed result fails the gate.
- **Conditional AI evaluator**: a judgement activity for novel interactions, material visual change or insufficient inherited evidence. It returns findings with severity, evidence, user impact and proposed disposition, and may answer "unknown". It never produces an unexplained score, and it is advisory only: it never gates on its own.
- **Inherited evidence**: reuse an earlier result only for the exact component versions and conditions it covered. A new composition is always verified fresh.

## Non-Responsibilities

- The editor-side channels (CDP switch, DiaDebugServer gateway). These come from EditorAutomation.
- Deciding which checks a plan needs. The planner (FactoryCatalogue) selects them; this system supplies and runs them.
- Performance budgets as fixed numbers. Budgets come from measured workloads and baselines, per plug-in, and Debug timing is ballpark only (memory: quick-and-dirty perf).
- Manual testing of any kind (FAC-007).

## Features

Deferred by the user (2026-12-05). Expected breakdown:

| # | Feature | Summary | Spec | Status |
|---|---------|---------|------|--------|
| 1 | Editor journey runner | Launch, ports, Playwright and patch, iframe helpers, `DiaClient` assertions, teardown | — | Not specced |
| 2 | Journey format and scenario library | Schema, ARIA and screenshot gates, standard scenarios, fixtures | — | Not specced |
| 3 | Evidence bundle | JSON report, statuses, revision binding, attachments | — | Not specced |
| 4 | Test-integrity gate | Precommit diff rules, weakening detection, abort tool, claimed vs observed | — | Not specced |
| 5 | Conditional AI evaluator | Rubric, findings format, unknown option, inheritance rules | — | Not specced |

## Decisions

| ID | Decision | Status | Binding |
|----|----------|--------|---------|
| EVR-001 | Playwright for Python is the UI driver (pinned, with a vendored patch). Raw CDP is the documented fallback. This is a conscious exception to the e2e_testing minimal-dependency rule | Accepted | Yes |
| EVR-002 | Hard gates are deterministic: ARIA snapshots, DOM and native-state assertions, same-machine pixel diffs. AI evaluation is advisory only | Accepted | Yes |
| EVR-003 | Each plug-in ships at least one journey that exercises its UI path and asserts native state. Calling a backend action directly does not count as an interaction test | Accepted | Yes |

## Inherited Binding Decisions

| ID | Decision | How it constrains EditorVerification |
|----|----------|--------------------------------------|
| FAC-007 | Automated real-editor quality | The minimum journey rule |
| FPO-003 | Construct profiles can't write tests or journeys | Where journeys live and who edits them |
| PD-015 | Tool tiers | Journeys target the Editor; live-game boundary tests belong to Inspector work |
| PD-009 | Output location | Evidence under `Cluiche/out/CluicheEditorFactory/` |

## Open Design Questions

1. **Patch maintenance.** The CEF patch has to be redone on every Playwright upgrade. Pin Playwright and upgrade deliberately, or carry a small CI check that fails when the patch no longer applies?
2. **Selector coverage.** There are only 26 `data-testid` today. Should the scaffold refresh plus a lint rule require test IDs on interactive elements in factory-built plug-ins, and should older plug-ins be retrofitted only when touched?
3. **Screenshot baselines.** Same-machine pixel diffs suit one PC but break on driver, scaling or Windows updates. Should baseline refresh be an explicit approved action, separate from the plug-in run?

## Status

`Approved` (2026-12-05, user).
