////////////////////////////////////////////////////////////////////////////////
// Filename: Canvas3D.cpp
////////////////////////////////////////////////////////////////////////////////
#include "DiaBgfx3D/Canvas3D.h"
#include <DiaBgfx/Resources/RenderTarget.h>
#include "DiaBgfx3D/Resources/MaterialRegistry.h"
#include "DiaBgfx3D/Resources/MeshGpuCache.h"
#include "DiaBgfx3D/Renderers/MeshRenderer.h"
#include "DiaBgfx3D/Renderers/ShadowRenderer.h"
#include "DiaBgfx3D/Renderers/DebugGeometry3DRenderer.h"
#include "DiaBgfx3D/MeshPassLighting.h"
#include "DiaBgfx3D/SceneTargetRouting.h"
#include "DiaBgfx3D/SceneTargetPresent.h"
#include "DiaBgfx3D/RenderPipeline.h"
#include "DiaBgfx3D/SpriteInstanceRenderer.h"
#include "DiaBgfx3D/InstancedMeshRenderer.h"
#include "DiaBgfx3D/HeightfieldMesh.h"
#include "DiaBgfx3D/PostProcessStack.h"

#include <DiaBgfx/Resources/ShaderProgram.h>
#include <DiaMesh3D/Mesh3DAssetHandler.h>
#include <DiaGraphics3D/FrameData3D.h>
#include <DiaGraphics3D/Mesh3DFrameData.h>
#include <DiaGraphics3D/Light.h>
#include <DiaGraphics/Frame/FrameData.h>
#include <DiaObservation/Log/DiaLog.h>
#include <DiaObservation/Trace/DiaTrace.h>
#include <DiaObservation/Metric/Gauge.h>
#include <bgfx/bgfx.h>

namespace Dia
{
    namespace Bgfx3D
    {
        // View ids for shadow/opaque(mesh)/debug3d come from RenderPipeline (defaults 1/2/3).
        // Canvas base class owns views 4-8; 9 = scene present; 10-14 = empty pipeline layer views.
        static constexpr unsigned short kBackgroundClearViewId = 0;

        Canvas3D::Canvas3D()
            : Dia::Bgfx::Canvas()
            , mMeshViewId(0)
            , mShadowViewId(0)
            , mDebug3DViewId(0)
            , mMaterialRegistry(new MaterialRegistry())
            , mMeshGpuCache(new MeshGpuCache())
            , mMeshRenderer(nullptr)
            , mShadowRenderer(nullptr)
            , mDebugGeometry3DRenderer(nullptr)
            , mMeshHandler(nullptr)
            , mMeshProgram(nullptr)
            , mShadowProgram(nullptr)
            , mDebug3DProgram(nullptr)
            , m3DInitialised(false)
        {
            mRenderPipeline.SetDefault();
            mShadowViewId  = mRenderPipeline.ViewIdForLayer(Dia::Core::StringCRC("shadow"));
            mMeshViewId    = mRenderPipeline.ViewIdForLayer(Dia::Core::StringCRC("opaque"));
            mDebug3DViewId = mRenderPipeline.ViewIdForLayer(Dia::Core::StringCRC("debug3d"));

            // GPU resources (ShadowRenderer's depth texture/framebuffer, shader
            // programs) are deferred to Init3DPrograms(), which runs from the
            // first StartFrame() once bgfx is initialised. Creating them here
            // would call bgfx::createTexture2D before bgfx::init (maxTextureSize
            // reports 0 -> assert). MeshRenderer is created when a handler is set.

            // Count the base canvas's dynamic-texture updates (UI overlay, CellField) into our per-frame counter.
            SetDynTexUpdateCounter(&mDynTexUpdatesThisFrame);
        }

        Canvas3D::~Canvas3D()
        {
            // Shutdown() must have been called before the destructor (it destroys
            // bgfx handles while the context is still live). If somehow it wasn't,
            // nil out the pointers rather than calling bgfx::destroy on a dead context.
            mMeshRenderer            = nullptr;
            mShadowRenderer          = nullptr;
            mDebugGeometry3DRenderer = nullptr;
            mMeshProgram             = nullptr;
            mShadowProgram           = nullptr;
            mDebug3DProgram          = nullptr;
            mPresentProgram          = nullptr;
            mPostCompositeProgram    = nullptr;
            mPostStackProgram        = nullptr;

            delete mMeshGpuCache;
            delete mMaterialRegistry;
        }

        void Canvas3D::Shutdown()
        {
            // Destroy 3D bgfx resources BEFORE the base class calls bgfx::shutdown().
            mPresent.Shutdown();
            mPostRunner.Shutdown();
            delete mMeshRenderer;             mMeshRenderer             = nullptr;
            delete mShadowRenderer;           mShadowRenderer           = nullptr;
            delete mDebugGeometry3DRenderer;  mDebugGeometry3DRenderer  = nullptr;

            delete mMeshProgram;    mMeshProgram    = nullptr;
            delete mShadowProgram;  mShadowProgram  = nullptr;
            delete mDebug3DProgram; mDebug3DProgram = nullptr;
            delete mPresentProgram; mPresentProgram = nullptr;
            delete mPostCompositeProgram; mPostCompositeProgram = nullptr;
            delete mPostStackProgram; mPostStackProgram = nullptr;
            mPostStackRegistered = false;

            if (mMeshGpuCache)
                mMeshGpuCache->DestroyAll();

            m3DInitialised = false;

            Dia::Bgfx::Canvas::Shutdown();
        }

        void Canvas3D::StartFrame(const Dia::Graphics::FrameData& frame)
        {
            Dia::Bgfx::Canvas::StartFrame(frame);
            if (!m3DInitialised && IsInitialised())
                Init3DPrograms();

            if (IsInitialised())
            {
                // bg-clear view: clears colour+depth so 3D content composites onto a clean slate.
                const uint16_t w = static_cast<uint16_t>(GetCanvasSize().X() > 0 ? GetCanvasSize().X() : 1280);
                const uint16_t h = static_cast<uint16_t>(GetCanvasSize().Y() > 0 ? GetCanvasSize().Y() : 720);

                // AC 9: If scene target was set but has no valid framebuffer (Width==0), log once
                // and fallback to backbuffer (pass nullptr to Apply).
                Dia::Bgfx::RenderTarget* effectiveTarget = SceneTargetRouting::EffectiveSceneTarget(mSceneTarget);
                if (mSceneTarget && !effectiveTarget && !mWarnedUnusableSceneTarget)
                {
                    DIA_LOG_WARNING("BGFX", "Canvas3D: scene target has no valid framebuffer, rendering to backbuffer");
                    mWarnedUnusableSceneTarget = true;
                }

                // Scene views follow the effective target (or the backbuffer when null). The target
                // tracks the canvas size. CellField view 8 is owned by the base Canvas and is
                // routed here with the rest of the scene views.
                if (effectiveTarget)
                    SceneTargetRouting::SyncSize(effectiveTarget, w, h);
                SceneTargetRouting::Apply(effectiveTarget, true, kCellFieldViewId);

                // Pipeline layer views that draw into the scene (sprites, decals, particles). Post (14+)
                // and ui are not scene views: the post runner and the base Canvas own those.
                {
                    const uint16_t layerViews[4] = {
                        mRenderPipeline.ViewIdForLayer(Dia::Core::StringCRC("decal")),
                        mRenderPipeline.ViewIdForLayer(Dia::Core::StringCRC("cutout")),
                        mRenderPipeline.ViewIdForLayer(Dia::Core::StringCRC("particles")),
                        mRenderPipeline.ViewIdForLayer(Dia::Core::StringCRC("translucent")),
                    };
                    SceneTargetRouting::ApplyViews(effectiveTarget, layerViews, 4);
                }

                SubmitScenePresent(effectiveTarget, w, h);

                bgfx::setViewRect(kBackgroundClearViewId, 0, 0, w, h);
                bgfx::setViewClear(kBackgroundClearViewId, BGFX_CLEAR_COLOR | BGFX_CLEAR_DEPTH, 0x303030FF, 1.0f, 0);
                bgfx::touch(kBackgroundClearViewId);

                // Entity view (kEntityViewId, now view 4) must not clear again or it
                // would wipe 3D geometry. Canvas base DeferredInit sets it once; reset it here.
                bgfx::setViewClear(kEntityViewId, BGFX_CLEAR_NONE);

                PublishFrameMetrics(effectiveTarget);
            }
        }

        // AC 11, AC 8: publish render target bytes, dyn tex updates, and pipeline passes, then reset the per-frame counters.
        void Canvas3D::PublishFrameMetrics(const Dia::Bgfx::RenderTarget* effectiveTarget)
        {
            if (mMetricRenderTargetBytes)
                mMetricRenderTargetBytes->Set(static_cast<double>(effectiveTarget ? effectiveTarget->ByteSize() : 0u));
            if (mMetricDynTexUpdates)
                mMetricDynTexUpdates->Set(static_cast<double>(mDynTexUpdatesThisFrame));
            if (mMetricPipelinePasses)
                mMetricPipelinePasses->Set(static_cast<double>(mPipelinePassesThisFrame));
            mDynTexUpdatesThisFrame = 0;
            mPipelinePassesThisFrame = 0;
        }

        // Present: blit the scene target colour onto the backbuffer on view 9. The full view order
        // (0..14: bg clear, pipeline layer views, base Canvas views 4..9) is applied every frame
        // after the base Canvas wrote its own 4..8 order; it is cheap and survives bgfx::reset.
        // With no scene target the resulting draw order equals the previous one (new views are empty).
        void Canvas3D::SubmitScenePresent(Dia::Bgfx::RenderTarget* effectiveTarget, uint16_t w, uint16_t h)
        {
            const bool present = ShouldPresentSceneTarget(effectiveTarget != nullptr, mPresentSceneTarget, mPresent.IsInitialised());
            // A registered post stack draws its composite on view 9, which must keep the "present" place
            // (before the entity / UI views) even when the plain present blit is off.
            const ViewOrder order = mRenderPipeline.BuildViewOrder(present || mPostStackRegistered, HasCellFieldRenderer());
            if (IsCompleteViewOrder(order))
                bgfx::setViewOrder(kViewOrderStart, static_cast<uint16_t>(kViewOrderCount), order.ids);
            else if (!mWarnedIncompleteViewOrder)
            {
                mWarnedIncompleteViewOrder = true;
                DIA_LOG_ERROR("DiaBgfx3D", "Canvas3D: pipeline view order is not a permutation of views 0..%u; order NOT applied", static_cast<unsigned>(kViewOrderCount - 1));
            }

            if (present)
            {
                // Post passes run only when this canvas presents the scene target (a game with its
                // own chain opts out via SetPresentSceneTarget(false)). With no enabled pass the plan
                // is empty and the scene colour is presented unchanged; otherwise the last pass's
                // ping-pong target is presented through the same blit.
                uint16_t presentTexture = effectiveTarget->ColourTextureIdx();
                const PostPlan plan = mRenderPipeline.BuildPostPlan(true, effectiveTarget->DepthTextureIdx() != UINT16_MAX);
                mPipelinePassesThisFrame = static_cast<uint32_t>(plan.stepCount);
                if (plan.stepCount > 0)
                {
                    const uint16_t postOut = mPostRunner.Run(plan, *effectiveTarget, w, h, mRenderPipeline.GetSceneTargetConfig().hdr);
                    if (postOut != UINT16_MAX)
                        presentTexture = postOut;
                }
                bgfx::setViewFrameBuffer(kScenePresentViewId, BGFX_INVALID_HANDLE);
                mPresent.Submit(kScenePresentViewId, presentTexture, w, h);
                mPostOutputBound = false;
            }
            else if (mPostOutputTarget && mPostOutputTarget->FramebufferIdx() != UINT16_MAX)
            {
                // The stack's composite lands in the application's output target; follow the canvas size.
                SceneTargetRouting::SyncSize(mPostOutputTarget, w, h);
                bgfx::FrameBufferHandle fb;
                fb.idx = mPostOutputTarget->FramebufferIdx();
                bgfx::setViewFrameBuffer(kScenePresentViewId, fb);
                mPostOutputBound = true;
            }
            else if (mPostOutputBound)
            {
                bgfx::setViewFrameBuffer(kScenePresentViewId, BGFX_INVALID_HANDLE);
                mPostOutputBound = false;
            }
        }

        void Canvas3D::SetPostOutputTarget(Dia::Bgfx::RenderTarget* target)
        {
            if (target == nullptr && mPostOutputBound)
            {
                // Unbind now: the caller may destroy the target right after this returns.
                bgfx::setViewFrameBuffer(kScenePresentViewId, BGFX_INVALID_HANDLE);
                mPostOutputBound = false;
            }
            mPostOutputTarget = target;
        }

        bool Canvas3D::InitPostProcessStack(PostProcessStack& stack)
        {
            if (!IsInitialised())
            {
                DIA_LOG_ERROR("BGFX", "Canvas3D::InitPostProcessStack: canvas is not initialised");
                return false;
            }
            if (!mPostStackProgram)
            {
                mPostStackProgram = new Dia::Bgfx::ShaderProgram();
                if (!mPostStackProgram->LoadFromPath(GetShaderRoot(), BackendDirName(), "3d/vs_post_composite.bin", "3d/fs_post_stack.bin"))
                {
                    DIA_LOG_ERROR("BGFX", "Canvas3D::InitPostProcessStack: failed to load the post stack composite shader");
                    delete mPostStackProgram;
                    mPostStackProgram = nullptr;
                    return false;
                }
            }
            if (!stack.Init(mPostStackProgram))
                return false;
            mPostStackRegistered = true;
            return true;
        }

        void Canvas3D::SetSceneTarget(Dia::Bgfx::RenderTarget* target)
        {
            mSceneTarget = target;
            mWarnedUnusableSceneTarget = false;
        }

        void Canvas3D::OnBgfxFrameSubmitted(uint32_t frameNumber)
        {
            if (mSceneTarget != nullptr)
                mSceneTarget->OnFrameSubmitted(frameNumber);
            if (mPostOutputTarget != nullptr)
                mPostOutputTarget->OnFrameSubmitted(frameNumber);
        }

        Dia::Bgfx::RenderTarget* Canvas3D::GetSceneTarget() const
        {
            return mSceneTarget;
        }

        void Canvas3D::SetMetrics(Dia::Observation::Metric::Gauge* meshDrawCalls,
                                   Dia::Observation::Metric::Gauge* gpuMeshCount)
        {
            mMetricMeshDrawCalls = meshDrawCalls;
            mMetricGpuMeshCount  = gpuMeshCount;
        }

        Dia::Observation::Health::HealthReporterBase& Canvas3D::GetHealthReporter()
        {
            return mHealthReporter;
        }

        const char* Canvas3D::BackendDirName() const
        {
            switch (GetRendererType())
            {
                case Dia::Bgfx::RendererType::Direct3D11: return "dx11";
                case Dia::Bgfx::RendererType::Direct3D12: return "dx12";
                case Dia::Bgfx::RendererType::Vulkan:     return "vulkan";
                default:                                  return "dx11";
            }
        }

        bool Canvas3D::InitSpriteRenderer(SpriteInstanceRenderer& renderer)
        {
            if (!IsInitialised())
            {
                DIA_LOG_ERROR("BGFX", "Canvas3D::InitSpriteRenderer: canvas is not initialised");
                return false;
            }
            return renderer.InitGpu(GetShaderRoot(), BackendDirName());
        }

        bool Canvas3D::InitInstancedMeshRenderer(InstancedMeshRenderer& renderer)
        {
            if (!IsInitialised())
            {
                DIA_LOG_ERROR("BGFX", "Canvas3D::InitInstancedMeshRenderer: canvas is not initialised");
                return false;
            }
            renderer.SetDependencies(mMeshGpuCache, mMaterialRegistry, mMeshHandler, mMeshRenderer);
            return renderer.InitGpu(GetShaderRoot(), BackendDirName());
        }

        bool Canvas3D::InitHeightfieldMesh(HeightfieldMesh& mesh)
        {
            if (!IsInitialised())
            {
                DIA_LOG_ERROR("BGFX", "Canvas3D::InitHeightfieldMesh: canvas is not initialised");
                return false;
            }
            return mesh.InitGpu(GetShaderRoot(), BackendDirName());
        }

        void Canvas3D::Init3DPrograms()
        {
            const char* root    = GetShaderRoot();
            const char* backend = BackendDirName();

            mMeshProgram = new Dia::Bgfx::ShaderProgram();
            if (!mMeshProgram->LoadFromPath(root, backend, "3d/vs_mesh.bin", "3d/fs_mesh.bin"))
            {
                DIA_LOG_WARNING("DiaBgfx3D", "Canvas3D::Init3DPrograms — failed to load mesh shader");
                mHealthReporter.SetDegraded(Dia::Core::StringCRC("mesh_shader_load_failed"));
            }

            mShadowProgram = new Dia::Bgfx::ShaderProgram();
            if (!mShadowProgram->LoadFromPath(root, backend, "3d/vs_shadow_caster.bin", "3d/fs_shadow_caster.bin"))
            {
                DIA_LOG_WARNING("DiaBgfx3D", "Canvas3D::Init3DPrograms — failed to load shadow_caster shader");
                mHealthReporter.SetDegraded(Dia::Core::StringCRC("shadow_shader_load_failed"));
            }

            // Register default material
            Dia::Bgfx3D::MaterialDescriptor def;
            def.id               = Dia::Core::StringCRC("default_3d");
            def.program          = mMeshProgram;
            def.baseColourRGBA   = 0xCCCCCCFFu;
            def.albedoTexture    = 0xFFFFu;
            def.normalMapTexture = 0xFFFFu;
            def.ormTexture       = 0xFFFFu;
            mMaterialRegistry->Register(def);

            // Create renderers now that bgfx is initialised — their ctors call
            // bgfx::createUniform / bgfx::createTexture2D, which require a live context.
            if (!mShadowRenderer)
                mShadowRenderer = new ShadowRenderer(mShadowViewId, mMeshGpuCache);
            mShadowRenderer->SetProgram(mShadowProgram);

            if (!mMeshRenderer && mMeshHandler)
            {
                mMeshRenderer = new MeshRenderer(mMeshViewId, mMeshGpuCache,
                                                 mMaterialRegistry, mMeshHandler);
                mMeshRenderer->InitUniforms();
            }

            mDebug3DProgram = new Dia::Bgfx::ShaderProgram();
            if (!mDebug3DProgram->LoadFromPath(root, backend, "3d/vs_debug3d.bin", "3d/fs_debug3d.bin"))
            {
                DIA_LOG_WARNING("DiaBgfx3D", "Canvas3D::Init3DPrograms — failed to load debug3d shader");
                mHealthReporter.SetDegraded(Dia::Core::StringCRC("debug3d_shader_load_failed"));
            }
            mDebugGeometry3DRenderer = new DebugGeometry3DRenderer(mDebug3DViewId, mDebug3DProgram);

            m3DInitialised = true;
            mHealthReporter.SetOK();

            // After SetOK so a failed present load leaves the reporter degraded.
            // Scene-target present uses the cooked sprite pair (textured full-screen quad).
            mPresentProgram = new Dia::Bgfx::ShaderProgram();
            if (!mPresentProgram->Load(root, backend, "sprite", "sprite") || !mPresent.Init(mPresentProgram))
            {
                DIA_LOG_WARNING("DiaBgfx3D", "Canvas3D::Init3DPrograms — failed to load scene present shader; scene target will not be presented");
                mHealthReporter.SetDegraded(Dia::Core::StringCRC("present_shader_load_failed"));
            }

            // Post passes: cooked identity composite ("post/composite"). A failure only disables
            // the passes (the scene colour is presented unchanged).
            mPostCompositeProgram = new Dia::Bgfx::ShaderProgram();
            if (!mPostCompositeProgram->LoadFromPath(root, backend, "3d/vs_post_composite.bin", "3d/fs_post_composite.bin")
                || !mPostRunner.Init()
                || !mPostRunner.RegisterProgram(Dia::Core::StringCRC("post/composite"), mPostCompositeProgram))
            {
                DIA_LOG_WARNING("BGFX", "Canvas3D::Init3DPrograms - failed to set up post passes; post passes will not run");
                mHealthReporter.SetDegraded(Dia::Core::StringCRC("post_shader_load_failed"));
            }
            DIA_LOG_INFO("DiaBgfx3D", "Canvas3D::Init3DPrograms complete (backend=%s)", backend);
        }

        void Canvas3D::ProcessFrame(const Dia::Graphics3D::FrameData3D& frameData)
        {
            DIA_TRACE_ZONE("canvas3d.process_frame", ::Dia::Observation::Trace::Category::kDiaGraphics);

            if (!mMeshRenderer)
            {
                DIA_LOG_DEBUG("DiaBgfx3D", "Canvas3D::ProcessFrame — no MeshRenderer (handler not yet set)");
                Dia::Bgfx::Canvas::ProcessFrame(static_cast<const Dia::Graphics::FrameData&>(frameData));
                return;
            }

            // FrameData3D inherits Mesh3DFrameData — cast to access 3D draw commands.
            const Dia::Graphics3D::Mesh3DFrameData& mesh3d =
                static_cast<const Dia::Graphics3D::Mesh3DFrameData&>(frameData);

            // Upload camera to mesh view. Must happen before any draw submissions
            // on this view; bgfx latches the transform at submit time.
            {
                const Dia::Graphics3D::Camera3D& cam = mesh3d.GetCamera();
                float viewMtx[16], projMtx[16];
                cam.view.GetColumnMajor(viewMtx);
                cam.projection.GetColumnMajor(projMtx);
                bgfx::setViewTransform(mMeshViewId, viewMtx, projMtx);

                const Dia::Maths::Vector2D& sz = GetCanvasSize();
                uint16_t w = static_cast<uint16_t>(sz.X());
                uint16_t h = static_cast<uint16_t>(sz.Y());
                if (w == 0) w = 1280;
                if (h == 0) h = 720;
                bgfx::setViewRect(mMeshViewId, 0, 0, w, h);
                // Color already cleared by kBackgroundClearViewId (view 0). Only reset depth.
                bgfx::setViewClear(mMeshViewId, BGFX_CLEAR_DEPTH, 0x303030FF, 1.0f, 0);
            }

            // 1. Shadow pass
            if (mShadowRenderer && mMeshHandler)
                mShadowRenderer->RenderShadowMap(mesh3d, mMeshHandler);

            // 2. Static mesh pass
            if (mMeshRenderer)
            {
                MeshPassLighting lighting{};

                // Ambient from frame data (game-controlled).
                {
                    const auto& amb = mesh3d.GetAmbientLight();
                    lighting.ambient[0] = static_cast<float>(amb.colour.R()) / 255.0f;
                    lighting.ambient[1] = static_cast<float>(amb.colour.G()) / 255.0f;
                    lighting.ambient[2] = static_cast<float>(amb.colour.B()) / 255.0f;
                    lighting.ambient[3] = amb.intensity;
                }

                const auto& dirLights = mesh3d.GetDirectionalLights();
                const unsigned int lightCount = dirLights.Size();
                if (lightCount > 0)
                {
                    if (lightCount > static_cast<unsigned int>(MeshPassLighting::kMaxDirLights))
                        DIA_LOG_WARNING("DiaBgfx3D", "Canvas3D: %u directional lights submitted but max is %d — excess ignored", lightCount, MeshPassLighting::kMaxDirLights);

                    const unsigned int packCount = lightCount < static_cast<unsigned int>(MeshPassLighting::kMaxDirLights)
                        ? lightCount : static_cast<unsigned int>(MeshPassLighting::kMaxDirLights);

                    for (unsigned int li = 0; li < packCount; ++li)
                    {
                        const auto& dl   = dirLights[li];
                        const int   base = static_cast<int>(li) * 4;

                        lighting.dirLightDir[base + 0] = dl.direction.X();
                        lighting.dirLightDir[base + 1] = dl.direction.Y();
                        lighting.dirLightDir[base + 2] = dl.direction.Z();
                        lighting.dirLightDir[base + 3] = 0.0f;

                        lighting.dirLightColour[base + 0] = static_cast<float>(dl.colour.R()) / 255.0f;
                        lighting.dirLightColour[base + 1] = static_cast<float>(dl.colour.G()) / 255.0f;
                        lighting.dirLightColour[base + 2] = static_cast<float>(dl.colour.B()) / 255.0f;
                        lighting.dirLightColour[base + 3] = dl.intensity;
                    }
                }
                else
                {
                    // No light in scene — use a default overhead sun in slot 0; rest stay zeroed.
                    lighting.dirLightDir[0]    = 0.0f;
                    lighting.dirLightDir[1]    = 1.0f; // pointing up == coming from above
                    lighting.dirLightDir[2]    = 0.0f;
                    lighting.dirLightDir[3]    = 0.0f;
                    lighting.dirLightColour[0] = 1.0f;
                    lighting.dirLightColour[1] = 1.0f;
                    lighting.dirLightColour[2] = 1.0f;
                    lighting.dirLightColour[3] = 1.0f;
                }

                if (mShadowRenderer)
                {
                    lighting.shadowTexture = mShadowRenderer->GetShadowTexture();
                    mShadowRenderer->GetLightViewProj(lighting.lightViewProj);
                }
                else
                {
                    lighting.shadowTexture = bgfx::kInvalidHandle;
                }

                // Extract camera world position from the view matrix (row-major rigid-body).
                // view = [R | -R*eye], so eye = -(R^T * t) where t = view.m[3][0..2].
                {
                    const Dia::Maths::Matrix44& view = mesh3d.GetCamera().view;
                    lighting.cameraPos[0] = -(view.m[0][0] * view.m[3][0] + view.m[1][0] * view.m[3][1] + view.m[2][0] * view.m[3][2]);
                    lighting.cameraPos[1] = -(view.m[0][1] * view.m[3][0] + view.m[1][1] * view.m[3][1] + view.m[2][1] * view.m[3][2]);
                    lighting.cameraPos[2] = -(view.m[0][2] * view.m[3][0] + view.m[1][2] * view.m[3][1] + view.m[2][2] * view.m[3][2]);
                    lighting.cameraPos[3] = 0.0f;
                }

                mLastMeshLighting = lighting;
                mMeshRenderer->Draw(mesh3d, lighting);

                if (mMetricMeshDrawCalls)
                    mMetricMeshDrawCalls->Set(static_cast<double>(mesh3d.GetMeshDraws().Size()));
                if (mMetricGpuMeshCount)
                    mMetricGpuMeshCount->Set(static_cast<double>(mMeshGpuCache->GetResidentCount()));
            }

            // 3. SkinnedMeshRenderer — wired when DiaSkinning3D ships

            // 3b. 3D debug geometry overlay
            if (mDebugGeometry3DRenderer)
            {
                const Dia::Graphics3D::Camera3D& cam = mesh3d.GetCamera();
                const Dia::Graphics::DebugFrameData& dbg =
                    static_cast<const Dia::Graphics::DebugFrameData&>(frameData);
                mDebugGeometry3DRenderer->Draw(dbg, cam, GetCanvasSize());
            }

            // 4-7. Inherited 2D passes (sprite, debug, UI, ImGui).
            Dia::Bgfx::Canvas::ProcessFrame(static_cast<const Dia::Graphics::FrameData&>(frameData));
        }

        MaterialRegistry* Canvas3D::GetMaterialRegistry()
        {
            return mMaterialRegistry;
        }

        MeshGpuCache* Canvas3D::GetMeshGpuCache()
        {
            return mMeshGpuCache;
        }

        void Canvas3D::SetMeshHandler(Dia::Mesh3D::Mesh3DAssetHandler* handler)
        {
            // Must be called from RenderPU before the first StartFrame().
            // Init3DPrograms() (called on first StartFrame) creates MeshRenderer
            // using this pointer — if called after bgfx init it would be a data race.
            mMeshHandler = handler;

            if (handler)
            {
                MeshGpuCache* cache = mMeshGpuCache;
                handler->SetEvictCallback([cache](uint32_t assetId)
                {
                    cache->Evict(assetId);
                });
            }
        }

    } // namespace Bgfx3D
} // namespace Dia
