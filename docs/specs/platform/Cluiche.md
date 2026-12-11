# Platform Spec: Cluiche

## Overview

**Cluiche** (Irish for "game") is a game development platform that provides a complete ecosystem for building, testing, and shipping games on Windows. The platform is built around the **Dia engine** (a modular C++ game engine framework) and supports multiple applications including games, tools, and test suites. The architecture enables developers to build games on a solid engine foundation with component-based design, multi-threaded execution, and strong separation of concerns.

## Applications

| Application | Description | Spec | Status |
|-------------|-------------|------|--------|
| Dia | The game engine (DiaCore, DiaMaths, DiaGraphics, etc.) - shared engine code organized as an application for spec purposes | [dia.md](../applications/dia/dia.md) | Active |
| Draoi | Layer between Dia and the applications: reusable, content-free gameplay libraries (world generation, world sims, game speed). Organised as an application for spec purposes; libraries only, no executable. Nothing built yet | [draoi.md](../applications/draoi/draoi.md) | Draft |
| CluicheTest | Demo game and engine testbed that showcases Dia engine capabilities | [cluichetest.md](../applications/cluichetest/cluichetest.md) | Active |
| CluicheEditor | Plugin-based editor application for building and debugging Cluiche games, built on DiaEditor framework | [cluicheeditor.md](../applications/cluicheeditor/cluicheeditor.md) | Draft |
| CluicheEditorFactory | Production system for new CluicheEditor plug-ins: a deterministic Python executor running budget-capped headless Claude activities, real-editor verification, and the separate Fabric observability app | [cluicheeditorfactory.md](../applications/cluicheeditorfactory/cluicheeditorfactory.md) | Approved |
| GoogleTests | Unit testing suite for validating Dia engine modules with intelligent dirty test tracking | [googletests.md](../applications/googletests/googletests.md) | Active |
| CoW | Crucible of Wings - game built on Dia and CluicheGameBaseline; develops on a dedicated `cow` branch with a permission guardrail requiring explicit approval for any edit to Dia, CluicheGameBaseline, CluicheTest, or CluicheEditor | [cow.md](../applications/cow/cow.md) | Draft |

## Shared Codebase

The **Dia application** serves as the shared engine code for all other applications on the platform. While organized as an "application" in the spec hierarchy, Dia is functionally the shared game engine infrastructure that other applications consume.

### Layers

The platform has three code layers. Dependencies point down only:

```
Applications   CoW, CluicheTest, CluicheEditor, future games
     ↓
Draoi          game-agnostic, content-free gameplay libraries
     ↓
Dia            the engine
```

- **Dia** holds reusable engine capability and is fully agnostic: no gameplay or game-world vocabulary.
- **Draoi** holds reusable gameplay libraries that carry no one game's content. It is scoped by role, not genre; genre kits are separate opt-in packages. A package is admitted only with two consumers or a credible second one.
- **Applications** hold one game's content, the module wiring for every library they use (processing-unit affinity, bus, save, debug domains), and the execution order of its simulations.

Guidance (not binding): Draoi offers hooks and registries while games supply the data (species tables, parameter files, site guarantees); package names say what they hang off (`DraoiHexWorldWeather`). See @docs/specs/applications/draoi/draoi.md.

### Dia Engine Modules

The Dia engine is a modular C++ framework organized into subsystems:

**Core Infrastructure:**
- **DiaCore** - Foundation library (containers, type system, serialization, memory management, CRC hashing)
- **DiaMaths** - Math library (vectors, matrices, shapes for 2D/3D)
- **DiaApplicationFlow** - Application framework (ProcessingUnit/Phase/Module architecture)

**Rendering & Graphics:**
- **DiaGraphics** - Graphics abstraction layer (ICanvas, Frame)
- **DiaWindow** - Window management
- **DiaSDL** - SDL3 window and input backend
- **DiaBgfx / DiaBgfx3D** - bgfx 2D and 3D renderer

**Input & UI:**
- **DiaInput** - Input handling (keyboard, mouse, events)
- **DiaUI** - UI system abstraction

**Tools & Build Systems:**
- **DiaAPI** - Plugin-based CLI framework for build operations and asset pipelines

**Other Subsystems:**
- **DiaPhysics** - Physics simulation (planned)
- **DiaAI** - AI systems (planned)
- **DiaIO** - File I/O utilities

**Module System:**
- Each module documented with `dia.*.architecture.module.md` YAML frontmatter
- Module dependency graph maintained via `Tools/dia_modules.py`
- 56+ architecture module files defining public APIs, responsibilities, and dependencies

See @docs/specs/applications/dia/dia.md for full Dia engine specification.

### Shared Infrastructure

- **Component System**: IComponent, IComponentObject, IComponentFactory, ComponentFactoryRegistry
- **Factory Patterns**: DynamicComponentFactory (heap), StaticPooledComponentFactory (pools)
- **Threading Model**: Multi-threaded ProcessingUnits (Main/Render/Sim threads)
- **Type System**: Runtime type reflection and serialization
- **String IDs**: Compile-time CRC hashing via StringCRC for efficient comparisons
- **Build System**: Visual Studio MSBuild, x64 only; Application projects output to `Cluiche/bin/<ProjectName>/<Config>/<Platform>/`, libraries to `Cluiche/bin/sharedlibs/<Config>/<Platform>/`, intermediates to `Cluiche/bin/intermediate/<ProjectName>/<Config>/<Platform>/`; all paths owned by `Directory.Build.props` at repo root — no per-project overrides permitted

### Shared Design Patterns

- **Singleton**: `Dia::Core::Singleton<T>`
- **Observer**: `Observer` / `ObserverSubject`
- **Factory**: Component factory registry pattern
- **State Machine**: Phase transition system in DiaApplicationFlow
- **Component-Based Architecture**: Composition over inheritance

## Architecture Principles

1. **Modular Design**: Clear separation of concerns through Dia modules with defined dependencies and public APIs
2. **Component-Based Architecture**: Game entities built from composable components rather than deep inheritance hierarchies
3. **Multi-Threaded Execution**: ProcessingUnits can run on separate threads with explicit phase scheduling and synchronization
4. **Type Safety**: Compile-time type checking with runtime reflection support via the Type system
5. **Performance First**: Custom containers, object pooling, compile-time CRC hashing, and zero-cost abstractions where possible
6. **Documentation-Driven**: Every module has architecture documentation; specs drive new feature development

## Non-Functional Requirements

| Concern | Requirement |
|---------|-------------|
| Performance | 60 FPS minimum for typical game scenes; frame time budgets enforced |
| Thread Safety | All shared state protected by mutexes; QueuePhaseTransition() is thread-safe |
| Memory Management | Object pooling for frequently allocated types; no raw new/delete in game code |
| Maintainability | Module dependencies acyclic and validated; public APIs clearly documented |
| Testability | Unit tests via Google Test; subsystems mockable via interfaces |
| Platform Support | Windows 10+ (x64 only) |

## Conventions

Coding standards, naming conventions, and git workflow defined in:
- Tech standards: @.claude/steering/tech.md
- Codebase structure: @.claude/steering/structure.md

## Change Policy

Changes to shared Dia modules follow this process:

1. **Proposal**: Create feature spec using `/spec-feature` in relevant system
2. **Review**: AI review questions must be answered; binding decisions checked
3. **Implementation**: Changes implemented per approved spec
4. **Testing**: Unit tests required for all API changes
5. **Documentation**: Update module architecture files and API docs
6. **Breaking Changes**: Require PD- decision approval; impact analysis on all applications
7. **Communication**: Breaking changes documented in changelog before merge

Module dependency changes validated via `python Tools/dia_modules.py --validate`.

## Decisions

<!-- Architectural and design decisions that apply to ALL applications on this platform.
     Binding decisions cascade down and must be respected by every app, system, and feature.
     AI: When reviewing child specs, check every Binding=Yes decision is honoured. -->

| ID | Decision | Rationale | Scope | Status | Binding |
|----|----------|-----------|-------|--------|---------|
| PD-001 | Use StringCRC for all entity/component IDs | Compile-time hashing provides zero-cost string comparison; prevents typos | Platform-wide | Accepted | Yes |
| PD-002 | ProcessingUnit/Phase/Module architecture for app structure | Enables multi-threaded execution with explicit scheduling; clear lifecycle management | Platform-wide | Accepted | Yes |
| PD-003 | Component-based entities (IComponent/IComponentObject) | Composition over inheritance; enables flexible runtime entity construction | Platform-wide | Superseded by diaentitytemplate | Yes |
| PD-004 | No STL containers in public APIs | Dia containers (DynamicArrayC, HashTable, LinkList) ensure consistent memory management and integration with engine | Platform-wide | Accepted | Yes |
| PD-005 | x64 is the only supported build target | 32-bit Win32 configurations were removed; x64 is the sole platform for all projects | Platform-wide | Accepted | Yes |
| PD-006 | Visual Studio project files are source of truth | MSBuild used for all builds; manual project file maintenance required; `Directory.Build.props` at repo root is the authority for shared build settings above the per-project level | Platform-wide | Accepted | Yes |
| PD-007 | C++20 is the required language standard | All projects must compile under `/std:c++20`; enables concepts, std::span, constexpr improvements, and enforces stricter name lookup that catches latent bugs | Platform-wide | Accepted | Yes |
| PD-008 | `Directory.Build.props` owns OutDir, IntDir, PlatformToolset, WindowsTargetPlatformVersion, and LanguageStandard | Centralises all build output paths and toolchain settings; prevents scatter across per-project files; `Application` projects automatically get `bin/<ProjectName>/<Config>/<Platform>/`, all other types get `bin/sharedlibs/<Config>/<Platform>/` via a `$(ConfigurationType)` conditional — no `.vcxproj` may override these properties | Platform-wide | Accepted | Yes |
| PD-009 | All generated non-binary output lives under `Cluiche/out/<AppName>/` | Keeps the repo root clean; parallel to `Cluiche/bin/` for binaries; each application owns its subdirectory; fully gitignored | Platform-wide | Accepted | Yes |
| PD-010 | `.diagame` is the project root file; `.diastage` declares stage metadata; typed imports route loading | Every application's entry point is a `.diagame` file containing `name`, `version`, typed `imports` (`manifest` or `stage`), and `config`. Stages are `.diastage` files (name + manifest path). Systems that need project discovery (editor, pipeline, CLI) resolve from `.diagame` — never couple directly to `.diaapp` paths. Runtime loaders find the root manifest via the first `manifest`-type import; stage data is metadata for tooling, not construction instructions for the runtime loader. A `.diastage` may also carry launch parameters (named presets: per-module config overrides that are applied at stage entry through the opt-in `Module::OnStageLaunch` hook). Launch parameters never change which modules are built (amended 2026-11-18, Stage Catalogue SC-007). | Platform-wide | Accepted | Yes |
| PD-011 | Layer dependencies point down only: Application → Draoi → Dia | Keeps the engine free of gameplay and gameplay libraries free of any one game; Draoi never includes an application and Dia never includes Draoi (decided 2026-11-20) | Platform-wide | Accepted | Yes |
| PD-012 | Draoi packages are plain libraries with no modules | Wiring (processing-unit affinity, bus, save, debug domains) is where games differ, so it always stays in the application, as with Dia; libraries stay testable without a processing unit (decided 2026-11-20) | Draoi and all applications | Accepted | Yes |
| PD-013 | Draoi simulations are scheduler-agnostic | A sim is state in, state out, safe to run off-thread, and knows nothing of any step chain; execution ordering is the application's decision, so another game can run the same sim on a different loop (decided 2026-11-20) | Draoi and all applications | Accepted | Yes |
| PD-014 | Dia contains no gameplay or game-world vocabulary | Dia stays 100% agnostic; a mechanism with a world-flavoured name (e.g. `IWorldStepStage`) is renamed generically before it moves to Dia. New Dia headers still require sign-off under the escalation rule (decided 2026-11-20) | Dia | Accepted | Yes |
| PD-015 | Three tool tiers and no in-game editor. **CluicheEditor** authors content offline and may run simulations on it (in-process through the same runner code the game and tests use); it is the only tool that writes content to the source tree. **CluicheInspector** is the live debugger connected through DiaDebugServer: it shows game state over time and may trigger the game's shared commands, but never writes content files. **In-game debug** is visualisation (`IDebugDomain` overlays) plus a debug menu whose changes are ephemeral. Every action in the debug menu is a shared command (DiaAPI or sim-hosted), so the Inspector can trigger it and both show the result; `IDebugDomain::OnCommand` is only for view-local toggles. Testbeds are stages with debug tools: they load content and run it, they do not author it. In-game debug cards show and tweak the running game only: a card belongs to the system it shows and works in any stage that runs that system, including the game. Content (world, packs, scenario, module set) is chosen at launch, history and graphs live in the Inspector, and saving lives in the Editor (amended 2026-12-04). Shared session state (world, launch, clock, health, the cell viewer) is a registered section drawn once by the host; cards declare which sections they use and a duplicate registration is rejected. Each system describes its tools once as data (layers, overlays, parameters with ranges, tagged commands, metrics, cell-detail rows) and every tier renders that description. The Inspector's sources are Live or Session; anything not live (a saved session, an Editor run, a `SLOW_` test) writes a session folder (amended 2026-12-04, audit). Test verdicts run as GoogleTests over fixed (baked) inputs, not in in-game panels. Which systems a world has is decided by the application's module wiring, not by content files | One authoring path, one action surface and reproducible tests; in-game authoring had mixed tuning, saving and judging in every testbed card (research: @docs/research/tool_tiers_hexworld_worldsim/summary.md; decided 2026-12-04) | Platform-wide | Accepted | Yes |

**Status values:** `Proposed` · `Accepted` · `Rejected` · `Superseded`  
**Binding:** `Yes` = enforced constraint on all children · `No` = guidance only

## AI Review Questions

| # | Section | Question | Answer |
|---|---------|----------|--------|
| 1 | Applications | Should DummyStage and UnitTestLevel be documented as separate applications or as part of Cluiche? | Part of Cluiche - they are test levels within the main application |
| 2 | Shared Infrastructure | Are there specific performance budgets for frame times on different threads? | Main thread: <16ms, Render thread: <16ms, Sim thread: variable (design to be specified per-application) |
| 3 | Decisions | Should deprecated code in `Dia/DiaCore/Deprecated/` be covered by binding decisions? | No - deprecated code is not compiled and should not be referenced by any new work |
| 4 | Change Policy | What is the process for emergency hotfixes that bypass the spec workflow? | TBD - needs definition for production releases |
