---
schema: dia.module.v1
module_id: cow.debugsections
name: CowDebugSectionsModule
path: Cluiche/CoW/Modules/DebugSections
parent_module_id: cow.root
layer: cow
status: active
maturity: alpha
version: "1.0"
dependencies:
  required:
    - dia.core
    - dia.application
    - dia.api
    - dia.observation
    - dia.celllayers
    - dia.debug.visualdebugger
  forbidden: []
public_api:
  headers:
    - DebugSections/CowDebugSectionsModule.h
    - DebugSections/CowDebugSectionSet.h
    - DebugSections/CowToolRefResolver.h
    - DebugSections/ClockSection.h
    - DebugSections/WorldSection.h
    - DebugSections/HealthSection.h
    - DebugSections/WorldGenTimingContributor.h
    - DebugSections/ViewerSection.h
  namespaces:
    - CoW::
    - CoW::DebugSections::
  entry_points:
    - CowDebugSectionsModule (DIA_MODULE, SimPU)
responsibilities:
  - CowDebugSectionsModule: registers CoW's shared debug panel sections in VisualDebuggerModule's DebugSectionRegistry at DoStart and unregisters them at DoStop; a section is registered only when its owner module is present in the stage
  - CowDebugSectionSet: plain, unit-testable owner of the ISection objects (Owners struct, one line per section in AddSections)
  - CowToolRefResolver: IToolRefResolver for tool descriptors (kCommand via CommandRegistry, kMetric via MetricRegistry, kLayer via the CellLayerRegistry service stream, kParam via an optional provider); one warning per dead ref
  - ClockSection (`clock`): date/day/week/season/year/paused/speed/mode rows; commands pause, speed, step (day via GameSpeedControllerModule::RequestManualAdvance, week/season/year queue N days), mode
  - WorldSection (`world`): read-only bundle id/size/hash/parts/detail rows from HexWorldAssetBundleModule; cells and launch rows have no source and stay empty
  - HealthSection (`health`): world-step ms, budget (null until a per-size budget exists), health state, plus rows other systems contribute through DebugSectionRegistry::Contribute
  - WorldGenTimingContributor: first health contributor, per-stage S-1 timings; started after registration, updated each sim frame, stopped before sections are unregistered
  - ViewerSection (`viewer`): writes only {"source": "<CellLayerViewerDomain id>"}; the page renders the domain's own state (sent once). Registered only while a runtime source is set via CowDebugSectionsModule::SetViewerDomain (WorldGenTestbedModule sets it after its view host is built and nulls it before teardown)
non_responsibilities:
  - The section registry, snapshot packing and panel routing (VisualDebuggerModule, Dia)
  - Section content owned by other systems: each owner is read through ModuleRef on the same PU
---
# CowDebugSectionsModule

CoW module on the Sim PU. Spec: @docs/specs/applications/cow/systems/cowtestbedhost/cow-shared-debug-sections.md.

Adding a section: implement `ISection`, add the owner pointer to `CowDebugSectionSet::Owners`, one `if (owners.x) Add(...)` line in `AddSections`, and the matching `ModuleRef` + one line in `CowDebugSectionsModule::BuildOwners`. Teardown is generic.

Param refs: no Sim-reachable index of bound sidecars exists (each system keeps its own `ParameterFile`), so `kParam` is unresolved until a provider is set with `CowToolRefResolver::SetParamProvider`.
