---
schema: dia.module.v1
module_id: draoi.hexworldassetbundle
name: DraoiHexWorldAssetBundle
path: Draoi/HexWorld/DraoiHexWorldAssetBundle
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
    - DraoiHexWorldAssetBundle/WorldContentHash.h
    - DraoiHexWorldAssetBundle/BundleResolver.h
    - DraoiHexWorldAssetBundle/CheckBundle.h
    - DraoiHexWorldAssetBundle/BundleHandOut.h
    - DraoiHexWorldAssetBundle/BundleDescription.h
    - DraoiHexWorldAssetBundle/Testing/FakeParticipant.h
    - DraoiHexWorldAssetBundle/Testing/FakeBundleFileSource.h
    - DraoiHexWorldAssetBundle/Testing/ParticipantContractTests.h
  namespaces:
    - Draoi::HexWorld::AssetBundle::
  entry_points: []
responsibilities:
  - IWorldAssetParticipant interface (apply, capture, ready state)
  - ParticipantRegistry (register and find participants by kind)
  - WorldBundleSpec data model (terrain, weather, ecology, hydro spec)
  - WorldContentHash FNV-1a hash of JSON spec
  - BundleResolver (parse and validate .cowworld text)
  - CheckBundle validation predicates (file existence, terrain type)
  - BundleHandOutPlan (partition spec parts to participants)
  - BundleDescription (read-only struct: per-part status, stale flag and reason, override rows of key, default, override, clamped/dropped/stale; filled from a prepared bundle plus caller data, never opens a path) and a fixed-row-count pagination helper sized under the ~15 KB sim-hosted reply cap
  - Testing doubles (FakeParticipant, FakeBundleFileSource)
  - ParticipantContractTests.h (shared GoogleTest contract fixture every participant adapter passes with its own factory; header-only)
non_responsibilities:
  - Module classes, DIA_MODULE, processing-unit affinity
  - Asset file paths or I/O
  - CoW participant names or game-specific logic
---
# DraoiHexWorldAssetBundle

Draoi package: plain static library, depends on Dia (DiaCore and DiaAttribute) only. Specified in @docs/specs/applications/cow/systems/draoihexworldassetbundle/draoihexworldassetbundle.md.
