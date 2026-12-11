////////////////////////////////////////////////////////////////////////////////
// Filename: Canvas3D.h
////////////////////////////////////////////////////////////////////////////////
#pragma once

#include <DiaBgfx/Canvas.h>
#include <DiaBgfx3D/SceneTargetPresent.h>
#include <DiaBgfx3D/RenderPipeline.h>
#include <DiaBgfx3D/PostPassRunner.h>
#include <DiaBgfx3D/RenderPipelineReloader.h>
#include <DiaBgfx3D/MeshPassLighting.h>
#include <DiaObservation/Health/HealthReporterBase.h>

namespace Dia { namespace Graphics3D { class FrameData3D; } }
namespace Dia { namespace Mesh3D { class Mesh3DAssetHandler; } }
namespace Dia { namespace Bgfx { class ShaderProgram; class RenderTarget; } }
namespace Dia { namespace Observation { namespace Metric { class Gauge; } } }

namespace Dia
{
    namespace Bgfx3D
    {
        class MaterialRegistry;
        class MeshGpuCache;
        class MeshRenderer;
        class ShadowRenderer;
        class DebugGeometry3DRenderer;
        class SpriteInstanceRenderer;
        class InstancedMeshRenderer;
        class HeightfieldMesh;
        class PostProcessStack;

        class Canvas3D : public Dia::Bgfx::Canvas
        {
        public:
            Canvas3D();
            ~Canvas3D() override;

            void StartFrame(const Dia::Graphics::FrameData& frame) override;
            void Shutdown() override;
            void ProcessFrame(const Dia::Graphics3D::FrameData3D& frameData);

            // Layer name -> view id map (defaults: shadow 1, opaque 2, debug3d 3, ui 6, new layers 10-14).
            RenderPipeline&       GetRenderPipeline()       { return mRenderPipeline; }
            const RenderPipeline& GetRenderPipeline() const { return mRenderPipeline; }

            // Loads a <game>.renderpipeline.json and live-reloads it when the file changes (polled in
            // SubmitScenePresent). A bad edit keeps the previous pipeline. False when the first load fails.
            bool WatchRenderPipelineFile(const char* path) { return mPipelineReloader.Watch(mRenderPipeline, path); }

            // Render thread, after the canvas is initialised: runs renderer.InitGpu with this canvas's
            // cooked shader root and backend. False (and a log) on failure.
            bool InitSpriteRenderer(SpriteInstanceRenderer& renderer);

            // Same for the instanced mesh renderer: sets its dependencies (MeshGpuCache, MaterialRegistry,
            // mesh handler, MeshRenderer) and initializes GPU resources. False (and a log) on failure.
            bool InitInstancedMeshRenderer(InstancedMeshRenderer& renderer);

            // Same for the heightfield's built-in flat-lit programs (vs/fs_heightfield).
            bool InitHeightfieldMesh(HeightfieldMesh& mesh);

            MaterialRegistry* GetMaterialRegistry();
            MeshGpuCache*     GetMeshGpuCache();

            // The lighting the most recent ProcessFrame gave the mesh pass (all zero before the first frame).
            // Render thread. Lets an application draw an InstancedMeshRenderer with exactly the lights, ambient
            // and camera position the normal mesh draws of the same frame use. A caller that draws before
            // ProcessFrame in a tick sees the previous frame's value, which equals the current one while the
            // frame data is steady.
            const MeshPassLighting& GetLastMeshLighting() const { return mLastMeshLighting; }

            void SetMeshHandler(Dia::Mesh3D::Mesh3DAssetHandler* handler);

            // Pass metric gauges down to renderers. Call before the first StartFrame.
            void SetMetrics(Dia::Observation::Metric::Gauge* meshDrawCalls,
                            Dia::Observation::Metric::Gauge* gpuMeshCount);

            // Observability (AC 11): gauge for bgfx.rt_bytes (scene render-target size in bytes).
            // Canvas3D publishes mSceneTarget->ByteSize() each StartFrame.
            void SetRenderTargetBytesMetric(Dia::Observation::Metric::Gauge* gauge)
            {
                mMetricRenderTargetBytes = gauge;
            }

            // Publishes the AC 11 gauges (scene target bytes, dyn texture updates this frame) and
            // resets the per-frame update counter. StartFrame calls it with the effective target
            // (nullptr when none); public so tests can drive it without a window.
            void PublishFrameMetrics(const Dia::Bgfx::RenderTarget* effectiveTarget);

            // Observability (AC 11): gauge for bgfx.dyn_tex_updates_per_frame.
            // The returned counter is owned by Canvas3D and reset each StartFrame.
            // Caller increments it via BgfxTextureHandle::SetUpdateCounter, then publishes to gauge.
            uint32_t* GetDynTexUpdateCounter() { return &mDynTexUpdatesThisFrame; }
            void SetDynTexUpdateMetric(Dia::Observation::Metric::Gauge* gauge)
            {
                mMetricDynTexUpdates = gauge;
            }

            // Observability (AC 8): gauge for bgfx.pipeline_passes (number of post passes run this frame).
            // Canvas3D publishes the executed step count each StartFrame.
            void SetPipelinePassesMetric(Dia::Observation::Metric::Gauge* gauge)
            {
                mMetricPipelinePasses = gauge;
            }

            Dia::Observation::Health::HealthReporterBase& GetHealthReporter();

            // Redirects the scene views (bg-clear, mesh, debug3D, CellField) into the target.
            // nullptr (default) restores the backbuffer. Not owned; must outlive its use here.
            // Views 1 (shadow) and 4-7 (entity, debug2D, UI, ImGui) are never redirected.
            void SetSceneTarget(Dia::Bgfx::RenderTarget* target);
            Dia::Bgfx::RenderTarget* GetSceneTarget() const;

            // When a usable scene target is set, StartFrame blits its colour onto the backbuffer
            // (view 9, after the scene views and before entity/debug2D/UI/ImGui). Default true.
            // A game running its own post chain calls SetPresentSceneTarget(false). With no scene
            // target nothing is submitted and the view order is unchanged.
            void SetPresentSceneTarget(bool enabled) { mPresentSceneTarget = enabled; }
            bool GetPresentSceneTarget() const { return mPresentSceneTarget; }

            // Feature D: render-thread, after the canvas is initialised. Loads the cooked composite pair
            // (vs_post_composite + fs_post_stack, owned by this canvas, valid until Shutdown) and inits `stack`
            // with it. Once a stack is registered the composite view (9) keeps its place before the entity /
            // UI views even with SetPresentSceneTarget(false). False (and a log) on failure.
            bool InitPostProcessStack(PostProcessStack& stack);

            // Optional: while the plain present is off, view 9 (the stack's composite view) renders into
            // `target` instead of the backbuffer (nullptr restores the backbuffer). Not owned. Lets an
            // application read the composited image back (RenderTarget::ReadColour).
            void SetPostOutputTarget(Dia::Bgfx::RenderTarget* target);

        protected:
            void OnBgfxFrameSubmitted(uint32_t frameNumber) override;

        private:
            void Init3DPrograms();
            const char* BackendDirName() const;
            void SubmitScenePresent(Dia::Bgfx::RenderTarget* effectiveTarget, uint16_t w, uint16_t h);

            // View IDs: 0=bg-clear  1=shadow  2=mesh  3=debug3D  (4–7 Canvas base: entity/debug2D/UI/ImGui)  9=scene present
            RenderPipeline    mRenderPipeline;
            unsigned short    mMeshViewId;
            unsigned short    mShadowViewId;
            unsigned short    mDebug3DViewId;
            MaterialRegistry* mMaterialRegistry;  // owned
            MeshGpuCache*     mMeshGpuCache;      // owned
            MeshRenderer*     mMeshRenderer;      // owned
            ShadowRenderer*   mShadowRenderer;    // owned
            DebugGeometry3DRenderer* mDebugGeometry3DRenderer;  // owned
            Dia::Mesh3D::Mesh3DAssetHandler* mMeshHandler; // not owned

            Dia::Bgfx::ShaderProgram* mMeshProgram;     // owned
            Dia::Bgfx::ShaderProgram* mShadowProgram;  // owned
            Dia::Bgfx::ShaderProgram* mDebug3DProgram; // owned
            Dia::Bgfx::ShaderProgram* mPresentProgram = nullptr; // owned (cooked sprite pair)
            Dia::Bgfx::ShaderProgram* mPostCompositeProgram = nullptr; // owned ("post/composite")
            Dia::Bgfx::ShaderProgram* mPostStackProgram = nullptr; // owned (cooked vs_post_composite + fs_post_stack)
            Dia::Bgfx::RenderTarget*  mPostOutputTarget = nullptr; // not owned
            bool                      mPostOutputBound = false;
            bool                      mPostStackRegistered = false;
            PostPassRunner            mPostRunner;
            RenderPipelineReloader    mPipelineReloader;
            SceneTargetPresent        mPresent;
            bool                      mPresentSceneTarget = true;
            bool                      m3DInitialised;
            Dia::Bgfx::RenderTarget*  mSceneTarget = nullptr; // not owned

            Dia::Observation::Metric::Gauge* mMetricMeshDrawCalls = nullptr;
            Dia::Observation::Metric::Gauge* mMetricGpuMeshCount  = nullptr;
            Dia::Observation::Metric::Gauge* mMetricRenderTargetBytes = nullptr;
            Dia::Observation::Metric::Gauge* mMetricDynTexUpdates = nullptr;
            Dia::Observation::Metric::Gauge* mMetricPipelinePasses = nullptr;
            uint32_t mDynTexUpdatesThisFrame = 0;
            uint32_t mPipelinePassesThisFrame = 0;
            MeshPassLighting mLastMeshLighting{};
            bool mWarnedUnusableSceneTarget = false;
            bool mWarnedIncompleteViewOrder = false;

            class Canvas3DHealthReporter : public Dia::Observation::Health::HealthReporterBase
            {
            public:
                Dia::Core::StringCRC GetReporterName() const override
                {
                    return Dia::Core::StringCRC("DiaBgfx3D.Canvas3D");
                }
                Dia::Observation::Health::Health Report() const override
                {
                    return HealthReporterBase::Report();
                }
            };
            Canvas3DHealthReporter mHealthReporter;

            Canvas3D(const Canvas3D&) = delete;
            Canvas3D& operator=(const Canvas3D&) = delete;
        };

    } // namespace Bgfx3D
} // namespace Dia
