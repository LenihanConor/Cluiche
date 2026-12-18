---
schema: dia.module.v1
module_id: draoi.hexworldsimrunner
name: DraoiHexWorldSimRunner
path: Draoi/HexWorld/DraoiHexWorldSimRunner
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
    - dia.geometry2d
    - dia.parallelexecutor
    - dia.observation
  forbidden: []
public_api:
  headers:
    - DraoiHexWorldSimRunner/DraoiHexWorldSimRunner.h
  namespaces:
    - Draoi::HexWorld::SimRunner::
  entry_points: []
responsibilities:
  - Generic check kit and sim runner for hex-world sims (scheduler-agnostic, state in, state out)
non_responsibilities:
  - Game content, check thresholds and baselines (application)
  - Bake, stages, modules, bus, SimPU or step-chain wiring (application)
---
# DraoiHexWorldSimRunner

Draoi package: plain static library, depends on Dia (DiaCore, DiaParallelExecutor, DiaObservation), DraoiHexWorld, DraoiHexWorldTerrain (for prechecks reading `WorldStructure` and `TerrainFlag` over terrain cell data), and DraoiHexWorldWeather (the weather adapter, `Adapters/Weather/`; never DraoiHexWorldAssetBundle or anything under `Cluiche/`). Specified in @docs/specs/applications/draoi/systems/draoihexworldsimrunner/draoihexworldsimrunner.md.
