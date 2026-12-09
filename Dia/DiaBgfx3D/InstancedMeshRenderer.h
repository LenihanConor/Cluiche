////////////////////////////////////////////////////////////////////////////////
// Filename: InstancedMeshRenderer.h
//
// Instanced Meshes (Feature G). Static sets per mesh id, kept as a CPU copy as submitted
// (SetStaticInstances validates with ValidateInstanceSubmit; a rejected call logs on channel BGFX
// and keeps the previous set). Draw uploads each set to its InstanceBuffer (stride 32) when it
// changed and submits one instanced draw per mesh id (the dynamic set arrives in a later task).
//
// Bindings: SetMeshBinding gives a mesh id its material and pipeline layer (defaults: the
// MaterialRegistry default and the `opaque` layer). A binding lives in the same per-mesh-id slot as
// the static set; a slot is kept (count 0) when its set is cleared, so a non-default binding and the
// buffer survive. The kMaxInstancedMeshIds cap counts slots; an empty slot with the default binding
// is reused by the next new id (clearing frees a slot).
//
// Variant table: caller-set RGBA8 colour overrides indexed by MeshInstance::variant. Variant 0 is
// the base material; an out-of-range variant also means "use base" (logged once per table).
// Upload rule (ResolveUploadTint): for an instance with 0 < variant < table count the uploaded tint
// word is the table colour multiplied per channel by the instance tint, each channel
// round(a * b / 255); otherwise the uploaded tint is the instance tint. The shader multiplies vertex
// colour by the uploaded tint. The resolution is done on a scratch copy, so the caller's data and
// the stored CPU copy stay as submitted.
//
// GPU path: InitGpu loads the cooked pair 3d/vs_mesh_instanced + 3d/fs_mesh. Per-draw state (lighting
// uniforms, shadow map, material uniforms and textures, render state with depth test + write) goes
// through MeshRenderer::BindLighting / BindMaterial / MeshRenderState, the same code a normal mesh
// draw uses, so only the vertex program differs. The material supplies uniforms and textures; the
// instanced program (and so its fragment shader) is the one loaded here, whatever program the
// material names. Meshes with several submeshes submit one bgfx draw per submesh and set; the
// counters count one draw per mesh set (AC 2), v1 meshes being single-submesh.
// Shadow casting is off (the map has no mesh casters yet) and not implemented.
//
// Layer: a mesh draws into the pipeline view of its layer. An unknown layer is skipped with one
// warning per layer id (MeshViewForLayer / kMeshViewSkip, like the sprite renderer).
//
// No bgfx types (RB-006); no STL (PD-004); no singletons. Construction is bgfx-free.
////////////////////////////////////////////////////////////////////////////////
#pragma once

#include "DiaBgfx3D/InstanceBuffer.h"
#include "DiaBgfx3D/MeshInstance.h"
#include <DiaCore/CRC/StringCRC.h>
#include <cstdint>

namespace Dia { namespace Graphics3D { struct Camera3D; } }
namespace Dia { namespace Mesh3D { class Mesh3DAssetHandler; } }
namespace Dia { namespace Bgfx { class ShaderProgram; } }
namespace Dia { namespace Observation { namespace Metric { class Gauge; } } }

namespace Dia
{
    namespace Bgfx3D
    {
        class RenderPipeline;
        class MeshGpuCache;
        class MaterialRegistry;
        class MeshRenderer;
        struct MeshPassLighting;

        constexpr uint32_t kMaxInstancedMeshIds = 64;
        constexpr uint32_t kMaxMeshVariants = 64;

        // False (use the base material) when variant == 0 or variant >= tableCount (or the table
        // is null/empty); true with the override colour in outRgba8 otherwise.
        bool ResolveVariantColour(const uint32_t* table, uint32_t tableCount, uint16_t variant, uint32_t& outRgba8);

        // The tint word uploaded for an instance (rule in the file header). Variant 0 or no table:
        // tint. In range: per-channel round(a*b/255) of the table colour and tint. Out of range
        // (variant != 0 and variant >= tableCount): tint, and *outVariantOutOfRange (if given) is set
        // true; it is never cleared here.
        uint32_t ResolveUploadTint(uint32_t tint, uint16_t variant, const uint32_t* table, uint32_t tableCount,
                                   bool* outVariantOutOfRange = nullptr);

        // View id meaning "no such layer": Draw skips that mesh (warns once per layer id).
        constexpr uint16_t kMeshViewSkip = 0xFFFF;

        // The layer's view id, or kMeshViewSkip when the pipeline has no such layer (instead of
        // ViewIdForLayer's fall-back to opaque).
        uint16_t MeshViewForLayer(const RenderPipeline& pipeline, Dia::Core::StringCRC layerId);

        // Writes a Draw's counters to the two mesh instance gauges (either may be null). Pure CPU, unit tested.
        void PublishMeshInstanceMetrics(Dia::Observation::Metric::Gauge* instancesDrawn, Dia::Observation::Metric::Gauge* instanceDraws,
                                        const DrawCounters& counters);

        class InstancedMeshRenderer
        {
        public:
            InstancedMeshRenderer() = default;
            ~InstancedMeshRenderer();
            InstancedMeshRenderer(const InstancedMeshRenderer&) = delete;
            InstancedMeshRenderer& operator=(const InstancedMeshRenderer&) = delete;

            // Dependencies, not owned; must outlive the renderer. The MeshRenderer supplies the shared
            // per-draw state. Stores pointers only (bgfx-free); Draw does nothing until all four are set.
            void SetDependencies(MeshGpuCache* cache, MaterialRegistry* materials,
                                 Dia::Mesh3D::Mesh3DAssetHandler* meshHandler, MeshRenderer* meshRenderer);

            // Render thread, after bgfx::init: loads <root>/<backend>/3d/vs_mesh_instanced.bin +
            // 3d/fs_mesh.bin (same arguments as SpriteInstanceRenderer::InitGpu). Logs on channel BGFX and
            // returns false on failure (Draw then draws nothing).
            bool InitGpu(const char* cookedShaderRoot, const char* backendSubdir);
            bool IsGpuReady() const { return mProgram != nullptr; }
            void Shutdown();

            // Material and pipeline layer of a mesh id. Default material (a zero id) means the
            // MaterialRegistry default; default layer is `opaque`. Creates the id's slot; false + warning
            // when a new id would exceed kMaxInstancedMeshIds (nothing changes).
            bool SetMeshBinding(Dia::Core::StringCRC meshId, Dia::Core::StringCRC materialId, Dia::Core::StringCRC layerId);
            Dia::Core::StringCRC BoundMaterial(Dia::Core::StringCRC meshId) const; // default when unknown
            Dia::Core::StringCRC BoundLayer(Dia::Core::StringCRC meshId) const;    // `opaque` when unknown

            // Replaces the static set for meshId. count 0 clears it (true). Null data with count > 0,
            // count > kMaxInstances, or a new id beyond kMaxInstancedMeshIds: false + warning, previous
            // set unchanged.
            bool SetStaticInstances(Dia::Core::StringCRC meshId, const MeshInstance* instances, uint32_t count);

            uint32_t StaticCount(Dia::Core::StringCRC meshId) const; // 0 when unknown
            uint32_t MeshIdCount() const;                            // ids with a non-empty static set

            // Dynamic (per-frame transient) set for this frame only. Call before Draw in the same
            // frame; Draw consumes it and ends the frame, dropping it, so the caller re-submits every
            // frame (a frame with no SubmitDynamic draws no dynamic set). Replaces an earlier submit
            // this frame; count == 0 clears it. Null pointer with count > 0, count > kMaxInstances,
            // or an exhausted transient pool returns false with a warning (channel BGFX) and skips
            // the dynamic draw; never asserts. Returns false before InitGpu. Like SpriteInstanceRenderer,
            // the instances are tint-resolved on a scratch copy before upload.
            bool SubmitDynamic(Dia::Core::StringCRC meshId, const MeshInstance* instances, uint32_t count);

            // What Draw submits for meshId: up to two draws (static then dynamic) per mesh (AC 2).
            // Replaces DrawPlanFor which only reported the static set.
            InstanceDrawPlan DrawPlanFor(Dia::Core::StringCRC meshId) const;

            // Observability (AC 8): gauges bgfx.mesh_instances_drawn (instances drawn by the last Draw) and
            // bgfx.mesh_instance_draws (draw calls of the last Draw). The application registers them and passes
            // them in (same pattern as Canvas3D::SetMetrics); null disables a gauge. Draw publishes after
            // every call, including the no-GPU / invalid-asset early-outs (then both are 0).
            void SetMetrics(Dia::Observation::Metric::Gauge* instancesDrawn, Dia::Observation::Metric::Gauge* instanceDraws)
            {
                mMetricInstancesDrawn = instancesDrawn;
                mMetricInstanceDraws = instanceDraws;
            }

            // Replaces the variant colour table (set sizes re-upload on the next Draw). count 0 clears it
            // (true). Null with count > 0 or count > kMaxMeshVariants: false + warning, table stays.
            bool SetVariantColours(const uint32_t* rgba8, uint32_t count);
            uint32_t VariantCount() const { return mVariantCount; }
            const uint32_t* VariantTable() const { return mVariantColours; }

            // Draws every non-empty mesh set into its layer's view: one draw per mesh and layer
            // regardless of instance count. No-op (counters 0) before InitGpu or without dependencies.
            // Unknown layer or unknown/not-ready mesh asset: that mesh is skipped, one warning per id.
            void Draw(const Dia::Graphics3D::Camera3D& camera, const RenderPipeline& pipeline,
                      const MeshPassLighting& lighting);

            // Counters of the last Draw.
            uint32_t LastDrawCalls() const { return mCounters.drawCalls; }
            uint32_t LastInstancesDrawn() const { return mCounters.instancesDrawn; }

        private:
            struct Entry
            {
                Dia::Core::StringCRC meshId;
                MeshInstance*        data = nullptr;       // CPU copy as submitted
                uint32_t             count = 0;
                Dia::Core::StringCRC materialId;           // default-constructed = registry default
                Dia::Core::StringCRC layerId;              // set to `opaque` when the slot is created
                InstanceBuffer       buffer;
                bool                 dirty = false;        // set needs (re)upload
                bool                 warnedLayer = false;
                bool                 warnedMesh = false;
            };

            int  FindEntry(Dia::Core::StringCRC meshId) const;
            Entry* AddEntry(Dia::Core::StringCRC meshId); // null at the cap
            void Upload(Entry& e);
            void EndFrame();

            Entry    mEntries[kMaxInstancedMeshIds];
            uint32_t mEntryCount = 0;
            uint32_t mVariantColours[kMaxMeshVariants] = {};
            uint32_t mVariantCount = 0;
            bool     mWarnedBadVariant = false;

            MeshGpuCache*                    mCache = nullptr;
            MaterialRegistry*                mMaterials = nullptr;
            Dia::Mesh3D::Mesh3DAssetHandler* mMeshHandler = nullptr;
            MeshRenderer*                    mMeshRenderer = nullptr;
            Dia::Bgfx::ShaderProgram*        mProgram = nullptr; // owned
            DrawCounters                     mCounters;

            Dia::Observation::Metric::Gauge* mMetricInstancesDrawn = nullptr;
            Dia::Observation::Metric::Gauge* mMetricInstanceDraws = nullptr;
        };
    } // namespace Bgfx3D
} // namespace Dia
