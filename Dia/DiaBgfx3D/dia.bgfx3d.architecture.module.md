---
schema: dia.module.v1
module_id: dia.bgfx3d
name: DiaBgfx3D
owner_team: TBD
layer: domain/visual/core
status: active
maturity: dev

path: Dia/DiaBgfx3D
language: cpp
parent_module_id: dia.bgfx

summary: >
  Phase 2 3D rendering layer extending DiaBgfx::Canvas with Canvas3D, MaterialRegistry,
  and (when upstream modules ship) MeshRenderer, SkinnedMeshRenderer, ShadowRenderer,
  and MeshGpuCache. Canvas3D dispatches 3D passes before the inherited 2D passes;
  2D rendering (sprites, debug, UI, ImGui) works without modification from day one.

intent: >
  Add 3D mesh rendering on top of the Phase 1 bgfx canvas without modifying DiaBgfx.
  2D-only games link DiaBgfx only; games needing 3D link DiaBgfx3D which transitively
  pulls in the 3D producer chain (DiaMesh3D, DiaRig3D, DiaAnimation3D, DiaSkinning3D,
  DiaScene3D) as those modules are implemented.

responsibilities:
  - Provide Dia::Bgfx3D::Canvas3D extending Dia::Bgfx::Canvas
  - Dispatch 3D sub-renderer passes before inherited 2D passes in ProcessFrame(FrameData3D)
  - Provide Dia::Bgfx3D::MaterialRegistry — StringCRC to ShaderProgram + base colour mapping
  - Provide MeshRenderer (lit static meshes, up to 32 directional and 32 point lights), ShadowRenderer (shadow-map pass) and DebugGeometry3DRenderer
  - Provide MeshGpuCache — lazy vertex/index upload for registered meshes
  - Redirect scene views to offscreen render targets via SetSceneTarget (available as a building block for downstream post-processing)
  - Present the scene target onto the backbuffer (SceneTargetPresent, view 9, between the scene views and the 2D views); Canvas3D::SetPresentSceneTarget(false) opts out for games with their own post chain
  - Map named render layers (RenderPipeline, default shadow/opaque/decal/cutout/particles/translucent/post/debug3d/ui) to bgfx view ids and draw order; Canvas3D::GetRenderPipeline(); RenderPipeline::LoadFromFile/LoadFromString read a standalone <game>.renderpipeline.json (layers, sceneTarget, passes; all-or-nothing, bad file keeps the previous pipeline)
  - Run the enabled post passes (PostPassRunner, ping-pong targets, views 14-21) over the scene target before the present; RenderPipeline::BuildPostPlan is the pure step plan, SetPassEnabled/IsPassEnabled toggle passes at runtime; cooked programs: post/composite (scene colour x exposure; 1.0 = identity)
  - Pass parameters: the file declares `paramSets` and a pass's `params` must name one (undeclared fails the load). Plain structs (PostCompositeParams) carry the values; DiaBgfx3D has no DiaAttribute dependency, so the application binds its ParameterFile/AttributeSet through ParamBinding and pushes the struct with RenderPipeline::SetPassParams every frame (uploaded as uniform u_postParams, effective next frame, no reload)
  - Live reload: RenderPipelineReloader (DiaCore FileWatcher) re-runs the all-or-nothing LoadFromFile when the pipeline file changes; Canvas3D::WatchRenderPipelineFile starts it and SubmitScenePresent polls it; a bad edit keeps the previous pipeline and a reload recreates no GPU targets
  - Shared instance-data helper (InstanceBuffer) for hardware instancing, used by Instanced Sprites, Particles and Instanced Meshes: a pure CPU part (ValidateInstanceSubmit, IsValidInstanceStride, BuildInstanceDrawPlan: at most 2 draws per group, DrawCounters) plus a thin bgfx part (one static vertex buffer kept on a rejected replace, per-frame transient buffer via allocInstanceDataBuffer that logs once per frame and skips instead of asserting); cap kMaxInstances = 65536; stride fixed per buffer and a multiple of 16 (bgfx rule)
  - Heightfield mesh (HeightfieldMesh, Feature E task 1): chunked vertex grid for large heightfields. Pure CPU part (BuildHeightfieldChunkTable, HeightfieldChunkTable, BuildHeightfieldIndices: chunkVerts 2..255, spacing 1/vertsPerUnit, shared border rows, partial edge chunks, at most kMaxHeightfieldChunks = 1024, 16-bit indices) plus a thin bgfx part (ONE static float2 vertex buffer for the full chunk grid and ONE static 16-bit index buffer with up to four shape ranges; chunk origin passed per draw as a uniform). Axis convention: y-down world, NEGATIVE Z UP (height displaces along -Z); documented in HeightfieldMesh.h and pinned by TestHeightfieldMesh. Cull/Draw/displacement shader follow in later tasks
  - Heightfield displacement and draw (Feature E task 2): Shaders/3d/heightfield.sh (vertex include: R32F height texture read with texture2DLod at the vertex xy, z = -heightScale * h, normal by central differences) with the default flat-lit pair vs_heightfield.sc / fs_heightfield.sc; CPU twins DisplacedHeight / DisplacedPosition / DisplacedNormal and BuildHeightfieldUniforms; HeightfieldMesh::InitGpu (via Canvas3D::InitHeightfieldMesh), SetHeightSource, SetHeightScale, SetView (HeightfieldViewForPipeline = the opaque layer; the camera is Canvas3D's frame camera, uploaded every frame the render module takes the 3D path: Mesh3DFrameData::ShouldRender3D is true for a frame with mesh draws or a supplied camera, so heightfield/sprite-only frames need no dummy mesh draw; the app registers bgfx3d.heightfield_chunks_drawn and passes it to HeightfieldMesh::SetMetrics; profile scopes Heightfield.Cull/Draw/Skirt) and Draw (one submit per chunk id, chunk origin as a uniform; CheckHeightfieldDraw rejects null ids and out-of-range ids; HeightfieldMaterial is the heightfield's own material type, program == nullptr is the built-in flat-lit one).
  - Heightfield horizon skirt (Feature E task 3): optional flat frame [-skirtMargin, extent + skirtMargin]^2 minus the field rectangle (8 triangles, BuildHeightfieldSkirt / HeightfieldSkirtEnabled, wound like the chunks), built when HeightfieldParams.skirt is set with a positive skirtMargin (default 400). Drawn by Draw(..., drawSkirt) as ONE extra submit (LastSkirtDrawn; not counted in the chunk count) with the same program and material, in flat mode (u_heightFlat in heightfield.sh: skips the height texture, z = -SkirtHeight, up normal; vertices are world xy, extent clamp disabled). SetSkirtHeight (world units, default 0, e.g. sea level) is the base height; the skirt is deliberately NOT displaced by the texture's edge values. A fully culled field (count 0) still draws the skirt
  - Heightfield frustum culling (Feature E task 4): HeightfieldMesh::Cull(camera, heightScale, outChunkIds, count, maxNormalisedHeight = 1) and the pure CullChunks(table, viewProj, ...) write the ids of chunks whose AABB (chunk xy rect, z from -heightScale * maxNormalisedHeight to 0; heights assumed normalised to [0, 1]) intersects the frustum (Gribb-Hartmann planes from projection * view, GL clip volume, conservative: never drops a visible chunk). outChunkIds holds ChunkCount() entries; null output or an empty mesh gives count 0
  - Heightfield picking (Feature E task 8): RayHitHeightfield(HeightfieldRay{origin, dir}, heights, texW, texH, texelsPerUnit, heightScale, hit, maxDistance = 10000) marches the ray (clipped to the field box, one-texel steps) against z = -heightScale * HeightAt and refines the crossing by 24 bisections; false (hit untouched) for a miss, bad input, or an origin on/below the surface; a ray entering a side face below the surface hits at the field edge. Rays come from DiaCamera3D ViewportTransform3D::ScreenToWorldRay (no dependency)
  - Heightfield metrics (Feature E task 6): HeightfieldMesh::SetMetrics(chunksDrawn) injects a gauge for observability (AC 9). Cull and Draw have DIA_PROFILE_SCOPE profile scopes ("Heightfield.Cull" and "Heightfield.Draw"). Draw publishes the last chunk count to the gauge via PublishHeightfieldMetrics (pure CPU, unit tested). Gauge registration and injection follows the SpriteInstanceRenderer pattern: application registers bgfx3d.heightfield_chunks_drawn with MetricRegistry and calls SetMetrics with the gauge (optional for now)
  - Ambient particles (AmbientParticles, Particles feature tasks 1-7): CPU rain/snow/smoke with a kind table (kMaxKinds = 8, Configure(kindId, ParticleKindParams) with shape Streak/Flake/Puff), fixed-step sim, density-driven spawn, wind, IGroundQuery death. Draw (task 4): InitGpu(cookedShaderRoot, backendSubdir) loads 3d/vs_particle + fs_particle (one program, shape chosen by the u_particleShape uniform; cooked for dx11/dx12/vulkan by the pipeline's shader cook); Draw(ParticleDrawViews, Camera3D, time) builds BuildInstances (48-byte ParticleInstance, sim x,y,z mapped to render x,z,y; Streak axis = unit velocity, length = streakLength; Puff size/colour via ParticleSizeAt/ParticleColourAt) into a per-kind InstanceBuffer transient set and submits one instanced draw per kind with live particles (none for an empty kind). All three shapes are camera-facing quads (no point sprites). ParticleLayerState: depth test, no depth write, alpha blend. Look numbers (ink colour, ring width, soft edge, puff falloff, alpha, cullMargin) are the ParticleLook struct set with SetLook and sent as vec4 uniforms (BuildParticleUniforms). Frustum culling (task 5): ParticleFrustumFromViewProj(projection * view) gives six normalised planes, ParticleInFrustum tests a sphere (reach = size + streakLength + cullMargin) in render space; BuildInstances(kind, out, capacity, const ParticleFrustum*) skips and counts culled particles, Draw culls every kind (a fully culled kind gives zero instances and zero draws) and LastCulledCount() reports the total. SubmitInstances/EndFrame are the lower-level draw used by Draw and the golden-image tests. Observability (task 6, AC 12): gauges bgfx.particles_live (total live particles summed over all kinds), bgfx.particles_spawned_per_step (particles spawned in the last step, reset per Update), and bgfx.particles_spawn_truncated (cumulative candidates dropped by the spawnPerStep cap per kind, summed over kinds), registered by the application and injected with AmbientParticles::SetMetrics (published at the end of every Update via PublishAmbientParticlesMetrics, pure CPU, unit tested). Update has DIA_PROFILE_SCOPE profile scope (AmbientParticles.Update). Log channel BGFX: Configure logs once if kindId is out-of-range; SpawnStep logs once per kind if spawn is truncated by the spawnPerStep cap. Tweakable params (task 7, AC 14): every ParticleKindParams and ParticleLook field has a sidecar range and default; Configure/SetLook clamp any out-of-range values and log one warning per clamp; reconfiguring does not reset live particles. ParticleParamLimits.h declares constexpr range tables (kParticleKindRanges, kParticleLookRanges) with ClampParticleKindParams/ClampParticleLook helpers (NaN becomes the default, colour words never clamped); sidecars particle_kind.schema.json and particle_look.schema.json (format dia.value_schema, 23 and 9 entries respectively) ship with DiaBgfx3D for consumer binding via ParamBinding (DiaBgfx3D has no DiaAttribute dependency)
  - Instanced Sprites (SpriteInstanceRenderer): 48-byte SpriteInstance record (flag bits rigid/flipX/usePaletteTable/groundAligned (bit3)/directColour (bit4), plus tint), three layers (Cutout, Decal, Translucent) each with a static InstanceBuffer set (SetStaticInstances: rejects null+count or count > kMaxInstances with a warning, keeps the previous set; count 0 clears) and a per-frame dynamic set (SubmitDynamic: transient buffer, resubmit every frame, Draw ends the frame and drops it; a rejected or exhausted submit warns on channel BGFX and skips the dynamic draw, never asserts). Draw(SpriteDrawViews, Camera3D, SpriteAtlas, SpriteStyle, time, optional SwayParams) submits at most two instanced draws per layer (static then dynamic); SwayParams null = no sway and no gust cost in the shader. SpriteDrawViews come from MakeSpriteDrawViews(pipeline, w, h) (cutout/decal/translucent pipeline layers; a missing layer gets kSpriteViewSkip, warned once). SetGustTexture(idx, worldToUV) binds an optional gust texture sampled in the vertex shader at the instance foot; SetPaletteTable(entries of 3 RGBA8 words, max kMaxPaletteEntries = 256) uploads a 3x256 point-sampled table texture so palette-flag instances recolour with no instance upload (an index outside the table draws the ink colour, warned once). Cutout = depth test + write, no blend; Decal and Translucent = depth test, no write, alpha blend (decal reuses the translucent program); the caller passes the pipeline view ids (no Canvas3D dependency) and Canvas3D routes the layer views into the scene target (SceneTargetRouting::ApplyViews). SpriteAtlas (grid atlas from a PNG via stb_image or SpriteAtlas::CreateFromRgba8, CPU-generated full mip chain, linear: no sRGB, no premultiply) and the unit-tested CPU reference SpriteMath (billboard axes, sway, palette decode, lane pack/unpack) back the shaders (vs_sprite_instanced, fs_sprite_cutout, fs_sprite_translucent; cooked for dx11/dx12/vulkan; instance record read as three vec4 lanes; all look numbers arrive as vec4 uniforms; Varying.def.sc gotcha: no comment line directly above a varying declaration). Look numbers live in two sidecars under Data/ (SpriteStyle, SwayParams) with ranges enforced by SpriteStyleLimits.h (ClampSpriteStyle / ClampSwayParams; Draw clamps copies, NaN becomes the default, one warning per excursion, counted by StyleClampWarnings/SwayClampWarnings). An atlas index >= cols*rows draws nothing and warns once per layer. Observability (AC 13): gauges bgfx.sprites_drawn (instances drawn by the last Draw) and bgfx.sprite_draws (draw calls of the last Draw), registered by the application and injected with SpriteInstanceRenderer::SetMetrics (published after every Draw via PublishSpriteMetrics); profile scopes bgfx.sprites.cutout / bgfx.sprites.decal / bgfx.sprites.translucent per layer submit loop; log channel BGFX
  - Instanced Meshes (InstancedMeshRenderer, Feature G): 32-byte MeshInstance record (position, scale, rotation as quaternion, tint RGBA8, variant index) with per-mesh-id static and per-frame dynamic InstanceBuffer sets. Static set (SetStaticInstances: rejects null+count or count > kMaxInstances with a warning, keeps the previous set; count 0 clears) is kept as a CPU copy. Dynamic set (SubmitDynamic: transient buffer, resubmit every frame, Draw ends the frame and drops it; a rejected or exhausted submit warns on channel BGFX and skips the dynamic draw, never asserts). SetMeshBinding(meshId, materialId, layerId) binds each mesh to a material and pipeline layer (defaults: MaterialRegistry default, opaque layer); binding survives static set clear and outlives a cap-exceeded id rejection. At most kMaxInstancedMeshIds = 64 unique mesh ids, shared with their InstanceBuffers and bindings (a slot reused when count = 0 and binding is default). Draw(Camera3D, RenderPipeline, MeshPassLighting) submits at most two instanced draws per mesh (static then dynamic, one draw per submesh per set), uploads dirty static sets on demand. Per-draw state (lighting uniforms, shadow map, material uniforms and textures, render state with depth test + write) uses MeshRenderer::BindLighting / BindMaterial / MeshRenderState, so only the vertex program (vs_mesh_instanced, cooked for dx11/dx12/vulkan) differs from normal mesh draws. Tint resolution (ResolveUploadTint): variant 0 or no table uses instance tint; in-range variant uses per-channel round(table[variant] * tint / 255); out-of-range keeps tint and logs once per table (like sprites). Unknown mesh id or unready asset skips that mesh with one warning per id; unknown layer gets kMeshViewSkip (warned once). SetVariantColours(rgba8, count) replaces the colour table (max kMaxMeshVariants = 64); count 0 clears it, re-upload on next Draw when any set needs it. No bgfx types in public headers; no STL, no singletons. Observability (AC 8): gauges bgfx.mesh_instances_drawn (instances drawn by the last Draw) and bgfx.mesh_instance_draws (draw calls of the last Draw), registered by the application and injected with InstancedMeshRenderer::SetMetrics (published after every Draw via PublishMeshInstanceMetrics, pure CPU, unit tested; both 0 before GPU init or without dependencies). Profile scope bgfx.instanced_meshes; log channel BGFX. Canvas3D::InitInstancedMeshRenderer(renderer) inits dependencies and GPU resources (shader pair, fails with a log and false if canvas not initialised).
  - Forward frame submission events to scene targets for readback coordination
  - Publish observability metrics: render-target byte size (bgfx.rt_bytes), dynamic texture updates per frame (bgfx.dyn_tex_updates_per_frame), post passes per frame (bgfx.pipeline_passes), and CPU submit time of post-processing in ms (bgfx.post_ms, set via PostProcessStack::SetMetricMs)
  - Log channel: `BGFX`; profile scope per pass execution (bgfx.post_pass); observability codified in AC 8, AC 14 (Feature F, D)
  - (Pending) SkinnedMeshRenderer — added when DiaSkinning3D ships (the skinned vertex shader exists)

non_responsibilities:
  - 2D rendering — owned by DiaBgfx (inherited unchanged)
  - Window creation or input handling — owned by DiaSDL
  - Asset discovery or loading — owned by DiaAsset/DiaAssetRuntime
  - PBR shading, IBL, bloom, SSAO, colour grading — out of scope (RB-001, AD-001)
  - Beyond scene-composite post-processing — a single composite pass (tilt-shift, haze, sky, silhouettes, vignette) plus IPostPass is in scope (AD-001); PBR, IBL, bloom, SSAO, colour grading are out of scope

public_api:
  headers:
    - Dia/DiaBgfx3D/Canvas3D.h
    - Dia/DiaBgfx3D/Resources/MaterialRegistry.h
    - Dia/DiaBgfx3D/Resources/MeshGpuCache.h
    - Dia/DiaBgfx3D/SceneTargetRouting.h
    - Dia/DiaBgfx3D/SceneTargetPresent.h
    - Dia/DiaBgfx3D/RenderPipeline.h
    - Dia/DiaBgfx3D/PostPassRunner.h
    - Dia/DiaBgfx3D/PostProcessStack.h
    - Dia/DiaBgfx3D/RenderPipelineReloader.h
    - Dia/DiaBgfx3D/InstanceBuffer.h
    - Dia/DiaBgfx3D/MeshInstance.h
    - Dia/DiaBgfx3D/MeshInstanceMath.h
    - Dia/DiaBgfx3D/InstancedMeshRenderer.h
    - Dia/DiaBgfx3D/HeightfieldMesh.h
    - Dia/DiaBgfx3D/SpriteInstance.h
    - Dia/DiaBgfx3D/SpriteInstanceRenderer.h
    - Dia/DiaBgfx3D/SpriteAtlas.h
    - Dia/DiaBgfx3D/SpriteMath.h
    - Dia/DiaBgfx3D/SpriteStyleLimits.h
    - Dia/DiaBgfx3D/ParticleParamLimits.h
    - Dia/DiaBgfx3D/AmbientParticles.h
    - Shaders/3d/vs_mesh_instanced.sc
    - Shaders/3d/post/params.sh
    - Shaders/3d/post/tiltshift.sh
    - Shaders/3d/post/haze.sh
    - Shaders/3d/post/sky.sh
    - Shaders/3d/post/silhouette.sh
    - Shaders/3d/post/vignette.sh
  namespaces:
    - Dia::Bgfx3D
  entry_points:
    - Canvas3D
    - MaterialRegistry
    - MaterialDescriptor
    - MeshGpuCache
    - GpuMesh
    - SceneTargetRouting
    - SceneTargetPresent
    - RenderPipeline
    - PostPassRunner
    - PostProcessStack
    - IPostPass
    - CompositeParams
    - RenderPipelineReloader
    - InstanceBuffer
    - MeshInstance
    - MeshInstanceMath
    - InstancedMeshRenderer
    - HeightfieldMesh
    - InstanceDrawPlan
    - DrawCounters
    - SpriteInstance
    - SpriteLayer
    - SpriteInstanceRenderer
    - SpriteAtlas
    - SpriteAtlasDesc
    - SpriteStyle
    - SwayParams
    - SpriteDrawViews
    - SpriteFieldRange
    - ParticleFieldRange
    - AmbientParticles
    - ParticleKindParams
    - ParticleInstance
    - ParticleLook
    - ParticleFrustum
    - ParticleDrawViews
    - PostCompositeParams
    - PostPlan
    - BuildScenePresentViewRemap

dependencies:
  required:
    - dia.bgfx
    - dia.graphics.frame
    - dia.core.crc
    - dia.maths.vector
    - dia.mesh3d
    - dia.observation
    - dia.core.containers.arrays
    - dia.core.json
    - dia.core.filepath
    - dia.graphics.misc
    - dia.graphics3d
    - dia.maths.matrix
  forbidden: []
---
