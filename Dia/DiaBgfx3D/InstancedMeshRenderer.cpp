#include "DiaBgfx3D/InstancedMeshRenderer.h"

#include "DiaBgfx3D/MeshPassLighting.h"
#include "DiaBgfx3D/RenderPipeline.h"
#include "DiaBgfx3D/Renderers/MeshRenderer.h"
#include "DiaBgfx3D/Resources/MaterialRegistry.h"
#include "DiaBgfx3D/Resources/MeshGpuCache.h"
#include <DiaBgfx/Resources/ShaderProgram.h>
#include <DiaGraphics3D/Camera3D.h>
#include <DiaMesh3D/Mesh3DAsset.h>
#include <DiaMesh3D/Mesh3DAssetHandler.h>
#include <DiaObservation/Log/DiaLog.h>
#include <DiaObservation/Metric/Gauge.h>
#include <DiaObservation/Profile/DiaProfile.h>
#include <bgfx/bgfx.h>
#include <cstring>

namespace Dia
{
    namespace Bgfx3D
    {
        bool ResolveVariantColour(const uint32_t* table, uint32_t tableCount, uint16_t variant, uint32_t& outRgba8)
        {
            if (variant == 0 || table == nullptr || variant >= tableCount)
                return false;
            outRgba8 = table[variant];
            return true;
        }

        uint32_t ResolveUploadTint(uint32_t tint, uint16_t variant, const uint32_t* table, uint32_t tableCount,
                                   bool* outVariantOutOfRange)
        {
            if (variant == 0)
                return tint;
            uint32_t colour = 0;
            if (!ResolveVariantColour(table, tableCount, variant, colour))
            {
                if (outVariantOutOfRange != nullptr)
                    *outVariantOutOfRange = true;
                return tint;
            }
            uint32_t out = 0;
            for (uint32_t shift = 0; shift < 32; shift += 8)
            {
                const uint32_t a = (colour >> shift) & 0xFFu;
                const uint32_t b = (tint >> shift) & 0xFFu;
                out |= ((a * b + 127u) / 255u) << shift; // round to nearest
            }
            return out;
        }

        uint16_t MeshViewForLayer(const RenderPipeline& pipeline, Dia::Core::StringCRC layerId)
        {
            return pipeline.HasLayer(layerId) ? pipeline.ViewIdForLayer(layerId) : kMeshViewSkip;
        }

        void PublishMeshInstanceMetrics(Dia::Observation::Metric::Gauge* instancesDrawn, Dia::Observation::Metric::Gauge* instanceDraws,
                                        const DrawCounters& counters)
        {
            if (instancesDrawn != nullptr) instancesDrawn->Set(static_cast<double>(counters.instancesDrawn));
            if (instanceDraws != nullptr)  instanceDraws->Set(static_cast<double>(counters.drawCalls));
        }

        InstancedMeshRenderer::~InstancedMeshRenderer()
        {
            Shutdown();
            for (uint32_t i = 0; i < mEntryCount; ++i)
                delete[] mEntries[i].data;
        }

        void InstancedMeshRenderer::SetDependencies(MeshGpuCache* cache, MaterialRegistry* materials,
                                                    Dia::Mesh3D::Mesh3DAssetHandler* meshHandler, MeshRenderer* meshRenderer)
        {
            mCache = cache;
            mMaterials = materials;
            mMeshHandler = meshHandler;
            mMeshRenderer = meshRenderer;
        }

        bool InstancedMeshRenderer::InitGpu(const char* cookedShaderRoot, const char* backendSubdir)
        {
            if (mProgram != nullptr)
                return true;
            if (cookedShaderRoot == nullptr || backendSubdir == nullptr)
            {
                DIA_LOG_ERROR("BGFX", "InstancedMeshRenderer::InitGpu: null shader root or backend");
                return false;
            }
            Dia::Bgfx::ShaderProgram* program = new Dia::Bgfx::ShaderProgram();
            if (!program->LoadFromPath(cookedShaderRoot, backendSubdir, "3d/vs_mesh_instanced.bin", "3d/fs_mesh.bin"))
            {
                DIA_LOG_ERROR("BGFX", "InstancedMeshRenderer::InitGpu: failed to load the instanced mesh program from %s/%s",
                    cookedShaderRoot, backendSubdir);
                delete program;
                return false;
            }
            mProgram = program;
            return true;
        }

        void InstancedMeshRenderer::Shutdown()
        {
            for (uint32_t i = 0; i < mEntryCount; ++i)
            {
                mEntries[i].buffer.Shutdown();
                mEntries[i].dirty = mEntries[i].count != 0; // re-upload if the GPU comes back
            }
            delete mProgram;
            mProgram = nullptr;
        }

        int InstancedMeshRenderer::FindEntry(Dia::Core::StringCRC meshId) const
        {
            for (uint32_t i = 0; i < mEntryCount; ++i)
                if (mEntries[i].meshId == meshId)
                    return static_cast<int>(i);
            return -1;
        }

        InstancedMeshRenderer::Entry* InstancedMeshRenderer::AddEntry(Dia::Core::StringCRC meshId)
        {
            // Reuse a slot that holds nothing (cleared set, default binding) before taking a new one.
            for (uint32_t i = 0; i < mEntryCount; ++i)
            {
                Entry& s = mEntries[i];
                if (s.count == 0 && s.materialId.Value() == 0 && s.layerId == Dia::Core::StringCRC("opaque"))
                {
                    s.meshId = meshId;
                    s.dirty = false;
                    s.warnedLayer = false;
                    s.warnedMesh = false;
                    return &s;
                }
            }
            if (mEntryCount >= kMaxInstancedMeshIds)
                return nullptr;
            Entry& e = mEntries[mEntryCount++];
            e.meshId = meshId;
            e.layerId = Dia::Core::StringCRC("opaque");
            e.buffer.Init(static_cast<uint32_t>(sizeof(MeshInstance)));
            return &e;
        }

        bool InstancedMeshRenderer::SetMeshBinding(Dia::Core::StringCRC meshId, Dia::Core::StringCRC materialId, Dia::Core::StringCRC layerId)
        {
            int idx = FindEntry(meshId);
            Entry* e = idx >= 0 ? &mEntries[idx] : AddEntry(meshId);
            if (e == nullptr)
            {
                DIA_LOG_WARNING("BGFX", "InstancedMeshRenderer::SetMeshBinding: too many mesh ids (cap %u); '%s' rejected",
                    kMaxInstancedMeshIds, meshId.AsChar());
                return false;
            }
            e->materialId = materialId;
            e->layerId = layerId;
            e->warnedLayer = false;
            return true;
        }

        Dia::Core::StringCRC InstancedMeshRenderer::BoundMaterial(Dia::Core::StringCRC meshId) const
        {
            const int idx = FindEntry(meshId);
            return idx >= 0 ? mEntries[idx].materialId : Dia::Core::StringCRC();
        }

        Dia::Core::StringCRC InstancedMeshRenderer::BoundLayer(Dia::Core::StringCRC meshId) const
        {
            const int idx = FindEntry(meshId);
            return idx >= 0 ? mEntries[idx].layerId : Dia::Core::StringCRC("opaque");
        }

        bool InstancedMeshRenderer::SetStaticInstances(Dia::Core::StringCRC meshId, const MeshInstance* instances, uint32_t count)
        {
            const InstanceSubmitResult r = ValidateInstanceSubmit(instances, count, kMaxInstances);
            if (r == InstanceSubmitResult::NullData || r == InstanceSubmitResult::TooMany)
            {
                DIA_LOG_WARNING("BGFX", "InstancedMeshRenderer::SetStaticInstances: rejected set for '%s' (%s, count %u); previous set kept",
                    meshId.AsChar(), r == InstanceSubmitResult::TooMany ? "over the cap" : "null data", count);
                return false;
            }

            const int idx = FindEntry(meshId);
            if (r == InstanceSubmitResult::Empty)
            {
                if (idx >= 0)
                {
                    // The slot stays (binding and buffer persist); it just holds no instances.
                    Entry& e = mEntries[idx];
                    delete[] e.data;
                    e.data = nullptr;
                    e.count = 0;
                    e.dirty = false;
                    e.buffer.ClearStatic();
                }
                return true;
            }

            Entry* e = idx >= 0 ? &mEntries[idx] : AddEntry(meshId);
            if (e == nullptr)
            {
                DIA_LOG_WARNING("BGFX", "InstancedMeshRenderer::SetStaticInstances: too many mesh ids (cap %u); '%s' rejected",
                    kMaxInstancedMeshIds, meshId.AsChar());
                return false;
            }

            MeshInstance* copy = new MeshInstance[count];
            std::memcpy(copy, instances, sizeof(MeshInstance) * count);

            delete[] e->data;
            e->data = copy;
            e->count = count;
            e->dirty = true;
            return true;
        }

        uint32_t InstancedMeshRenderer::StaticCount(Dia::Core::StringCRC meshId) const
        {
            const int idx = FindEntry(meshId);
            return idx >= 0 ? mEntries[idx].count : 0;
        }

        uint32_t InstancedMeshRenderer::MeshIdCount() const
        {
            uint32_t n = 0;
            for (uint32_t i = 0; i < mEntryCount; ++i)
                if (mEntries[i].count != 0)
                    ++n;
            return n;
        }

        bool InstancedMeshRenderer::SubmitDynamic(Dia::Core::StringCRC meshId, const MeshInstance* instances, uint32_t count)
        {
            const InstanceSubmitResult r = ValidateInstanceSubmit(instances, count, kMaxInstances);
            if (r == InstanceSubmitResult::NullData || r == InstanceSubmitResult::TooMany)
            {
                DIA_LOG_WARNING("BGFX", "InstancedMeshRenderer::SubmitDynamic: rejected set for '%s' (%s, count %u); skipping the draw",
                    meshId.AsChar(), r == InstanceSubmitResult::TooMany ? "over the cap" : "null data", count);
                return false;
            }
            if (mProgram == nullptr)
                return false; // transient buffers need bgfx; nothing to keep

            int idx = FindEntry(meshId);
            Entry* e = idx >= 0 ? &mEntries[idx] : AddEntry(meshId);
            if (e == nullptr)
            {
                DIA_LOG_WARNING("BGFX", "InstancedMeshRenderer::SubmitDynamic: too many mesh ids (cap %u); '%s' rejected",
                    kMaxInstancedMeshIds, meshId.AsChar());
                return false;
            }

            if (r == InstanceSubmitResult::Empty)
            {
                // count == 0: clear the dynamic set; AcquireDynamic handles this
                return e->buffer.AcquireDynamic(instances, count);
            }

            // Resolve variants on a scratch copy before uploading to the transient buffer
            MeshInstance* scratch = new MeshInstance[count];
            std::memcpy(scratch, instances, sizeof(MeshInstance) * count);
            bool outOfRange = false;
            for (uint32_t i = 0; i < count; ++i)
                scratch[i].tint = ResolveUploadTint(scratch[i].tint, scratch[i].variant, mVariantColours, mVariantCount, &outOfRange);
            if (outOfRange && !mWarnedBadVariant)
            {
                mWarnedBadVariant = true;
                DIA_LOG_WARNING("BGFX", "InstancedMeshRenderer: '%s' dynamic set holds a variant outside the table (%u entries); those instances keep their tint",
                    meshId.AsChar(), mVariantCount);
            }

            if (!e->buffer.AcquireDynamic(scratch, count)) // warns on pool exhaustion
            {
                delete[] scratch;
                return false;
            }
            delete[] scratch;
            return true;
        }

        InstanceDrawPlan InstancedMeshRenderer::DrawPlanFor(Dia::Core::StringCRC meshId) const
        {
            const int idx = FindEntry(meshId);
            if (idx < 0)
                return BuildInstanceDrawPlan(0, 0);
            const Entry& e = mEntries[idx];
            return BuildInstanceDrawPlan(e.count, e.buffer.DynamicCount());
        }

        bool InstancedMeshRenderer::SetVariantColours(const uint32_t* rgba8, uint32_t count)
        {
            if ((rgba8 == nullptr && count > 0) || count > kMaxMeshVariants)
            {
                DIA_LOG_WARNING("BGFX", "InstancedMeshRenderer::SetVariantColours: rejected table (%s, count %u); previous table kept",
                    count > kMaxMeshVariants ? "over the cap" : "null data", count);
                return false;
            }
            if (count > 0)
                std::memcpy(mVariantColours, rgba8, sizeof(uint32_t) * count);
            mVariantCount = count;
            mWarnedBadVariant = false;
            for (uint32_t i = 0; i < mEntryCount; ++i)
                mEntries[i].dirty = mEntries[i].count != 0; // tints resolve at upload
            return true;
        }

        void InstancedMeshRenderer::EndFrame()
        {
            PublishMeshInstanceMetrics(mMetricInstancesDrawn, mMetricInstanceDraws, mCounters);
            for (uint32_t i = 0; i < mEntryCount; ++i)
            {
                mEntries[i].buffer.BeginFrame(); // drops this frame's transient set, re-arms its warning
            }
        }

        void InstancedMeshRenderer::Upload(Entry& e)
        {
            // Resolve variants on a scratch copy; the CPU copy stays as submitted.
            MeshInstance* scratch = new MeshInstance[e.count];
            std::memcpy(scratch, e.data, sizeof(MeshInstance) * e.count);
            bool outOfRange = false;
            for (uint32_t i = 0; i < e.count; ++i)
                scratch[i].tint = ResolveUploadTint(scratch[i].tint, scratch[i].variant, mVariantColours, mVariantCount, &outOfRange);
            if (outOfRange && !mWarnedBadVariant)
            {
                mWarnedBadVariant = true;
                DIA_LOG_WARNING("BGFX", "InstancedMeshRenderer: '%s' holds a variant outside the table (%u entries); those instances keep their tint",
                    e.meshId.AsChar(), mVariantCount);
            }
            e.buffer.SetStatic(scratch, e.count); // warns itself on failure
            delete[] scratch;
            e.dirty = false;
        }

        void InstancedMeshRenderer::Draw(const Dia::Graphics3D::Camera3D& camera, const RenderPipeline& pipeline,
                                         const MeshPassLighting& lighting)
        {
            mCounters.Reset();
            if (mProgram == nullptr || mCache == nullptr || mMaterials == nullptr || mMeshHandler == nullptr || mMeshRenderer == nullptr)
            {
                EndFrame();
                return;
            }

            DIA_PROFILE_SCOPE("bgfx.instanced_meshes", Dia::Observation::Profile::Category::kDiaGraphics);

            float viewMtx[16], projMtx[16];
            camera.view.GetColumnMajor(viewMtx);
            camera.projection.GetColumnMajor(projMtx);

            for (uint32_t i = 0; i < mEntryCount; ++i)
            {
                Entry& e = mEntries[i];
                const uint32_t staticCount = e.count;
                const uint32_t dynamicCount = e.buffer.DynamicCount();
                if (staticCount == 0 && dynamicCount == 0)
                    continue;

                const uint16_t view = MeshViewForLayer(pipeline, e.layerId);
                if (view == kMeshViewSkip)
                {
                    if (!e.warnedLayer)
                    {
                        e.warnedLayer = true;
                        DIA_LOG_WARNING("BGFX", "InstancedMeshRenderer: no pipeline view for layer '%s'; mesh '%s' is not drawn",
                            e.layerId.AsChar(), e.meshId.AsChar());
                    }
                    continue;
                }

                Dia::Mesh3D::Mesh3DAsset* asset = mMeshHandler->LookupMesh(e.meshId);
                const GpuMesh* gpu = (asset != nullptr && asset->IsReady()) ? mCache->GetOrUpload(*asset) : nullptr;
                if (gpu == nullptr)
                {
                    if (!e.warnedMesh)
                    {
                        e.warnedMesh = true;
                        DIA_LOG_WARNING("BGFX", "InstancedMeshRenderer: mesh '%s' is not available (%s); its instances are not drawn",
                            e.meshId.AsChar(), asset == nullptr ? "unknown asset" : "not ready");
                    }
                    continue;
                }
                e.warnedMesh = false;

                if (staticCount > 0 && e.dirty)
                    Upload(e);

                bgfx::setViewTransform(view, viewMtx, projMtx);

                const MaterialDescriptor* mat = e.materialId.Value() != 0 ? mMaterials->Resolve(e.materialId) : nullptr;
                const bgfx::VertexBufferHandle vbh{ gpu->vertexBuffer };
                const bgfx::IndexBufferHandle ibh{ gpu->indexBuffer };
                const bgfx::ProgramHandle prog{ mProgram->GetProgramHandle() };
                const auto& submeshes = asset->GetSubmeshes();
                bool submitted = false;

                for (unsigned int si = 0; si < submeshes.Size(); ++si)
                {
                    const Dia::Mesh3D::Submesh& sub = submeshes[si];
                    const MaterialDescriptor* m = mat;
                    if (m == nullptr) m = mMaterials->Resolve(sub.materialId);
                    if (m == nullptr) m = &mMaterials->GetDefault();

                    mMeshRenderer->BindLighting(lighting);
                    unsigned short unusedProgram = 0; // the instanced program replaces the material's
                    if (!mMeshRenderer->BindMaterial(*m, unusedProgram))
                    {
                        DIA_LOG_WARNING("BGFX", "InstancedMeshRenderer: mesh '%s' submesh %u skipped, material has no valid program",
                            e.meshId.AsChar(), si);
                        continue;
                    }
                    bgfx::setVertexBuffer(0, vbh);
                    bgfx::setIndexBuffer(ibh, sub.indexStart, sub.indexCount);
                    bgfx::setState(MeshRenderer::MeshRenderState());

                    // Draw static set first
                    if (staticCount > 0)
                    {
                        if (e.buffer.Bind(false))
                        {
                            bgfx::submit(view, prog);
                            submitted = true;
                        }
                        else
                            break;
                    }

                    // Then draw dynamic set
                    if (dynamicCount > 0)
                    {
                        if (e.buffer.Bind(true))
                        {
                            bgfx::submit(view, prog);
                            submitted = true;
                        }
                        else
                            break;
                    }
                }

                if (submitted)
                    mCounters.Add(BuildInstanceDrawPlan(staticCount, dynamicCount));
            }

            EndFrame();
        }
    } // namespace Bgfx3D
} // namespace Dia
