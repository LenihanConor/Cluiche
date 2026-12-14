---
schema: dia.module.v1
module_id: dia.core.debugdomain
name: DiaCore.DebugDomain
owner_team: TBD
layer: foundation/core
status: active
maturity: dev

path: Dia/DiaCore/DebugDomain
language: cpp
parent_module_id: dia.core

summary: >
  Debug-domain contract: IDebugDomain (the interface every visual-debugger domain implements)
  and DebugGroupAccents (canonical accent colours). Moved down from DiaVisualDebugger/Domain
  on 2026-12-14 so runtime modules (DiaCellHistory, DiaCellLayers, DiaMessageBus) can expose a
  debug domain without depending on the tools tier. Depends only on DiaCore; IVisualDebugger
  is forward-declared. Namespace stays Dia::VisualDebugger.

dependent_modules:
  - dia.core.crc
  - dia.core.json

public_api:
  headers:
    - Dia/DiaCore/DebugDomain/IDebugDomain.h
    - Dia/DiaCore/DebugDomain/DebugGroupAccents.h
  namespaces:
    - Dia::VisualDebugger
  entry_points:
    - IDebugDomain
    - DebugGroupAccents

responsibilities:
  - The IDebugDomain interface (identity, accent colour, panel JSON, drawer registration hooks)
  - DebugGroupAccents RGBA constants (DIA_DEBUG only)

non_responsibilities:
  - Domain registry, sections, layer manager, drawers (DiaVisualDebugger)

dependencies:
  required:
    - dia.core
    - dia.core.crc
    - dia.core.json
---

# DiaCore.DebugDomain

Contract headers for visual-debugger domains. Implementations live with the system they debug
(or in a `4.1-<Domain>` visual-debugger module); the registry and UI stay in DiaVisualDebugger.
