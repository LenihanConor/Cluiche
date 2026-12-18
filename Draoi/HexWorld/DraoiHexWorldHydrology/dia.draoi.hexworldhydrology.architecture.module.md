---
schema: dia.module.v1
module_id: draoi.hexworldhydrology
name: DraoiHexWorldHydrology
path: Draoi/HexWorld/DraoiHexWorldHydrology
parent_module_id: draoi.root
layer: draoi
status: active
maturity: alpha
version: "1.0"
dependencies:
  required:
    - draoi.hexworld
    - draoi.hexworldterrain
    - draoi.hexworldweather
    - dia.core
    - dia.maths
    - dia.attribute
    - dia.parallelexecutor
    - dia.geometry2d
    - dia.pathfinding
    - dia.observation
  forbidden: []
public_api:
  headers:
    - DraoiHexWorldHydrology/DraoiHexWorldHydrology.h
  namespaces:
    - Draoi::HexWorld::Hydrology::
  entry_points: []
responsibilities:
  - Pure hydrology simulation for a hex world: data and parameter types, water routing, basin lakes, floods, ice, glaciers
non_responsibilities:
  - Modules, bus, save participants, debug domains, SimPU or step-chain wiring (application)
  - Game content such as the parameter sidecar and baseline data (stays in the application)
---
# DraoiHexWorldHydrology

Draoi package for the DraoiHexWorldHydrology simulation. Static library, depends on Dia and DraoiHexWorld. Built under @docs/specs/applications/cow/systems/draoihexworldhydrology/draoihexworldhydrology.md (Draoi layer amendment); Feature 1 plan: @docs/specs/applications/cow/systems/draoihexworldhydrology/hydrology-data.plan.md.
