#include "Modules/TestStages/RenderTarget3DRenderModule.h"

#include "Modules/KernelModule.h"
#include <DiaApplicationFlow/Application.h>
#include <DiaApplicationFlow/RegistrationMacrosV2.h>
#include <DiaBgfx/Resources/RenderTarget.h>
#include <DiaBgfx3D/Canvas3D.h>
#include <DiaBgfx3D/RenderPipeline.h>
#include <DiaCore/Time/TimeAbsolute.h>
#include <DiaMaths/Vector/Vector2D.h>
#include <DiaObservation/Capture/DiaCapture.h>
#include <DiaObservation/Log/DiaLog.h>

#include <cstdio>
#include <cstdlib>
#include <string>
#include <windows.h>

namespace CluicheTest {

namespace {
    struct Size { uint16_t w, h; };
    // Ten resizes; 960x540 and 1100x620 repeat so a repeated size can be compared for ByteSize stability.
    constexpr Size kResizes[] = {
        {960, 540}, {1100, 620}, {800, 450}, {960, 540}, {1000, 560},
        {640, 360}, {1100, 620}, {960, 540}, {900, 506}, {1200, 675},
    };
    constexpr unsigned kResizeCount = sizeof(kResizes) / sizeof(kResizes[0]);
    constexpr unsigned kSettleTicks = 20;   // frames of the stage's 3D output before a read / capture
    constexpr unsigned kResizeTicks = 4;
    constexpr unsigned kCaptureTicks = 8;   // frames to let a backbuffer capture finish before changing state
    constexpr unsigned kReadTimeout = 60;

    std::string RunDirPath(const char* name)
    {
        char exePath[512] = {};
        GetModuleFileNameA(nullptr, exePath, sizeof(exePath) - 1);
        char* lastSlash = strrchr(exePath, '\\');
        if (!lastSlash) lastSlash = strrchr(exePath, '/');
        if (lastSlash) *(lastSlash + 1) = '\0';
        char path[768];
        snprintf(path, sizeof(path), "%s../../../../out/CluicheTest/captures/run/%s", exePath, name);
        return path;
    }
}

const Dia::Core::StringCRC RenderTarget3DRenderModule::kTypeId("RenderTarget3DRenderModule");

RenderTarget3DRenderModule::RenderTarget3DRenderModule(const Dia::Core::StringCRC& instanceId)
    : RenderModule(instanceId)
{}

RenderTarget3DRenderModule::~RenderTarget3DRenderModule() { delete mTarget; }

RenderTarget3DRenderModule::Rgba RenderTarget3DRenderModule::Pixel(const std::vector<uint8_t>& buf, int x, int y) const
{
    const size_t i = (static_cast<size_t>(y) * mStartW + static_cast<size_t>(x)) * 4u;
    Rgba p;
    if (i + 3 < buf.size()) { p.r = buf[i]; p.g = buf[i + 1]; p.b = buf[i + 2]; p.a = buf[i + 3]; }
    return p;
}

bool RenderTarget3DRenderModule::Near(const Rgba& a, const Rgba& b, int tol) const
{
    return std::abs(int(a.r) - int(b.r)) <= tol && std::abs(int(a.g) - int(b.g)) <= tol
        && std::abs(int(a.b) - int(b.b)) <= tol;
}

Dia::ApplicationFlow::StartResult RenderTarget3DRenderModule::DoStart()
{
    if (!mCanvasService.IsAvailable())
        return Dia::ApplicationFlow::StartResult::kLoading;
    mCanvas3D = static_cast<Dia::Bgfx3D::Canvas3D*>(&mCanvasService.Get());
    mPhase = Phase::WaitCanvas;
    mPhaseTicks = 0;
    mResult = RenderTarget3DResult{};
    return Dia::ApplicationFlow::StartResult::kReady;
}

void RenderTarget3DRenderModule::Publish()
{
    mResult.phase = static_cast<uint32_t>(mPhase);
    mResultOutput.Write(mResult, Dia::Core::TimeAbsolute::Zero());
}

void RenderTarget3DRenderModule::DoUpdate(const Dia::SimTime::RenderTimeContext& /*ctx*/)
{
    if (!mCanvas3D || mPhase == Phase::Done)
        return;
    ++mPhaseTicks;
    // Every tick (not only on completion) so the stage sees altLook / phase changes.
    mResult.altLook = (mPhase == Phase::SettleNoPresent || mPhase == Phase::ReadB);
    Publish();

    auto failCheck = [this](const char* what)
    {
        DIA_LOG_ERROR("CluicheTest", "RenderTarget3D FAIL: %s", what);
        mResult.failed = true;
    };

    switch (mPhase)
    {
    case Phase::WaitCanvas:
    {
        if (!mCanvas3D->IsInitialised() || mPhaseTicks < 10)
            return;
        // The canvas size equals the window size KernelModule initialised it with (published atomically).
        mStartW = static_cast<uint16_t>(Cluiche::AppFlow::KernelModule::GetWindowWidth());
        mStartH = static_cast<uint16_t>(Cluiche::AppFlow::KernelModule::GetWindowHeight());
        mTarget = new Dia::Bgfx::RenderTarget();
        Dia::Bgfx::RenderTargetDesc desc;
        desc.width = mStartW;
        desc.height = mStartH;
        if (!mTarget->Create(desc))
        {
            failCheck("RenderTarget::Create failed");
            mPhase = Phase::Done;
            Publish();
            return;
        }
        mStartBytes = mTarget->ByteSize();
        mCanvas3D->SetPresentSceneTarget(true);
        mCanvas3D->SetSceneTarget(mTarget);
        DIA_LOG_INFO("CluicheTest", "RenderTarget3D: scene target %ux%u created, %llu bytes",
            mStartW, mStartH, static_cast<unsigned long long>(mStartBytes));
        mPhase = Phase::SettlePresent;
        mPhaseTicks = 0;
        return;
    }
    case Phase::SettlePresent:
        if (mPhaseTicks < kSettleTicks)
            return;
        mReadBuf.assign(static_cast<size_t>(mStartW) * mStartH * 4u, 0);
        mTicket = mTarget->ReadColour(mReadBuf.data(), mReadBuf.size());
        if (mTicket == 0) { failCheck("ReadColour A returned 0"); mPhase = Phase::Done; Publish(); return; }
        DIA_CAPTURE("RT3D_present_on", "present-on");
        mPhase = Phase::ReadA;
        mPhaseTicks = 0;
        return;
    case Phase::ReadA:
    {
        if (!mTarget->IsReadReady(mTicket))
        {
            if (mPhaseTicks > kReadTimeout) { failCheck("read A never became ready"); mPhase = Phase::Done; Publish(); }
            return;
        }
        const int cx = mStartW / 2, cy = mStartH / 2;
        mMeshA  = Pixel(mReadBuf, cx + kMeshProbeDx, cy);
        mClearA = Pixel(mReadBuf, mStartW - kClearProbeDx, cy);
        const Rgba corner = Pixel(mReadBuf, 8, 8);
        const Rgba centre = Pixel(mReadBuf, cx, cy);
        DIA_LOG_INFO("CluicheTest", "RenderTarget3D A: mesh(%u,%u,%u,%u) clear(%u,%u,%u,%u) corner(%u,%u,%u) centre(%u,%u,%u)",
            mMeshA.r, mMeshA.g, mMeshA.b, mMeshA.a, mClearA.r, mClearA.g, mClearA.b, mClearA.a,
            corner.r, corner.g, corner.b, centre.r, centre.g, centre.b);
        const bool meshDiffers = !Near(mMeshA, mClearA, 12);
        const bool clearUniform = Near(mClearA, corner, 2);
        const bool centreIsMesh = Near(centre, mMeshA, 40);
        mResult.redirectOk = meshDiffers && clearUniform && centreIsMesh;
        if (!mResult.redirectOk) failCheck("redirect: scene target does not hold mesh colour on clear background");

        // Stop presenting: the backbuffer must stop showing the scene while the target keeps it.
        mCanvas3D->SetPresentSceneTarget(false);
        mPhase = Phase::SettleNoPresent;
        mPhaseTicks = 0;
        return;
    }
    case Phase::SettleNoPresent:
        if (mPhaseTicks < kSettleTicks)
            return;
        mReadBuf.assign(static_cast<size_t>(mStartW) * mStartH * 4u, 0);
        mTicket = mTarget->ReadColour(mReadBuf.data(), mReadBuf.size());
        if (mTicket == 0) { failCheck("ReadColour B returned 0"); mPhase = Phase::Done; Publish(); return; }
        DIA_CAPTURE("RT3D_present_off", "present-off");
        mPhase = Phase::ReadB;
        mPhaseTicks = 0;
        return;
    case Phase::ReadB:
    {
        if (!mTarget->IsReadReady(mTicket))
        {
            if (mPhaseTicks > kReadTimeout) { failCheck("read B never became ready"); mPhase = Phase::Done; Publish(); }
            return;
        }
        const int cx = mStartW / 2, cy = mStartH / 2;
        mMeshB  = Pixel(mReadBuf, cx + kMeshProbeDx, cy);
        mClearB = Pixel(mReadBuf, mStartW - kClearProbeDx, cy);
        DIA_LOG_INFO("CluicheTest", "RenderTarget3D B (present off): mesh(%u,%u,%u) clear(%u,%u,%u)",
            mMeshB.r, mMeshB.g, mMeshB.b, mClearB.r, mClearB.g, mClearB.b);
        // The target keeps rendering the (alternate-look) mesh: different from the normal look, different
        // from the clear colour, same clear colour as before.
        mResult.noPresentOk = !Near(mMeshB, mMeshA, 12) && !Near(mMeshB, mClearB, 12) && Near(mClearB, mClearA, 2);
        if (!mResult.noPresentOk) failCheck("present off: scene target does not hold the alternate-look mesh");

        mCanvas3D->SetPresentSceneTarget(true);
        mPhase = Phase::Resizing;
        mPhaseTicks = 0;
        mResizeIdx = 0;
        mResizeApplied = false;
        mResult.resizeOk = true;
        mResult.bytesOk = true;
        return;
    }
    case Phase::Resizing:
    {
        if (!mResizeApplied)
        {
            const Size& s = (mResizeIdx < kResizeCount) ? kResizes[mResizeIdx] : Size{ mStartW, mStartH };
            mCanvas3D->SetCanvasSize(Dia::Maths::Vector2D(static_cast<float>(s.w), static_cast<float>(s.h)));
            mResizeApplied = true;
            mPhaseTicks = 0;
            return;
        }
        if (mPhaseTicks < kResizeTicks)
            return;
        const Size& s = (mResizeIdx < kResizeCount) ? kResizes[mResizeIdx] : Size{ mStartW, mStartH };
        const bool tracked = mTarget->Width() == s.w && mTarget->Height() == s.h;
        const uint64_t bytes = mTarget->ByteSize();
        DIA_LOG_INFO("CluicheTest", "RenderTarget3D resize %u -> %ux%u: target %ux%u bytes=%llu",
            mResizeIdx, s.w, s.h, mTarget->Width(), mTarget->Height(), static_cast<unsigned long long>(bytes));
        if (!tracked) { mResult.resizeOk = false; failCheck("target size did not track the canvas size"); }
        if (bytes != uint64_t(s.w) * s.h * 8u) { mResult.bytesOk = false; failCheck("ByteSize != w*h*(4 colour + 4 depth)"); }
        if (s.w == 960 && s.h == 540)
        {
            if (mBytesAtSize[0] == 0) mBytesAtSize[0] = bytes;
            else if (mBytesAtSize[0] != bytes) { mResult.bytesOk = false; failCheck("ByteSize differs for a repeated size (960x540)"); }
        }
        if (s.w == 1100 && s.h == 620)
        {
            if (mBytesAtSize[1] == 0) mBytesAtSize[1] = bytes;
            else if (mBytesAtSize[1] != bytes) { mResult.bytesOk = false; failCheck("ByteSize differs for a repeated size (1100x620)"); }
        }
        mResizeApplied = false;
        if (mResizeIdx < kResizeCount)
        {
            ++mResizeIdx;
            ++mResult.resizes;
            return;
        }
        // Back at the start size: the target must be exactly what it was before any resize.
        if (bytes != mStartBytes) { mResult.bytesOk = false; failCheck("ByteSize after returning to start size differs"); }
        mPhase = Phase::SettleAfter;
        mPhaseTicks = 0;
        return;
    }
    case Phase::SettleAfter:
        if (mPhaseTicks < kSettleTicks)
            return;
        mReadBuf.assign(static_cast<size_t>(mStartW) * mStartH * 4u, 0);
        mTicket = mTarget->ReadColour(mReadBuf.data(), mReadBuf.size());
        if (mTicket == 0) { failCheck("ReadColour C returned 0"); mPhase = Phase::Done; Publish(); return; }
        DIA_CAPTURE("RT3D_after_resize", "after-resize");
        mPhase = Phase::ReadC;
        mPhaseTicks = 0;
        return;
    case Phase::ReadC:
    {
        if (!mTarget->IsReadReady(mTicket))
        {
            if (mPhaseTicks > kReadTimeout) { failCheck("read C never became ready"); mPhase = Phase::Done; Publish(); }
            return;
        }
        const int cx = mStartW / 2, cy = mStartH / 2;
        mMeshC  = Pixel(mReadBuf, cx + kMeshProbeDx, cy);
        mClearC = Pixel(mReadBuf, mStartW - kClearProbeDx, cy);
        DIA_LOG_INFO("CluicheTest", "RenderTarget3D C (after %u resizes): mesh(%u,%u,%u) clear(%u,%u,%u)",
            mResult.resizes, mMeshC.r, mMeshC.g, mMeshC.b, mClearC.r, mClearC.g, mClearC.b);
        mResult.afterOk = Near(mMeshC, mMeshA, 2) && Near(mClearC, mClearA, 2);
        if (!mResult.afterOk) failCheck("after resizes: scene target differs from before");
        if (mResult.resizes != kResizeCount) failCheck("did not perform all resizes");

        // Post-pass GPU path (Feature F): baseline, one enabled post/composite pass, exposure 0.5, pass off.
        mResult.passOk = true;
        mPassCaptured = false;
        mPhase = Phase::PassBase;
        mPhaseTicks = 0;
        return;
    }
    case Phase::PassBase:
    case Phase::PassOn:
    case Phase::PassHalf:
    case Phase::PassOff:
    {
        static const char* const kPassJson =
            R"({"layers":["shadow","opaque","decal","cutout","particles","translucent","post","debug3d","ui"],)"
            R"("passes":[{"id":"composite","program":"post/composite","inputs":["scene.colour","scene.depth"],"params":"composite"}],)"
            R"("paramSets":{"composite":{}}})";
        const Dia::Core::StringCRC passId("composite");
        Dia::Bgfx3D::RenderPipeline& pipeline = mCanvas3D->GetRenderPipeline();
        const char* tag = mPhase == Phase::PassBase ? "RT3D_pass_base"
                        : mPhase == Phase::PassOn   ? "RT3D_pass_on"
                        : mPhase == Phase::PassHalf ? "RT3D_pass_half" : "RT3D_pass_off";
        if (mPhaseTicks == 1 && !mPassCaptured)
        {
            if (mPhase == Phase::PassOn)
            {
                // Load the pipeline with ONE enabled pass; exposure defaults to 1.0 (identity).
                if (!pipeline.LoadFromString(kPassJson) || pipeline.PassCount() != 1 || !pipeline.IsPassEnabled(passId))
                { mResult.passOk = false; failCheck("post pass: pipeline load / enable failed"); }
            }
            else if (mPhase == Phase::PassHalf)
            {
                Dia::Bgfx3D::PostCompositeParams p;
                p.exposure = 0.5f;
                if (!pipeline.SetPassParams(Dia::Core::StringCRC("composite"), p))
                { mResult.passOk = false; failCheck("post pass: SetPassParams(composite) failed"); }
            }
            else if (mPhase == Phase::PassOff)
            {
                if (!pipeline.SetPassEnabled(passId, false) || pipeline.IsPassEnabled(passId))
                { mResult.passOk = false; failCheck("post pass: SetPassEnabled(false) failed"); }
            }
        }
        if (!mPassCaptured)
        {
            if (mPhaseTicks >= kSettleTicks + 1)
            {
                DIA_CAPTURE(tag, tag);
                mPassCaptured = true;
                mPhaseTicks = 0;
            }
            return;
        }
        if (mPhaseTicks < kCaptureTicks)
            return;
        mPassCaptured = false;
        mPhaseTicks = 0;
        if (mPhase == Phase::PassBase) { mPhase = Phase::PassOn; return; }
        if (mPhase == Phase::PassOn)   { mPhase = Phase::PassHalf; return; }
        if (mPhase == Phase::PassHalf) { mPhase = Phase::PassOff; return; }

        WriteProbes();
        mResult.finished = true;
        DIA_LOG_INFO("CluicheTest",
            "RenderTarget3D RESULT redirect=%d noPresent=%d resize=%d bytes=%d after=%d resizes=%u pass=%d failed=%d",
            mResult.redirectOk, mResult.noPresentOk, mResult.resizeOk, mResult.bytesOk, mResult.afterOk,
            mResult.resizes, mResult.passOk, mResult.failed);
        mPhase = Phase::Done;
        Publish();
        return;
    }
    case Phase::Done:
        return;
    }
}

void RenderTarget3DRenderModule::WriteProbes() const
{
    const std::string path = RunDirPath("RenderTarget3D_probes.json");
    FILE* f = nullptr;
    if (fopen_s(&f, path.c_str(), "wb") != 0 || !f)
    {
        DIA_LOG_WARNING("CluicheTest", "RenderTarget3D: cannot write %s", path.c_str());
        return;
    }
    auto rgb = [](const Rgba& c) { return std::string("[") + std::to_string(c.r) + "," + std::to_string(c.g) + "," + std::to_string(c.b) + "]"; };
    fprintf(f, "{\n  \"width\": %u, \"height\": %u,\n  \"mesh_probe\": [%d, %d], \"clear_probe\": [%d, %d], \"centre\": [%d, %d],\n",
        mStartW, mStartH, mStartW / 2 + kMeshProbeDx, mStartH / 2, mStartW - kClearProbeDx, mStartH / 2, mStartW / 2, mStartH / 2);
    fprintf(f, "  \"target_mesh\": %s, \"target_clear\": %s,\n", rgb(mMeshA).c_str(), rgb(mClearA).c_str());
    fprintf(f, "  \"target_mesh_present_off\": %s, \"target_mesh_after\": %s,\n", rgb(mMeshB).c_str(), rgb(mMeshC).c_str());
    fprintf(f, "  \"redirect_ok\": %s, \"no_present_ok\": %s, \"resize_ok\": %s, \"bytes_ok\": %s, \"after_ok\": %s, \"pass_ok\": %s, \"resizes\": %u\n}\n",
        mResult.redirectOk ? "true" : "false", mResult.noPresentOk ? "true" : "false", mResult.resizeOk ? "true" : "false",
        mResult.bytesOk ? "true" : "false", mResult.afterOk ? "true" : "false", mResult.passOk ? "true" : "false", mResult.resizes);
    fclose(f);
}

void RenderTarget3DRenderModule::Teardown()
{
    if (mCanvas3D)
    {
        mCanvas3D->GetRenderPipeline().SetDefault();   // drop the post pass loaded by the pass phases
        mCanvas3D->SetSceneTarget(nullptr);
        mCanvas3D->SetPresentSceneTarget(true);
        // Leave the canvas at the size it had when the stage started.
        if (mStartW != 0)
            mCanvas3D->SetCanvasSize(Dia::Maths::Vector2D(static_cast<float>(mStartW), static_cast<float>(mStartH)));
    }
    if (mTarget)
    {
        mTarget->Destroy();
        delete mTarget;
        mTarget = nullptr;
    }
}

Dia::ApplicationFlow::StopResult RenderTarget3DRenderModule::DoStop()
{
    Teardown();
    mCanvas3D = nullptr;
    // Clear the published result so the next entry does not see a stale value.
    mResult = RenderTarget3DResult{};
    mResultOutput.Write(mResult, Dia::Core::TimeAbsolute::Zero());
    return Dia::ApplicationFlow::StopResult::kDone;
}

void RenderTarget3DRenderModule::OnConnectStreams(Dia::ApplicationFlow::Application& app)
{
    mResultOutput.Connect(app);
    mCanvasService.Connect(app);
}

} // namespace CluicheTest

namespace { using RenderTarget3DRenderModule_ = CluicheTest::RenderTarget3DRenderModule; using RenderTarget3DResult_ = CluicheTest::RenderTarget3DResult; }
DIA_MODULE(RenderTarget3DRenderModule_);
DIA_STREAM_TYPE(RenderTarget3DResult_);
DIA_DESCRIBE(RenderTarget3DRenderModule_::kTypeId, "Drives the Canvas3D scene render target for RenderTarget3DTestStage.");
