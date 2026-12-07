---
schema: dia.module.v1
module_id: draoi.hexworldassetbundle
name: DraoiHexWorldAssetBundle
path: Draoi/DraoiHexWorldAssetBundle
parent_module_id: draoi.root
layer: draoi
status: active
maturity: alpha
version: "1.0"
dependencies:
  required:
    - dia.core
    - dia.attribute
  forbidden: []
public_api:
  headers:
    - DraoiHexWorldAssetBundle/IWorldAssetParticipant.h
    - DraoiHexWorldAssetBundle/ParticipantRegistry.h
    - DraoiHexWorldAssetBundle/WorldBundleSpec.h
    - DraoiHexWorldAssetBundle/BundleResolver.h
  namespaces:
    - Draoi::HexWorld::AssetBundle::
  entry_points: []
responsibilities:
  - IWorldAssetParticipant interface and participant registry
  - BundleResolver and CheckBundle predicates
  - BundleDescription data model
  - WorldContentHash computation
non_responsibilities:
  - Module classes, DIA_MODULE, processing-unit affinity
  - Asset file paths or I/O
  - CoW participant names or game-specific logic
---
# DraoiHexWorldAssetBundle

Draoi package: plain static library, depends on Dia (DiaCore and DiaAttribute) only. Specified in @docs/specs/applications/cow/systems/draoihexworldassetbundle/draoihexworldassetbundle.md.
