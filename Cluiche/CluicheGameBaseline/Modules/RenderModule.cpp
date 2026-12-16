#include "Modules/RenderModule.h"
#include "Modules/KernelModule.h"

#include <DiaAssetRuntime/Handlers/TextureHandler.h>
#include <DiaBgfx3D/Canvas3D.h>
#include <DiaGraphics3D/FrameData3D.h>
#include <DiaObservation/Log/DiaLog.h>
#include <DiaObservation/Session/SessionManager.h>
#include <DiaObservation/Capture/CaptureManager.h>
#include <DiaApplicationFlow/Application.h>
#include <DiaApplicationFlow/RegistrationMacrosV2.h>

#ifdef DIA_DEBUG
#include <DiaImGui/DiaImGuiManager.h>
#endif

namespace Cluiche { namespace AppFlow {

const Dia::Core::StringCRC SceneRenderModule::kTypeId("RenderModule");

SceneRenderModule::SceneRenderModule(const Dia::Core::StringCRC& instanceId)
    : Dia::ApplicationFlow::RenderModule(instanceId)
{}

Dia::ApplicationFlow::StartResult SceneRenderModule::DoStart()
{
    // RenderModule runs on the RenderPU dedicated thread, KernelModule runs on
    // MainPU. Wait (return kLoading) until the KernelCanvas service stream is
    // committed (framework commits it after KernelModule's DoStart registers it).
    if (!mCanvasService.IsAvailable())
    {
        return Dia::ApplicationFlow::StartResult::kLoading;
    }

    mCanvas = &mCanvasService.Get();

    // Attempt to get Canvas3D — valid when KernelModule created a Canvas3D (3D rendering enabled).
    mCanvas3D = static_cast<Dia::Bgfx3D::Canvas3D*>(mCanvas);

    if (mCanvas3D && mMeshHandlerService.IsAvailable())
        mCanvas3D->SetMeshHandler(&mMeshHandlerService.Get());

    // Unloaded textures are freed only once this thread holds a frame published after the unload
    // (frames carry raw ITexture*). Channel 0 = SimToRender, channel 1 = SimToRender3D.
    const auto frameSequences = [this]
    {
        return Dia::Core::FrameRetireQueue::Sequences{
            mFrameInput.GetWriteCount(), mFrame3DInput.GetWriteCount()};
    };
    if (mTextureHandlerService.IsAvailable())
        mTextureHandlerService.Get().SetFrameSequenceSource(frameSequences);
    // Meshes: freed and GPU-evicted here on the render thread (the GPU cache is render-thread only).
    if (mMeshHandlerService.IsAvailable())
        mMeshHandlerService.Get().SetFrameSequenceSource(frameSequences);

    DIA_LOG_INFO("Application", "RenderModule DoStart: canvas acquired");

    // Reset the cross-PU stop fence on every (re-)entry. KernelModule::DoStop
    // blocks until this flips back to true in our DoStop.
    KernelModule::SetRenderContextReleased(false);

    // Signal to DebugUIModule (same PU) that the render context is ready for ImGui.
    KernelModule::SetRenderContextActive(true);

    // VSync is configured via ICanvas::Settings at initialization time (in KernelModule).
    // No runtime SetVSync API exists on ICanvas; VSyncEnum::kEnable is the default.

    DIA_LOG_INFO("Application", "RenderModule DoStart exit");
    return Dia::ApplicationFlow::StartResult::kReady;
}

void SceneRenderModule::DoUpdate(const Dia::SimTime::RenderTimeContext& /*ctx*/)
{
    if (mCanvas == nullptr)
        return;

    // Issue any queued screen captures before the frame render (bgfx API thread required).
    auto* cm = Dia::Observation::SessionManager::GetActiveCaptureManager();
    if (cm) cm->RenderTick();

    // Try to fetch a 3D frame first.
    // Guard on ShouldRender3D() (mesh draws, or a camera supplied this frame): FrameStreamStore never clears hasData,
    // so after a 3D stage stops it writes a cleared flush frame (0 draws, no camera) and
    // FetchLatest() keeps returning it forever.  Without this guard rendered3D
    // stays true and the 2D path below is never taken.
    bool rendered3D = false;
    if (mCanvas3D != nullptr && mFrame3DInput.IsConnected())
    {
        // Write count read BEFORE the fetch: the frame fetched is at least this new.
        const uint64_t seq3D = mFrame3DInput.GetWriteCount();
        const Dia::Graphics3D::FrameData3D* frame3D = mFrame3DInput.FetchLatest();
        if (frame3D != nullptr && frame3D->ShouldRender3D())
        {
            mLastFrame3D.Copy(*frame3D);
            DrainRetiredAssets(1, seq3D);
            // StartFrame and EndFrame take FrameData& — FrameData3D IS-A FrameData
            mCanvas3D->StartFrame(mLastFrame3D);
            mCanvas3D->ProcessFrame(mLastFrame3D);
            mCanvas3D->EndFrame(mLastFrame3D);
            rendered3D = true;
        }
    }

    if (!rendered3D)
    {
        const uint64_t seq2D = mFrameInput.GetWriteCount();
        const Dia::Graphics::FrameData* frame = mFrameInput.FetchLatest();
        if (frame != nullptr)
        {
            // UICompositeModule is the sole SimToRender writer and always
            // publishes a complete, composited frame (scene + debug + UI), so
            // RenderModule can present it verbatim without any preservation
            // heuristics.
            mLastFrame = *frame;
            DrainRetiredAssets(0, seq2D);
        }
        mCanvas->RenderFrame(mLastFrame);
    }

    Dia::Graphics::RenderFence fence;
    fence.presentedFrame = ++mPresentCount;
    mFenceOutput.Write(fence, Dia::Core::TimeAbsolute::Zero());
}

Dia::ApplicationFlow::StopResult SceneRenderModule::DoStop()
{
    DIA_LOG_INFO("Application", "RenderModule DoStop entry");

    // Meshes: drain retired assets (evicting their GPU buffers) and drop the evict callback while
    // the GPU cache is still alive; it dies with the canvas below.
    if (mMeshHandlerService.IsAvailable())
        mMeshHandlerService.Get().Shutdown();

    // Shutdown TextureHandler on the render thread BEFORE bgfx::shutdown —
    // BgfxTextureHandle destructors call bgfx::destroy() which requires a live context.
    if (mTextureHandlerService.IsAvailable())
        mTextureHandlerService.Get().Shutdown();

#ifdef DIA_DEBUG
    // ImGui uses bgfx resources — shut it down before bgfx::shutdown().
    Dia::ImGui::Shutdown();
#endif

    // Call bgfx::shutdown() on the render thread (the thread that called bgfx::init).
    // This clears Canvas::mInitialised so KernelModule::DoStop can safely delete it.
    if (mCanvas != nullptr)
    {
        mCanvas->Shutdown();
        mCanvas = nullptr;
    }

    // Release the cross-PU stop fence. KernelModule::DoStop has been returning
    // kStopping waiting for this — once observed, it tears the window down on
    // MainPU. Must be the very last thing in DoStop, after bgfx is shut down and
    // we no longer touch any window-owned resource.
    KernelModule::SetRenderContextReleased(true);

    DIA_LOG_INFO("Application", "RenderModule DoStop exit");
    return Dia::ApplicationFlow::StopResult::kDone;
}

void SceneRenderModule::DrainRetiredAssets(unsigned channel, uint64_t seqReadBeforeFetch)
{
    if (mTextureHandlerService.IsAvailable())
        mTextureHandlerService.Get().DrainRetired(channel, seqReadBeforeFetch);
    if (mMeshHandlerService.IsAvailable())
        mMeshHandlerService.Get().DrainRetired(channel, seqReadBeforeFetch);
}

void SceneRenderModule::OnConnectStreams(Dia::ApplicationFlow::Application& app)
{
    mFrameInput.Connect(app);
    mFrame3DInput.Connect(app);
    mFenceOutput.Connect(app);
    mCanvasService.Connect(app);
    mTextureHandlerService.Connect(app);
    mMeshHandlerService.Connect(app);
}

} } // namespace Cluiche::AppFlow

namespace { using RenderModule_ = Cluiche::AppFlow::SceneRenderModule; }
DIA_MODULE(RenderModule_);
DIA_DESCRIBE(RenderModule_::kTypeId, "Submits draw calls each frame using the bgfx canvas; consumes scene and camera FrameStreams.");
