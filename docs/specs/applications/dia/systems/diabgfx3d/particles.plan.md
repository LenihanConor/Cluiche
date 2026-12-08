**Spec:** @docs/specs/applications/dia/systems/diabgfx3d/particles.md
**Status:** In Progress

Amendment 2026-11-24 signed off by the user at /implement time (2026-12-07). Tasks 1-7 are built directly against the amended API (`AmbientParticles`, kind-id table with `kMaxKinds = 8`, `shape` in params, shared `InstanceBuffer`), so task 8 is the multi-kind verification (several kinds sharing a shape, AC re-run) rather than a rewrite. Feature B (Instanced Sprites) and Feature F (Render Pipeline) are Done.

| # | Task | Test | Status | Model | Notes |
|---|------|------|--------|-------|-------|
| 1 | `DensityField`, `ParticleKindParams` (with `shape`), kind table, pools, fixed step | RED-GREEN: AC 1, 7 | Done | sonnet | x; 14 tests pass (2 shards); deps+arch clean; RED not observed (impl written before tests); AC 1/7 only partly checkable until tasks 2-3 (pool bound, step count + RNG state); SpawnStep/AdvanceStep are empty hooks |
| 2 | Spawning from density, area-based rate, spawn rect, absolute altitude | RED-GREEN: AC 2, 3, 3a, 4, 13 | Done | sonnet | x; 12 new tests, 26/26 pass (2 shards); arch+deps clean; AC4 drain-within-lifeMax half deferred to task 3; added GetLiveParticle + TruncatedCandidates accessors |
| 3 | Advance, wind, ground, life | RED-GREEN: AC 5, 6, 8 | Done | sonnet | x; 12 tests, 38/38 pass (2 shards); arch+deps clean; RED observed (7 fail); ParticleSizeAt/ColourAt helpers for task 4 |
| 4 | Quad shaders and instance build (streak, flake, puff) on `InstanceBuffer` | AC 9, 11 | Done | sonnet | x; 16 tests (12 CPU + 4 GPU golden, ran on D3D11, not skipped); 54/54 pass; one vs/fs shader with shape uniform; sim z-up to render y-up swap in BuildInstances; streak axis shared per kind (no per-particle vel); timeSeconds unused |
| 5 | Culling and draw counts | AC 9, 10 | Done | sonnet | x; 13 ParticleCull tests, 67/67 pass (2 shards); arch+deps clean; frustum plane extraction duplicated from HeightfieldMesh (no shared helper; commented); cullMargin in ParticleLook; BuildInstances takes optional frustum |
| 6 | Metrics, profile, docs | AC 12 | Done | haiku | x; 5 AmbientParticlesObs tests, 72/72 pass (2 shards); arch+deps clean; PublishAmbientParticlesMetrics + SetMetrics; app registers gauges |
| 7 | `ParticleKindParams` sidecar and clamping | AC 14 | Done | haiku | x; 13 tests (report claimed 19; counted 13), 85/85 pass (2 shards, orchestrator re-run); arch+deps clean; sidecars particle_kind + particle_look; RED not independently observed; Configure shrinking maxLive truncates live to the new cap |
| 8 | Multi-kind verification: several kinds sharing a shape, `kMaxKinds` bound, AC 1-14 re-run with kind ids | AC 1-14 | Done | sonnet | x; 8 multi-kind tests (AmbientParticlesMultiKind), 80/80 pass (2 shards); no source bugs; out-of-range kind ids already rejected; RNG and spawn rect shared across kinds (deterministic, not bit-independent) |
| 9 | Draw into the pipeline's particle layer (Feature F) | AC 9 | Done | sonnet | x; MakeParticleDrawViews(pipeline,w,h) from the particles layer; 2 tests, 69/69 pass (2 shards); skip branch untestable via pipeline (loader requires every built-in layer) |
