# Research: Choice — CluicheEditorFactory

**Date:** 2026-12-05
**Chosen candidate:** The C1 stack (Headless Wrapper Factory with cuts 1/4/5/6/7 and enablers E1–E6), as laid out layer by layer in evaluate.md

## Rationale

- It meets every must in the white paper with the least new machinery: one headless worker adapter, a JSONL journal, a ledger with reservations made before dispatch, a catalogue over the existing skills, and the existing E2E harness. The editor command channel reuses DiaDebugServer's gateway.
- The user confirmed the per-layer decisions in conversation and asked to move straight to the app and system specs.

## What Was Ruled Out

| Candidate | Reason not chosen |
|-----------|------------------|
| C2 SDK-Native | Its main reason was exact token accounting. The user accepted Claude Code's estimated cost figures instead. |
| C3 Hybrid Worker | Folded into C1 as the judgement profile (`--json-schema`). |
| C4 DBOS-Backed | Deferred. It can replace the journal later because the journal sits behind an interface. |
| C5 Enforced Skills | Fails the deterministic-executor must. Its deny rules and test-integrity gate were taken into C1. |
| C6 Temporal | Too heavy: it needs a server running on a single-user desktop. |
| C7 Editor-Hosted | The factory would rebuild and relaunch its own host, and the paper says the UI must be able to disconnect without harming a run. |
| Fabric inside `dia_console` | The user wants Fabric as a separate app with the same shape. |
| Raw CDP as the primary UI driver | The user kept Playwright. Raw CDP is the fallback. |

## Pre-Spec Commitments

- Factory first: the factory is coherent and qualified before routine plug-in production. "Complete, not perfect."
- The white paper and the ChatGPT design decisions are direction, not a contract.
- The factory produces CluicheEditor plug-ins only. Requests for live-game views are routed to the Inspector tier (PD-015).
- Cost figures are estimates. Hard limits come from per-call caps reserved before dispatch.
- Fabric is a separate app with the same shape as `dia_console`.
- Playwright (pinned version, vendored CEF patch) plus `DiaClient` state assertions.
- A spike (about 2 days) comes before feature specs. It checks three things: Playwright against CEF, the gateway's threading, and the headless flags.
- Build the app and system specs now; feature specs come later.
- **Open:** billing basis (API key or subscription), which decides the ledger's units.

## Next Step

Run `/spec-app CluicheEditorFactory`, then `/spec-system` for each layer group.
Home: DiaCLI tooling (`dia factory`), a separate Fabric app, and editor enablers in DiaEditor, DiaUICEF and CluicheEditor.
