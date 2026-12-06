# Research Summary — CluicheEditorFactory

**Session folder:** docs/research/cluiche_editor_factory/
**Date:** 2026-12-05

## One-Line Answer

A deterministic Python factory (`dia factory`) runs budget-capped, headless Claude Code activities. It records everything in a JSONL journal, verifies plug-ins through the real editor (Playwright plus a DiaDebugServer gateway), and is observed and directed through a separate Fabric app.

## Journey

1. **Explored:** the repo already has about half the factory informally: skills, the `dia` CLI, `dia agent`, `dia_console`, the game E2E harness and the editor action registry. The missing backbone is authoritative run state, enforcement outside the prompt, durable resume and editor E2E. 26 external sources confirm the main failure modes: test weakening, trusting model reports, retry loops and over-trusting LLM judges.
2. **Ideated:** 7 whole-factory architectures plus 6 shared enablers. C2 was dropped and C3 folded into C1 once estimated cost was accepted.
3. **Evaluated:** the candidates turned out to be layers, not rivals, so evaluate.md records one decision per layer instead of weighted scores.
4. **Chose:** the C1 stack with cuts 1/4/5/6/7. Fabric is a separate app shaped like `dia_console`.

## Chosen Work Item

**Name:** CluicheEditorFactory
**Home module:** DiaCLI (`dia factory`), a new Fabric app, editor enablers in DiaEditor, DiaUICEF and CluicheEditor, and E2E in Cluiche/Tests/E2E
**Suggested spec type:** Application, with system specs per layer group
**Estimated size:** L overall (several systems)

## Key Insights from Exploration

- The biggest gap is the editor's external command and state channel. DiaDebugServer's DiaAPI gateway plus the cross-registration in `EditorActionRegistry` should close it cheaply (to verify).
- CEF lacks the `Browser.*` CDP domain, so Playwright needs a vendored patch. DevTools is enabled only in Debug builds, on fixed port 9222.
- Test weakening is measured and common. Mechanical gates (deny rules, precommit diff rules, acceptance journeys outside the builder's write roots) are mandatory.
- Headless cost fields are estimates, can be zeroed on a crash, and double-count on resume. Enforce limits by reserving per-call caps before dispatch.
- Hooks fail open, so use permission rules for hard allow and deny.
- Plug-ins are static libs capped at 16, so integration is serial and touches the editor's vcxproj every time.

## Discarded Candidates

| Candidate | Why discarded |
|-----------|--------------|
| C2 SDK-Native | Exact accounting not needed |
| C4 DBOS | Deferred swap behind the journal interface |
| C5 Enforced Skills | Not a factory; useful pieces harvested |
| C6 Temporal | Too heavy operationally |
| C7 Editor-Hosted | Rebuilds its own host |

## References

- docs/research/cluiche_editor_factory/explore.md
- docs/research/cluiche_editor_factory/ideate.md
- docs/research/cluiche_editor_factory/evaluate.md
- docs/research/cluiche_editor_factory/choose.md
- White paper: CluicheEditorFactory_White_Paper.docx (user's Downloads; not in repo)
