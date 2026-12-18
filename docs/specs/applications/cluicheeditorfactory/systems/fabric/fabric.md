# System Spec: Fabric

## Parent Application
@docs/specs/applications/cluicheeditorfactory/cluicheeditorfactory.md

**Research:** @docs/research/cluiche_editor_factory/summary.md (stack layer 8; sources S28–S31)

## Purpose

Fabric is the human's view of the factory and its control surface. It is a professional, engaging, **living production network**, inspired by transit diagrams and living systems but not literal: no trains, ants or game mechanics. It shows what is happening, what has been produced, why decisions were made, and where human direction is needed.

It is a **separate desktop app**, built like `dia_console` but separate from it (FAC-014). It reads the factory journal and calls the factory's control API. Closing it never affects a run.

## Responsibilities

- **App shell**:
  - a FastAPI app on `127.0.0.1` with an ephemeral port, inside a pywebview native window;
  - launched with `dia factory fabric`;
  - the shell and execution-handling patterns are borrowed from `dia_console`; shared code is extracted only once both apps need it.
- **Read model**: built from the FactoryRuntime journal and event contract. Fabric never needs a running model to explain state.
- **V1 perspectives**, joined by semantic zoom from factory to product to activity to artifact:
  - **Network**: where everything is right now, as a production network with active products, plan graphs, bottlenecks, and blocked or waiting work.
  - **Artifacts**: what has been produced, each in its native form:
    - editable brief;
    - side-by-side alternatives;
    - launchable mockup or prototype;
    - code diff;
    - annotated screenshot;
    - journey result;
    - trace.
  - **Decisions**: why things are the way they are. Each shows the question, the option chosen, alternatives, rationale, evidence, authority and consequences.
  - **Trace**: what actually happened, with attempts, tool and adapter calls, retries, failures, turns and time. Each trace links to "View in Perfetto" through the trace export.
- **Attention inbox**:
  - blocking, decision, review and informational requests, prioritised and grouped;
  - actions: select an option, give direction, ask for bounded exploration, or delegate within policy;
  - independent work visibly continues meanwhile.
- **Controls** (always through the factory control API, so the CLI can do the same):
  - change priority;
  - pause, resume, cancel (showing requested versus confirmed, and what may still complete);
  - revise a requirement, showing the work and evidence it invalidates;
  - challenge a decision;
  - request targeted rework;
  - authorised model and effort-limit adjustments.

  Advanced controls are progressively disclosed.
- **Truthful motion**:
  - animation only for real execution or transitions;
  - stalled things look stalled;
  - no made-up percentages or completion times.
- **Accessibility and alternatives**:
  - search and keyboard access;
  - reduced-motion mode;
  - a plain list view alongside the network.
- **Mockup first**: a visual HTML mockup of the network, inbox and artifact views, approved before the UI is built (memory: editor mockups; approval is recorded in the spec once given).

## Non-Responsibilities

- Execution or policy decisions. Fabric only requests actions; FactoryRuntime (including its governance half) decides.
- Being inside CluicheEditor or `dia_console` (FAC-014, C7).
- Cinematic replay, the engineering atlas, historical analytics, pipeline authoring. All deferred beyond V1.
- Showing raw model reasoning. Decisions are summaries; raw messages are optional diagnostics, subject to retention policy.

## Features

Deferred by the user (2026-12-05). Expected breakdown:

| # | Feature | Summary | Spec | Status |
|---|---------|---------|------|--------|
| 0 | Fabric mockup | HTML mockup of network, zoom, inbox, artifact and decision views | — | Not specced |
| 1 | App shell and read model | Separate FastAPI + pywebview app, journal reader, live updates | — | Not specced |
| 2 | Network and list views | Production network, plan graphs, semantic zoom, list alternative | — | Not specced |
| 3 | Artifacts, decisions and trace | Native viewers, decision cards, trace view + Perfetto link | — | Not specced |
| 4 | Attention inbox and controls | Request classes, actions, controls via the control API | — | Not specced |

## Decisions

| ID | Decision | Status | Binding |
|----|----------|--------|---------|
| FAB-001 | Fabric is a separate app with the same shape as `dia_console` | Accepted | Yes |
| FAB-002 | Fabric holds no authoritative state. It reads the journal and acts only through the factory control API; every action is also available from the CLI | Accepted | Yes |
| FAB-003 | The V1 perspectives are Network, Artifacts, Decisions and Trace. A polished network view may follow qualification, but V1 must offer a working network with drill-down, not a placeholder (FAC-001) | Accepted | Yes |

## Inherited Binding Decisions

| ID | Decision | How it constrains Fabric |
|----|----------|--------------------------|
| FAC-006 | Observability is produced by execution; the UI can disconnect | Read-only over the journal; no model calls to explain state |
| FAC-014 | Separate app | Packaging and launch |
| FAC-004 | No cost accounting | Fabric shows effort (turns, attempts, time), never money |
| Memory: UI vs business separation | A typed command model first | Fabric UI calls the control API only |

## Open Design Questions

1. **Graph rendering.** Is an existing graph library enough for plan graphs and the network (e.g. VisJS, already in `External/`), or does the transit-map look need custom SVG layout? This affects build effort a lot. Decide at the mockup.
2. **Live updates.** Should Fabric poll the journal files, or have the executor push events over a local socket? Polling is simpler and survives executor restarts; pushing feels more alive.
3. **Artifact launch.** Launchable prototypes and mockups need a safe way to open (browser, or editor in a sandboxed config). How far does V1 go?

## Status

`Approved` (2026-12-05, user).
