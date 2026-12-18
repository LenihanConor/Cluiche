#include "Modules/TestStages/RenderTarget3DRenderModule.h"

#include "Modules/KernelModule.h"
#include <DiaApplicationFlow/Application.h>
#include <DiaApplicationFlow/RegistrationMacrosV2.h>
#include <DiaBgfx/Resources/BgfxTextureHandle.h>
#include <DiaBgfx/Resources/RenderTarget.h>
#include <DiaBgfx3D/Canvas3D.h>
#include <DiaBgfx3D/RenderPipeline.h>
#include <DiaBgfx3D/PostProcessStack.h>
#include <DiaBgfx3D/MeshInstanceMath.h>
#include <DiaObservation/Metric/Gauge.h>
#include <DiaGraphics3D/Camera3D.h>
#include <DiaMaths/Core/Angle.h>
#include <DiaMaths/Vector/Vector3D.h>
#include <DiaCore/Time/TimeAbsolute.h>
#include <DiaMaths/Vector/Vector2D.h>
#include <DiaObservation/Capture/DiaCapture.h>
#include <DiaObservation/Log/DiaLog.h>
#include <DiaObservation/Metric/MetricRegistry.h>

#include <climits>
#include <cmath>
#include <cstdio>
#include <algorithm>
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

    // Sprite scene constants (Instanced Sprites E2E). Layout is in pixels relative to the canvas centre at 720p.
    constexpr float    kTan30 = 0.57735027f;                 // tan(fovY / 2), fovY = 60 degrees
    constexpr uint16_t kCellQuadrants = 0, kCellHalf = 1, kCellSolid = 2;   // procedural atlas cells
    constexpr uint16_t kCellOutOfRange = 7;                  // atlas has 4 cells
    constexpr uint32_t Rgb(uint32_t r, uint32_t g, uint32_t b) { return r | (g << 8) | (b << 16) | 0xFF000000u; }
    // Palettes. The pytest holds the same values.
    constexpr uint32_t kF1Primary = Rgb(255, 210, 0);
    constexpr uint32_t kF2Primary = Rgb(220, 30, 30), kF2Secondary = Rgb(30, 200, 30), kF2Accent = Rgb(30, 30, 220);
    constexpr uint32_t kF3Primary = Rgb(0, 160, 255);
    constexpr uint32_t kBehindPrimary = Rgb(255, 128, 0);
    constexpr uint32_t kPalette1[3] = { Rgb(255, 200, 0), Rgb(0, 200, 255), Rgb(200, 0, 255) };
    constexpr uint32_t kPalette2[3] = { Rgb(10, 255, 10), Rgb(255, 10, 255), Rgb(255, 255, 10) };
    constexpr uint32_t kKPrimary = Rgb(20, 60, 250), kTPrimary = Rgb(250, 40, 20);
    constexpr uint32_t kSolidPrimary = Rgb(255, 255, 255);
    const char* const kSprTags[] = { "RT3D_spr_a", "RT3D_spr_b1", "RT3D_spr_b2", "RT3D_spr_c", "RT3D_spr_d", "RT3D_spr_e1", "RT3D_spr_e2",
                                     "RT3D_spr_g", "RT3D_spr_h", "RT3D_spr_i", "RT3D_spr_j" };
    constexpr uint16_t kCellPainted = 4;                     // direct-colour cell: quadrants of painted colours + black
    constexpr uint32_t kJTint = Rgb(128, 255, 64);           // scene J tint; the pytest holds the same value

    // Ground-aligned scenes (G flat, H gentle slope with the default bias, I the same slope with bias 0).
    constexpr uint16_t kCellCircle = 3;                      // solid circle of diameter = cell size (red mask)
    constexpr float    kGroundCamHeight = 10.0f;             // top-down camera at (0, height, 0)
    constexpr float    kGroundSlopeDeg = 4.0f;               // camera tilt off vertical = slope of the stand-in terrain
    constexpr float    kGroundX = 6.0f;                      // decals sit left of the cube (world +x is screen left)
    constexpr float    kGroundTerrainSide = 4.0f;            // stand-in terrain quad side, world units
    constexpr float    kPi = 3.14159265f;

    Dia::Graphics3D::Camera3D MakeGroundCamera(float tiltDeg, float aspect)
    {
        Dia::Graphics3D::Camera3D camera;
        const float tz = -kGroundCamHeight * std::tan(tiltDeg * kPi / 180.0f);
        camera.SetView(Dia::Maths::Vector3D(0.0f, kGroundCamHeight, 0.0f), Dia::Maths::Vector3D(0.0f, 0.0f, tz), Dia::Maths::Vector3D(0.0f, 0.0f, 1.0f));
        camera.SetPerspective(Dia::Maths::Angle::FromDegrees(60.0f), aspect, 0.1f, 1000.0f);
        return camera;
    }

    // World point -> pixel (the view is right-handed: view-space forward is -z).
    void ProjectToScreen(const Dia::Graphics3D::Camera3D& cam, float wx, float wy, float wz, float w, float h, float& sx, float& sy)
    {
        const auto& m = cam.view.m;
        const float vx = m[0][0] * wx + m[0][1] * wy + m[0][2] * wz + m[0][3];
        const float vy = m[1][0] * wx + m[1][1] * wy + m[1][2] * wz + m[1][3];
        const float vz = m[2][0] * wx + m[2][1] * wy + m[2][2] * wz + m[2][3];
        const float f = (h * 0.5f) / 0.57735027f;
        sx = w * 0.5f + vx / -vz * f;
        sy = h * 0.5f - vy / -vz * f;
    }

    Dia::Bgfx3D::SpriteInstance MakeGroundSprite(float x, float z, float scale, uint16_t cell, float phaseSeed, uint32_t primary,
                                                 uint32_t secondary, uint32_t accent)
    {
        Dia::Bgfx3D::SpriteInstance i = {};
        i.x = x; i.y = 0.0f; i.z = z;
        i.scale = scale;
        i.atlasIndex = cell;
        i.flags = Dia::Bgfx3D::kSpriteFlagGroundAligned;
        i.phaseSeed = phaseSeed;
        i.primary = primary; i.secondary = secondary; i.accent = accent;
        return i;
    }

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

RenderTarget3DRenderModule::~RenderTarget3DRenderModule() { delete mTarget; delete mHfTexture; delete mPostTarget; }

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
    mResult.noDirLight = (mPhase == Phase::AmbientRef);
    mResult.heightfieldScene = (mPhase == Phase::Heightfield || mPhase == Phase::PostStack);
    mResult.heightfieldHorizon = (mPhase == Phase::Heightfield && mHfScene != 0) || (mPhase == Phase::PostStack && PostStackHorizon());
    mResult.miScene = (mPhase == Phase::Instanced);
    Publish();
    if (mPhase == Phase::Sprites)
        DrawSprites();
    if (mPhase == Phase::Heightfield || mPhase == Phase::PostStack)
        DrawHeightfield();
    if (mPhase == Phase::PostStack)
        DrawPostStack();
    if (mPhase == Phase::Instanced)
        DrawInstanced();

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
    case Phase::AmbientRef:
    {
        static const char* const kPassJson =
            R"({"layers":["shadow","opaque","decal","cutout","particles","translucent","post","debug3d","ui"],)"
            R"("passes":[{"id":"composite","program":"post/composite","inputs":["scene.colour","scene.depth"],"params":"composite"}],)"
            R"("paramSets":{"composite":{}}})";
        const Dia::Core::StringCRC passId("composite");
        Dia::Bgfx3D::RenderPipeline& pipeline = mCanvas3D->GetRenderPipeline();
        const char* tag = mPhase == Phase::PassBase ? "RT3D_pass_base"
                        : mPhase == Phase::PassOn   ? "RT3D_pass_on"
                        : mPhase == Phase::PassHalf ? "RT3D_pass_half"
                        : mPhase == Phase::AmbientRef ? "RT3D_ambient_ref" : "RT3D_pass_off";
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
        if (mPhase == Phase::PassOff)  { mPhase = Phase::AmbientRef; return; }

        // Instanced Sprites GPU scenes follow the post-pass phases.
        if (!BeginSprites())
        {
            failCheck("sprites: GPU setup failed");
            FinishRun();
            return;
        }
        mPhase = Phase::Sprites;
        mPhaseTicks = 0;
        mSprIndex = 0;
        mSprStage = 0;
        return;
    }
    case Phase::Sprites:
    {
        const SprScene scene = static_cast<SprScene>(mSprIndex);
        if (mSprStage == 0)
        {
            if (mPhaseTicks == 1)
                ConfigureSpriteScene(scene);
            if (mPhaseTicks < kSettleTicks + 1)
                return;
            mReadBuf.assign(static_cast<size_t>(mStartW) * mStartH * 4u, 0);
            mTicket = mTarget->ReadColour(mReadBuf.data(), mReadBuf.size());
            if (mTicket == 0) { failCheck("sprites: ReadColour returned 0"); FinishRun(); return; }
            DIA_CAPTURE(kSprTags[mSprIndex], kSprTags[mSprIndex]);
            mSprStage = 1;
            mPhaseTicks = 0;
            return;
        }
        if (!mTarget->IsReadReady(mTicket))
        {
            if (mPhaseTicks > kReadTimeout) { failCheck("sprites: read never became ready"); FinishRun(); }
            return;
        }
        if (mPhaseTicks < kCaptureTicks)
            return;   // let the backbuffer capture finish before the scene changes
        EvaluateSpriteScene(scene);
        ++mSprIndex;
        mSprStage = 0;
        mPhaseTicks = 0;
        if (mSprIndex >= static_cast<unsigned>(SprScene::Count))
        {
            // Heightfield Mesh scene follows the sprite scenes (the sprites are no longer drawn).
            mSpritesReady = false;
            if (!BeginHeightfield())
            {
                failCheck("heightfield: GPU setup failed");
                FinishRun();
                return;
            }
            mPhase = Phase::Heightfield;
            mPhaseTicks = 0;
            mHfStage = 0;
        }
        return;
    }
    case Phase::Heightfield:
    {
        if (mHfStage == 0)
        {
            if (mPhaseTicks < kSettleTicks + 1)
                return;
            mReadBuf.assign(static_cast<size_t>(mStartW) * mStartH * 4u, 0);
            mTicket = mTarget->ReadColour(mReadBuf.data(), mReadBuf.size());
            if (mTicket == 0) { failCheck("heightfield: ReadColour returned 0"); FinishRun(); return; }
            if (mHfScene == 0) { DIA_CAPTURE("RT3D_hf", "heightfield"); }
            else if (mHfScene == 1) { DIA_CAPTURE("RT3D_hf_horizon", "heightfield horizon, skirt on"); }
            else { DIA_CAPTURE("RT3D_hf_horizon_off", "heightfield horizon, skirt off"); }
            mHfStage = 1;
            mPhaseTicks = 0;
            return;
        }
        if (!mTarget->IsReadReady(mTicket))
        {
            if (mPhaseTicks > kReadTimeout) { failCheck("heightfield: read never became ready"); FinishRun(); }
            return;
        }
        if (mPhaseTicks < kCaptureTicks)
            return;   // let the backbuffer capture finish
        if (mHfScene == 0)
            EvaluateHeightfield();
        else
            EvaluateHorizon(mHfScene == 1);
        if (mHfScene < 2)
        {
            ++mHfScene;          // next sub-scene: horizon camera with the skirt, then without it
            mHfStage = 0;
            mPhaseTicks = 0;
            return;
        }
        // Post-Process Stack scenes follow the heightfield scenes (same terrain, composited).
        if (!BeginPostStack())
        {
            failCheck("post stack: GPU setup failed");
            FinishRun();
            return;
        }
        mPhase = Phase::PostStack;
        mPhaseTicks = 0;
        mPsScene = 0;
        mPsStage = 0;
        return;
    }
    case Phase::PostStack:
    {
        const PsScene scene = static_cast<PsScene>(mPsScene);
        if (mPsStage == 0)
        {
            if (mPhaseTicks == 1 && !mPsCaptured)
                ConfigurePostScene(scene);
            if (!mPsCaptured && mPhaseTicks < kSettleTicks + 1)
                return;
            if (scene == PsScene::G)
            {
                // The plain scene is presented to the backbuffer: capture it (compared with the target read-back).
                if (!mPsCaptured)
                {
                    DIA_CAPTURE("RT3D_ps_off", "post-stack-off");
                    mPsCaptured = true;
                    mPhaseTicks = 0;
                    return;
                }
                if (mPhaseTicks < kCaptureTicks)
                    return;
            }
            const size_t bytes = static_cast<size_t>(mStartW) * mStartH * 4u;
            mReadBuf.assign(bytes, 0);
            mPostReadBuf.assign(bytes, 0);
            mTicket = mTarget->ReadColour(mReadBuf.data(), mReadBuf.size());
            // Scene g has no composite output (the target is detached, so it is never submitted): only the scene is read.
            mPostTicket = (scene == PsScene::G) ? 0u : mPostTarget->ReadColour(mPostReadBuf.data(), mPostReadBuf.size());
            if (mTicket == 0 || (mPostTicket == 0 && scene != PsScene::G)) { failCheck("post stack: ReadColour returned 0"); FinishRun(); return; }
            mPsStage = 1;
            mPhaseTicks = 0;
            return;
        }
        if (!mTarget->IsReadReady(mTicket) || (scene != PsScene::G && !mPostTarget->IsReadReady(mPostTicket)))
        {
            if (mPhaseTicks > kReadTimeout) { failCheck("post stack: read never became ready"); FinishRun(); }
            return;
        }
        EvaluatePostScene(scene);
        ++mPsScene;
        mPsStage = 0;
        mPsCaptured = false;
        mPhaseTicks = 0;
        if (mPsScene >= static_cast<unsigned>(PsScene::Count))
        {
            DIA_LOG_INFO("CluicheTest", "RenderTarget3D: bgfx.post_ms over %u frames: max %.4f mean %.4f (%ux%u, Debug CPU submit)",
                mPsPostMsSamples, mPsPostMsMax, mPsPostMsSamples ? mPsPostMsSum / mPsPostMsSamples : 0.0, mStartW, mStartH);
            // Instanced Meshes scenes follow the post stack scenes (the plain scene target is read again).
            if (!BeginInstanced())
            {
                failCheck("instanced meshes: GPU setup failed");
                FinishRun();
                return;
            }
            mPhase = Phase::Instanced;
            mPhaseTicks = 0;
            mMiScene = 0;
            mMiStage = 0;
        }
        return;
    }
    case Phase::Instanced:
    {
        const MiScene scene = static_cast<MiScene>(mMiScene);
        if (mMiStage == 0)
        {
            if (mPhaseTicks == 1)
                ConfigureInstancedScene(scene);
            if (mPhaseTicks < kSettleTicks + 1)
                return;
            mReadBuf.assign(static_cast<size_t>(mStartW) * mStartH * 4u, 0);
            mTicket = mTarget->ReadColour(mReadBuf.data(), mReadBuf.size());
            if (mTicket == 0) { failCheck("instanced meshes: ReadColour returned 0"); FinishRun(); return; }
            mMiStage = 1;
            mPhaseTicks = 0;
            return;
        }
        if (!mTarget->IsReadReady(mTicket))
        {
            if (mPhaseTicks > kReadTimeout) { failCheck("instanced meshes: read never became ready"); FinishRun(); }
            return;
        }
        EvaluateInstancedScene(scene);
        ++mMiScene;
        mMiStage = 0;
        mPhaseTicks = 0;
        if (mMiScene >= static_cast<unsigned>(MiScene::Count))
            FinishRun();
        return;
    }
    case Phase::Done:
        return;
    }
}

void RenderTarget3DRenderModule::FinishRun()
{
    if (mLayersSwapped && mCanvas3D)
    {
        mCanvas3D->GetRenderPipeline().SwapLayers(Dia::Core::StringCRC("cutout"), Dia::Core::StringCRC("translucent"));
        mLayersSwapped = false;
    }
    if (mDecalSwapped && mCanvas3D)
    {
        mCanvas3D->GetRenderPipeline().SwapLayers(Dia::Core::StringCRC("cutout"), Dia::Core::StringCRC("decal"));
        mDecalSwapped = false;
    }
    mSprTopDown = false;
    mResult.heightfieldScene = false;   // Publish() below must not leave the sim on the heightfield camera
    mResult.miScene = false;
    mResult.miCube = false;
    WriteProbes();
    mResult.finished = true;
    DIA_LOG_INFO("CluicheTest",
        "RenderTarget3D RESULT redirect=%d noPresent=%d resize=%d bytes=%d after=%d resizes=%u pass=%d failed=%d",
        mResult.redirectOk, mResult.noPresentOk, mResult.resizeOk, mResult.bytesOk, mResult.afterOk,
        mResult.resizes, mResult.passOk, mResult.failed);
    mPhase = Phase::Done;
    Publish();
}

float RenderTarget3DRenderModule::Ppu(float distance) const
{
    return (static_cast<float>(mStartH) * 0.5f) / (distance * kTan30);
}

// A sprite whose foot lands at screen pixel (screenX, footScreenY), sizePx tall, at world z. The fixed
// camera sits at (0,0,-5) looking +z, so distance = z + 5 and screen x grows toward world -x.
Dia::Bgfx3D::SpriteInstance RenderTarget3DRenderModule::MakeSprite(float screenX, float footScreenY, float z, float sizePx,
    uint16_t cell, uint16_t flags, uint32_t primary, uint32_t secondary, uint32_t accent) const
{
    const float ppu = Ppu(z + 5.0f);
    Dia::Bgfx3D::SpriteInstance i = {};
    i.x = (static_cast<float>(mStartW) * 0.5f - screenX) / ppu;
    i.y = (static_cast<float>(mStartH) * 0.5f - footScreenY) / ppu;
    i.z = z;
    i.scale = sizePx / ppu;
    i.atlasIndex = cell;
    i.flags = flags;
    i.phaseSeed = 0.0f;
    i.primary = primary;
    i.secondary = secondary;
    i.accent = accent;
    return i;
}

bool RenderTarget3DRenderModule::BeginSprites()
{
    if (!mSprites.Init() || !mCanvas3D->InitSpriteRenderer(mSprites))
        return false;

    // AC 13: bgfx.sprites_drawn / bgfx.sprite_draws, injected like the Canvas3D gauges.
    {
        auto& reg = Dia::Observation::Metric::MetricRegistry::Instance();
        mSprites.SetMetrics(reg.RegisterGauge(Dia::Core::StringCRC("bgfx.sprites_drawn")),
                            reg.RegisterGauge(Dia::Core::StringCRC("bgfx.sprite_draws")));
    }

    // Procedural atlas, 5 cells of 16 px: quadrants (R,G / B,black), half opaque red + half
    // transparent, solid red mask, solid circle, and a painted direct-colour cell (4) of quadrants
    // (200,100,50 / 30,180,220 / 240,240,60 / black).
    Dia::Bgfx3D::SpriteAtlasDesc desc;
    desc.cols = 5; desc.rows = 1; desc.cellPx = 16;
    const uint32_t w = Dia::Bgfx3D::AtlasWidthPx(desc);
    std::vector<uint8_t> px(Dia::Bgfx3D::AtlasRgba8ByteSize(desc), 0);
    auto put = [&](uint32_t x, uint32_t y, uint8_t r, uint8_t g, uint8_t b, uint8_t a)
    {
        uint8_t* p = &px[(static_cast<size_t>(y) * w + x) * 4u];
        p[0] = r; p[1] = g; p[2] = b; p[3] = a;
    };
    for (uint32_t y = 0; y < 16; ++y)
    {
        for (uint32_t x = 0; x < 16; ++x)
        {
            const bool left = x < 8, top = y < 8;
            // cell 0 (columns 0..15): top-left red, top-right green, bottom-left blue, bottom-right black
            uint8_t r = 0, g = 0, b = 0;
            if (top && left) r = 255; else if (top) g = 255; else if (left) b = 255;
            put(x, y, r, g, b, 255);
            // cell 1: left half opaque red mask, right half fully transparent
            if (left) put(16 + x, y, 255, 0, 0, 255); else put(16 + x, y, 0, 0, 0, 0);
            // cell 2: solid red mask
            put(32 + x, y, 255, 0, 0, 255);
            // cell 3: solid circle of diameter 16 (red mask), transparent outside
            const float cdx = static_cast<float>(x) + 0.5f - 8.0f, cdy = static_cast<float>(y) + 0.5f - 8.0f;
            if (cdx * cdx + cdy * cdy <= 64.0f) put(48 + x, y, 255, 0, 0, 255); else put(48 + x, y, 0, 0, 0, 0);
            // cell 4: painted quadrants for directColour (top-left, top-right, bottom-left, bottom-right = black)
            if (top && left) put(64 + x, y, 200, 100, 50, 255);
            else if (top) put(64 + x, y, 30, 180, 220, 255);
            else if (left) put(64 + x, y, 240, 240, 60, 255);
            else put(64 + x, y, 0, 0, 0, 255);
        }
    }
    if (!mAtlas.CreateFromRgba8(px.data(), desc))
        return false;

    mCanvas3D->GetRenderPipeline().SetDefault();
    mSpritesReady = true;
    DIA_LOG_INFO("CluicheTest", "RenderTarget3D: sprite renderer and procedural atlas ready");
    return true;
}

void RenderTarget3DRenderModule::SetSprites(Dia::Bgfx3D::SpriteLayer layer, const Dia::Bgfx3D::SpriteInstance* inst, unsigned count)
{
    if (!mSprites.SetStaticInstances(layer, inst, count))
    {
        DIA_LOG_ERROR("CluicheTest", "RenderTarget3D FAIL: SetStaticInstances rejected %u instances", count);
        mResult.failed = true;
    }
}

void RenderTarget3DRenderModule::DrawSprites()
{
    if (!mSpritesReady)
        return;
    Dia::Graphics3D::Camera3D camera;
    if (mSprTopDown)
    {
        camera = MakeGroundCamera(mSprTiltDeg, static_cast<float>(mStartW) / static_cast<float>(mStartH));
    }
    else
    {
        camera.SetView(Dia::Maths::Vector3D(0.0f, 0.0f, -5.0f), Dia::Maths::Vector3D(0.0f, 0.0f, 0.0f), Dia::Maths::Vector3D(0.0f, 1.0f, 0.0f));
        camera.SetPerspective(Dia::Maths::Angle::FromDegrees(60.0f), static_cast<float>(mStartW) / static_cast<float>(mStartH), 0.1f, 1000.0f);
    }

    const Dia::Bgfx3D::RenderPipeline& pipeline = mCanvas3D->GetRenderPipeline();
    const Dia::Bgfx3D::SpriteDrawViews views = Dia::Bgfx3D::MakeSpriteDrawViews(pipeline, mStartW, mStartH);
    mSprites.Draw(views, camera, mAtlas, mSprStyle, mSprTime, &mSprSway);
}

void RenderTarget3DRenderModule::ConfigureSpriteScene(SprScene s)
{
    using namespace Dia::Bgfx3D;
    const float cx = static_cast<float>(mStartW) * 0.5f, cy = static_cast<float>(mStartH) * 0.5f;
    const float edge = Ppu(4.0f);   // half-size in pixels of the cube's front face (a 2 x 2 face at distance 4)
    mSprStyle = SpriteStyle();
    mSprSway = SwayParams();
    mSprTime = 0.0f;
    SetSprites(SpriteLayer::Translucent, nullptr, 0);
    SetSprites(SpriteLayer::Decal, nullptr, 0);
    if (mDecalSwapped)
    {
        mCanvas3D->GetRenderPipeline().SwapLayers(Dia::Core::StringCRC("cutout"), Dia::Core::StringCRC("decal"));
        mDecalSwapped = false;
    }
    mSprTopDown = (s == SprScene::G || s == SprScene::H || s == SprScene::I);
    mSprTiltDeg = 0.0f;

    switch (s)
    {
    case SprScene::G:
    case SprScene::H:
    case SprScene::I:
    {
        // Ground-aligned decals (AC 17), top-down camera. G: flat plane, a circle cell (diameter = scale) and a
        // palette-quadrant square turned a quarter by phaseSeed. H/I: a gentle slope (camera tilted off vertical)
        // whose terrain stand-in is a camera-facing cutout quad (uprightBlend 0) holding the decal centre; the cutout
        // layer is drawn before the decal layer, as terrain in the opaque layer would be. H uses the default bias,
        // I bias 0 (negative control: the far side of the decal must then be hidden).
        mSprStyle.uprightBlend = 0.0f;
        mSprTiltDeg = (s == SprScene::G) ? 0.0f : kGroundSlopeDeg;
        const Dia::Graphics3D::Camera3D cam = MakeGroundCamera(mSprTiltDeg, static_cast<float>(mStartW) / static_cast<float>(mStartH));
        if (s == SprScene::G)
        {
            SetSprites(SpriteLayer::Cutout, nullptr, 0);
            const SpriteInstance set[] = {
                MakeGroundSprite(kGroundX, 1.0f, 2.0f, kCellCircle, 0.0f, kPalette1[0], 0, 0),
                MakeGroundSprite(kGroundX, -2.0f, 2.0f, kCellQuadrants, 0.25f, kPalette1[0], kPalette1[1], kPalette1[2]),
            };
            SetSprites(SpriteLayer::Decal, set, 2);
        }
        else
        {
            if (s == SprScene::I)
                mSprStyle.groundDepthBias = 0.0f;
            const SpriteCameraBasis b = CameraBasisFromView(cam.view);
            const float half = kGroundTerrainSide * 0.5f;
            SpriteInstance terrain = {};
            terrain.x = kGroundX - b.up[0] * half; terrain.y = -b.up[1] * half; terrain.z = 0.5f - b.up[2] * half;
            terrain.scale = kGroundTerrainSide;
            terrain.atlasIndex = kCellSolid;
            terrain.primary = kBehindPrimary;
            const SpriteInstance decal = MakeGroundSprite(kGroundX, 0.5f, 1.0f, kCellCircle, 0.0f, kF3Primary, 0, 0);
            SetSprites(SpriteLayer::Cutout, &terrain, 1);
            SetSprites(SpriteLayer::Decal, &decal, 1);
            mCanvas3D->GetRenderPipeline().SwapLayers(Dia::Core::StringCRC("cutout"), Dia::Core::StringCRC("decal"));
            mDecalSwapped = true;
        }
        break;
    }
    case SprScene::A:
    {
        // F1/F2 share a footprint left of centre: F1 (front, half transparent) is drawn first, F2 (farther,
        // quadrants) second. F3 (half transparent) straddles the cube's right edge. B sits behind the cube
        // straddling the same edge. U has an atlas index outside the atlas.
        const SpriteInstance set[] = {
            MakeSprite(cx - 140, cy + 140, -3.0f, 156, kCellHalf, 0, kF1Primary, 0, 0),
            MakeSprite(cx - 140, cy + 140, -2.5f, 156, kCellQuadrants, 0, kF2Primary, kF2Secondary, kF2Accent),
            MakeSprite(cx + edge - 39, cy + 140, -3.0f, 156, kCellHalf, 0, kF3Primary, 0, 0),
            MakeSprite(cx + edge, cy + 40, 3.0f, 117, kCellSolid, 0, kBehindPrimary, 0, 0),
            MakeSprite(cx + 450, cy + 100, -3.0f, 100, kCellOutOfRange, 0, Rgb(255, 255, 255), 0, 0),
        };
        SetSprites(SpriteLayer::Cutout, set, 5);
        break;
    }
    case SprScene::B1:
    case SprScene::B2:
    {
        const uint32_t* pal = (s == SprScene::B1) ? kPalette1 : kPalette2;
        const SpriteInstance set[] = {
            MakeSprite(cx + 250, cy + 60, -3.0f, 128, kCellQuadrants, 0, pal[0], pal[1], pal[2]),
            MakeSprite(cx - 250, cy + 60, -3.0f, 128, kCellHalf, 0, pal[0], pal[1], pal[2]),
        };
        SetSprites(SpriteLayer::Cutout, set, 2);
        break;
    }
    case SprScene::C:
    case SprScene::D:
    {
        mSprStyle.alpha = 0.5f;
        const SpriteInstance k = MakeSprite(cx + 330, cy + 80, -2.0f, 128, kCellSolid, 0, kKPrimary, 0, 0);
        const SpriteInstance t = MakeSprite(cx + 370, cy + 120, -3.0f, 128, kCellSolid, 0, kTPrimary, 0, 0);
        SetSprites(SpriteLayer::Cutout, &k, 1);
        SetSprites(SpriteLayer::Translucent, &t, 1);
        if (s == SprScene::D)
        {
            // Draw the translucent view BEFORE the cutout view: the cutout sprite is farther, so only a
            // translucent quad that wrote depth could hide it.
            mCanvas3D->GetRenderPipeline().SwapLayers(Dia::Core::StringCRC("cutout"), Dia::Core::StringCRC("translucent"));
            mLayersSwapped = true;
        }
        break;
    }
    case SprScene::E1:
    case SprScene::E2:
    {
        mSprSway.swayBaseAmp = 0.5f;
        mSprTime = (s == SprScene::E1) ? 0.0f : 0.5f;
        const SpriteInstance set[] = {
            MakeSprite(cx - 350, cy + 150, -3.0f, 128, kCellSolid, kSpriteFlagRigid, kSolidPrimary, 0, 0),
            MakeSprite(cx + 350, cy + 150, -3.0f, 128, kCellSolid, 0, kSolidPrimary, 0, 0),
        };
        SetSprites(SpriteLayer::Cutout, set, 2);
        break;
    }
    case SprScene::J:
    {
        // directColour (AC 18): cutout layer = painted cell with white tint (left), painted cell with a tint (centre),
        // a masked palette instance of another cell (right); translucent layer = painted cell with white tint.
        // Same atlas, one draw per layer.
        const uint16_t d = kSpriteFlagDirectColour;
        const SpriteInstance cut[] = {
            MakeSprite(cx - 300, cy + 60, -3.0f, 128, kCellPainted, d, 0xFFFFFFFFu, 0, 0),
            MakeSprite(cx,       cy + 60, -3.0f, 128, kCellPainted, d, kJTint, 0, 0),
            MakeSprite(cx + 150, cy + 60, -3.0f, 128, kCellQuadrants, 0, kPalette1[0], kPalette1[1], kPalette1[2]),
        };
        const SpriteInstance trans = MakeSprite(cx - 150, cy + 60, -3.0f, 128, kCellPainted, d, 0xFFFFFFFFu, 0, 0);
        SetSprites(SpriteLayer::Cutout, cut, 3);
        SetSprites(SpriteLayer::Translucent, &trans, 1);
        break;
    }
    default:
        break;
    }
}

void RenderTarget3DRenderModule::EvaluateSpriteScene(SprScene s)
{
    const int cx = mStartW / 2, cy = mStartH / 2;
    const int edge = static_cast<int>(Ppu(4.0f));

    // Copies a w x h pixel window (top-left x0,y0) of the read-back into out.
    auto roi = [&](int x0, int y0, int w, int h, std::vector<uint8_t>& out)
    {
        out.assign(static_cast<size_t>(w) * h * 4u, 0);
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x)
            {
                const Rgba p = Pixel(mReadBuf, x0 + x, y0 + y);
                uint8_t* o = &out[(static_cast<size_t>(y) * w + x) * 4u];
                o[0] = p.r; o[1] = p.g; o[2] = p.b; o[3] = p.a;
            }
    };

    switch (s)
    {
    case SprScene::A:
        mADrawCalls = mSprites.LastDrawCalls();
        mAInstances = mSprites.LastInstancesDrawn();
        AddProbe("a_ref_clear", mStartW - kClearProbeDx, cy);
        AddProbe("a_ref_cube_hidden", cx + edge - 30, cy - 100);
        AddProbe("a_ref_cube_f3", cx + edge - 20, cy - 100);
        AddProbe("a_front_opaque", cx - 179, cy + 62);       // F1 opaque half (hides F2's left half)
        AddProbe("a_far_visible_upper", cx - 101, cy + 23);  // F2 secondary through F1's transparent half
        AddProbe("a_far_visible_lower", cx - 101, cy + 101); // F2 ink through F1's transparent half
        AddProbe("a_f3_opaque", cx + edge - 78, cy + 62);
        AddProbe("a_f3_over_cube", cx + edge - 20, cy + 62);       // transparent texel shows the cube
        AddProbe("a_f3_over_clear", cx + edge + 20, cy + 62);      // transparent texel shows the clear colour
        AddProbe("a_behind_hidden", cx + edge - 30, cy - 40);
        AddProbe("a_behind_visible", cx + edge + 30, cy - 40);
        AddProbe("a_unknown_index", cx + 450, cy + 50);
        break;
    case SprScene::B1:
    case SprScene::B2:
    {
        const char* t = (s == SprScene::B1) ? "b1" : "b2";
        const char* const q[4] = { "_tl", "_tr", "_bl", "_br" };
        const int qx[4] = { -32, 32, -32, 32 }, qy[4] = { -36, -36, 28, 28 };
        for (int i = 0; i < 4; ++i)
        {
            char name[32];
            std::snprintf(name, sizeof(name), "%s%s", t, q[i]);
            AddProbe(name, cx + 250 + qx[i], cy + qy[i]);
        }
        std::vector<uint8_t> cur;
        roi(cx - 250 - 64, cy - 68, 128, 128, cur);
        if (s == SprScene::B1)
            mRoiB1 = cur;
        else
        {
            uint32_t mism = 0;
            const Rgba clear = Pixel(mReadBuf, mStartW - kClearProbeDx, cy);
            for (size_t i = 0; i + 3 < cur.size() && i + 3 < mRoiB1.size(); i += 4)
            {
                auto covered = [&](const uint8_t* p) {
                    return std::abs(int(p[0]) - int(clear.r)) > 10 || std::abs(int(p[1]) - int(clear.g)) > 10 || std::abs(int(p[2]) - int(clear.b)) > 10;
                };
                if (covered(&cur[i]) != covered(&mRoiB1[i])) ++mism;
            }
            mSilhouetteMismatch = mism;
        }
        break;
    }
    case SprScene::C:
    case SprScene::D:
    {
        const char* t = (s == SprScene::C) ? "c" : "d";
        const char* const n[4] = { "_overlap", "_t_only", "_k_only", "_clear" };
        const int px[4] = { cx + 350, cx + 350, cx + 286, mStartW - kClearProbeDx }, py[4] = { cy + 40, cy + 100, cy + 40, cy };
        for (int i = 0; i < 4; ++i)
        {
            char name[32];
            std::snprintf(name, sizeof(name), "%s%s", t, n[i]);
            AddProbe(name, px[i], py[i]);
        }
        if (s == SprScene::C)
        {
            mCDrawCalls = mSprites.LastDrawCalls();
            mCInstances = mSprites.LastInstancesDrawn();
        }
        else if (mLayersSwapped)
        {
            mCanvas3D->GetRenderPipeline().SwapLayers(Dia::Core::StringCRC("cutout"), Dia::Core::StringCRC("translucent"));
            mLayersSwapped = false;
        }
        break;
    }
    case SprScene::G:
    {
        const Dia::Graphics3D::Camera3D cam = MakeGroundCamera(0.0f, static_cast<float>(mStartW) / static_cast<float>(mStartH));
        const float w = static_cast<float>(mStartW), h = static_cast<float>(mStartH);
        float cxs, cys, sxs, sys;
        ProjectToScreen(cam, kGroundX, 0.0f, 1.0f, w, h, cxs, cys);    // circle centre
        ProjectToScreen(cam, kGroundX, 0.0f, -2.0f, w, h, sxs, sys);   // square centre
        const float ppu = Ppu(kGroundCamHeight);
        const int d = static_cast<int>(2.0f * ppu + 0.5f);              // scale 2 world units, in pixels
        const int ccx = static_cast<int>(cxs + 0.5f), ccy = static_cast<int>(cys + 0.5f);
        const int scx = static_cast<int>(sxs + 0.5f), scy = static_cast<int>(sys + 0.5f);
        const Rgba clear = Pixel(mReadBuf, mStartW - kClearProbeDx, cy);
        auto covered = [&](int x, int y) {
            const Rgba p = Pixel(mReadBuf, x, y);
            return std::abs(int(p.r) - int(clear.r)) + std::abs(int(p.g) - int(clear.g)) + std::abs(int(p.b) - int(clear.b)) > 60;
        };
        // Extent of the covered run through (x0,y0) along x (horizontal) or y.
        auto extent = [&](int x0, int y0, bool horizontal) {
            int lo = 0, hi = -1;
            for (int k = -d * 3 / 4; k <= d * 3 / 4; ++k)   // stays clear of the neighbouring decal
            {
                if (!covered(horizontal ? x0 + k : x0, horizontal ? y0 : y0 + k)) continue;
                if (hi < lo) lo = k;
                hi = k;
            }
            return hi < lo ? 0u : static_cast<uint32_t>(hi - lo + 1);
        };
        mGExpectedPx = static_cast<uint32_t>(d);
        mGWidthPx = extent(ccx, ccy, true);
        mGHeightPx = extent(ccx, ccy, false);
        mGSquareWidthPx = extent(scx, scy, true);
        mGSquareHeightPx = extent(scx, scy, false);
        AddProbe("g_clear", mStartW - kClearProbeDx, cy);
        AddProbe("g_circle_centre", ccx, ccy);
        AddProbe("g_circle_corner", ccx + d * 45 / 100, ccy - d * 45 / 100);     // inside the square, outside the circle
        AddProbe("g_circle_outside", ccx + d / 2 + 12, ccy);
        // Quarter-turned quadrant cell: right-up = accent, left-up = primary, left-down = secondary, right-down = ink.
        AddProbe("g_sq_ru", scx + d / 4, scy - d / 4);
        AddProbe("g_sq_lu", scx - d / 4, scy - d / 4);
        AddProbe("g_sq_ld", scx - d / 4, scy + d / 4);
        AddProbe("g_sq_rd", scx + d / 4, scy + d / 4);
        AddProbe("g_sq_outside", scx + d / 2 + 12, scy);
        break;
    }
    case SprScene::H:
    case SprScene::I:
    {
        const char* t = (s == SprScene::H) ? "h" : "i";
        const Dia::Graphics3D::Camera3D cam = MakeGroundCamera(kGroundSlopeDeg, static_cast<float>(mStartW) / static_cast<float>(mStartH));
        float sxs, sys;
        ProjectToScreen(cam, kGroundX, 0.0f, 0.5f, static_cast<float>(mStartW), static_cast<float>(mStartH), sxs, sys);
        const int x0 = static_cast<int>(sxs + 0.5f), y0 = static_cast<int>(sys + 0.5f);
        const int off = static_cast<int>(0.3f * Ppu(kGroundCamHeight));   // 0.3 world units along the tilt axis
        char name[32];
        std::snprintf(name, sizeof(name), "%s_up", t);      AddProbe(name, x0, y0 - off);
        std::snprintf(name, sizeof(name), "%s_down", t);    AddProbe(name, x0, y0 + off);
        std::snprintf(name, sizeof(name), "%s_centre", t);  AddProbe(name, x0, y0);
        std::snprintf(name, sizeof(name), "%s_terrain", t); AddProbe(name, x0 + static_cast<int>(1.0f * Ppu(kGroundCamHeight)), y0);
        break;
    }
    case SprScene::J:
    {
        mJDrawCalls = mSprites.LastDrawCalls();
        mJInstances = mSprites.LastInstancesDrawn();
        const char* const q[4] = { "_tl", "_tr", "_bl", "_br" };
        const int qx[4] = { -32, 32, -32, 32 }, qy[4] = { -36, -36, 28, 28 };
        const struct { const char* t; int x; } sets[4] = { { "j_white", -300 }, { "j_tint", 0 }, { "j_trans", -150 }, { "j_mask", 150 } };
        for (const auto& st : sets)
            for (int i = 0; i < 4; ++i)
            {
                char name[32];
                std::snprintf(name, sizeof(name), "%s%s", st.t, q[i]);
                AddProbe(name, cx + st.x + qx[i], cy + qy[i]);
            }
        break;
    }
    case SprScene::E1:
        roi(cx - 350 - 90, cy + 150 - 132, 180, 136, mRoiE1R);
        roi(cx + 350 - 90, cy + 150 - 132, 180, 136, mRoiE1X);
        break;
    case SprScene::E2:
    {
        std::vector<uint8_t> r, x;
        roi(cx - 350 - 90, cy + 150 - 132, 180, 136, r);
        roi(cx + 350 - 90, cy + 150 - 132, 180, 136, x);
        uint32_t rigidMax = 0, flexPixels = 0;
        for (size_t i = 0; i + 3 < r.size() && i + 3 < mRoiE1R.size(); i += 4)
        {
            for (int c = 0; c < 3; ++c)
            {
                const uint32_t d = static_cast<uint32_t>(std::abs(int(r[i + c]) - int(mRoiE1R[i + c])));
                if (d > rigidMax) rigidMax = d;
            }
            int worst = 0;
            for (int c = 0; c < 3; ++c)
            {
                const int d = std::abs(int(x[i + c]) - int(mRoiE1X[i + c]));
                if (d > worst) worst = d;
            }
            if (worst > 10) ++flexPixels;
        }
        mRigidMaxDelta = rigidMax;
        mFlexDiffPixels = flexPixels;
        break;
    }
    default:
        break;
    }
}

bool RenderTarget3DRenderModule::BeginHeightfield()
{
    using namespace Dia::Bgfx3D;
    if (!mCanvas3D->InitHeightfieldMesh(mHf))
        return false;

    // bgfx3d.heightfield_chunks_drawn, injected like the sprite gauges (the stage is the only app-side registration point).
    mHf.SetMetrics(Dia::Observation::Metric::MetricRegistry::Instance().RegisterGauge(Dia::Core::StringCRC("bgfx3d.heightfield_chunks_drawn")));

    HeightfieldParams params;
    params.chunkVerts = kHfChunkVerts;
    params.vertsPerUnit = kHfVertsPerUnit;
    if (!mHf.Build(HeightfieldExtent{ kHfExtentX, kHfExtentY }, params))
        return false;
    mHfChunks = mHf.ChunkCount();

    // Procedural heights (texels): an x ramp, a central bump and a ridge pattern that crosses every chunk border.
    mHfTexW = static_cast<uint32_t>(kHfExtentX * kHfTexelsPerUnit);
    mHfTexH = static_cast<uint32_t>(kHfExtentY * kHfTexelsPerUnit);
    mHfHeights.assign(static_cast<size_t>(mHfTexW) * mHfTexH, 0.0f);
    for (uint32_t j = 0; j < mHfTexH; ++j)
    {
        for (uint32_t i = 0; i < mHfTexW; ++i)
        {
            const float dx = static_cast<float>(i) - static_cast<float>(mHfTexW) * 0.5f;
            const float dy = static_cast<float>(j) - static_cast<float>(mHfTexH) * 0.5f;
            const float bump = 3.0f * std::exp(-(dx * dx + dy * dy) / (2.0f * 36.0f));
            const float ridge = 0.5f * std::sin(0.35f * static_cast<float>(i)) * std::cos(0.35f * static_cast<float>(j));
            mHfHeights[static_cast<size_t>(j) * mHfTexW + i] = 0.05f * static_cast<float>(i) + bump + ridge;
        }
    }
    mHfTexture = new Dia::Bgfx::BgfxTextureHandle(Dia::Core::StringCRC("RT3D_heightfield"));
    if (!mHfTexture->CreateDynamic(mHfTexW, mHfTexH, Dia::Bgfx::TextureFormat::R32F)
        || !mHfTexture->Update(0, 0, mHfTexW, mHfTexH, mHfHeights.data(), mHfHeights.size() * sizeof(float)))
        return false;

    HeightfieldHeightSource src;
    src.textureIdx = mHfTexture->GetBgfxHandleIdx();
    src.texW = mHfTexW;
    src.texH = mHfTexH;
    src.texelsPerUnit = kHfTexelsPerUnit;
    mHf.SetHeightSource(src);
    mHf.SetHeightScale(kHfHeightScale);
    mCanvas3D->GetRenderPipeline().SetDefault();
    mHfReady = true;
    DIA_LOG_INFO("CluicheTest", "RenderTarget3D: heightfield ready (%u chunks, texture %ux%u)", mHfChunks, mHfTexW, mHfTexH);
    return true;
}

void RenderTarget3DRenderModule::DrawHeightfield()
{
    using namespace Dia::Bgfx3D;
    if (!mHfReady)
        return;
    uint32_t ids[kMaxHeightfieldChunks];
    const uint32_t n = mHf.ChunkCount();
    for (uint32_t k = 0; k < n; ++k) ids[k] = k;
    mHf.SetView(HeightfieldViewForPipeline(mCanvas3D->GetRenderPipeline()));
    HeightfieldMaterial material;                 // the default flat-lit material, with a base colour that is not grey
    material.baseColour[0] = 0.9f; material.baseColour[1] = 0.55f; material.baseColour[2] = 0.2f;
    const bool skirt = (mPhase == Phase::PostStack) ? PostStackHorizon() : (mHfScene == 1);
    mHfDrawn = mHf.Draw(ids, n, material, skirt);   // scene 0 (no sky in view) keeps the clear-colour checks valid; scene 2 is the negative control
}

void RenderTarget3DRenderModule::EvaluateHeightfield()
{
    using namespace Dia::Bgfx3D;
    const float w = static_cast<float>(mStartW), h = static_cast<float>(mStartH);
    const Dia::Graphics3D::Camera3D cam = MakeHeightfieldSceneCamera(w / h);
    auto pixelAtCentre = [&](const Dia::Graphics3D::Camera3D&, float ww, float hh) { return Pixel(mReadBuf, static_cast<int>(ww * 0.5f), static_cast<int>(hh * 0.5f)); };
    const Rgba clear = Pixel(mReadBuf, mStartW - kClearProbeDx, mStartH / 2);
    DIA_LOG_INFO("CluicheTest", "RenderTarget3D heightfield: clear(%u,%u,%u) chunks=%u drawn=%u", clear.r, clear.g, clear.b, mHfChunks, mHfDrawn);
    {
        const Rgba mid = pixelAtCentre(cam, w, h);
        DIA_LOG_INFO("CluicheTest", "RenderTarget3D heightfield: screen centre(%u,%u,%u) corner(%u,%u,%u)", mid.r, mid.g, mid.b,
            Pixel(mReadBuf, 4, 4).r, Pixel(mReadBuf, 4, 4).g, Pixel(mReadBuf, 4, 4).b);
    }

    auto pixelAt = [&](float x, float y) {
        const HeightfieldPoint p = DisplacedPosition(mHfHeights.data(), mHfTexW, mHfTexH, kHfTexelsPerUnit, kHfHeightScale, x, y);
        float sx = 0.0f, sy = 0.0f;
        ProjectToScreen(cam, p.x, p.y, p.z, w, h, sx, sy);
        return Pixel(mReadBuf, static_cast<int>(sx + 0.5f), static_cast<int>(sy + 0.5f));
    };
    auto isClear = [&](const Rgba& p) { return Near(p, clear, 8); };
    auto maxDelta = [](const Rgba& a, const Rgba& b) {
        int d = std::abs(int(a.r) - int(b.r));
        if (std::abs(int(a.g) - int(b.g)) > d) d = std::abs(int(a.g) - int(b.g));
        if (std::abs(int(a.b) - int(b.b)) > d) d = std::abs(int(a.b) - int(b.b));
        return static_cast<uint32_t>(d);
    };

    // Holes: a grid of points well inside the field must all be covered.
    mHfInteriorPoints = mHfInteriorClear = 0;
    for (float y = 1.5f; y < kHfExtentY - 0.5f; y += 3.0f)
        for (float x = 1.5f; x < kHfExtentX - 0.5f; x += 3.0f)
        {
            ++mHfInteriorPoints;
            if (isClear(pixelAt(x, y))) ++mHfInteriorClear;
        }

    // Cracks: pairs of points either side of each chunk border (vertical borders x = 8, 16; horizontal y = 8, 16),
    // and the same pairs inside chunks (mid-chunk lines) as the baseline for shading change over the same distance.
    constexpr float kEps = 0.12f, kStep = 0.25f;
    mHfBorderPairs = mHfBorderClear = mHfBorderMaxDiff = 0;
    mHfInteriorPairs = mHfInteriorMaxDiff = 0;
    auto samplePair = [&](float x0, float y0, bool vertical, bool border) {
        const float dx = vertical ? kEps : 0.0f, dy = vertical ? 0.0f : kEps;
        const Rgba a = pixelAt(x0 - dx, y0 - dy), b = pixelAt(x0 + dx, y0 + dy), m = pixelAt(x0, y0);
        const uint32_t d = maxDelta(a, b);
        if (border)
        {
            ++mHfBorderPairs;
            if (isClear(a) || isClear(b) || isClear(m)) ++mHfBorderClear;
            if (d > mHfBorderMaxDiff) mHfBorderMaxDiff = d;
        }
        else
        {
            ++mHfInteriorPairs;
            if (d > mHfInteriorMaxDiff) mHfInteriorMaxDiff = d;
        }
    };
    const float vx[2][2] = { { 8.0f, 4.0f }, { 16.0f, 12.0f } };   // { border, mid-chunk } x positions
    for (int k = 0; k < 2; ++k)
        for (float y = 1.0f; y < kHfExtentY - 1.0f; y += kStep)
        {
            samplePair(vx[k][0], y, true, true);
            samplePair(vx[k][1], y, true, false);
        }
    const float hy[2][2] = { { 8.0f, 4.0f }, { 16.0f, 12.0f } };
    for (int k = 0; k < 2; ++k)
        for (float x = 1.0f; x < kHfExtentX - 1.0f; x += kStep)
        {
            samplePair(x, hy[k][0], false, true);
            samplePair(x, hy[k][1], false, false);
        }
    DIA_LOG_INFO("CluicheTest",
        "RenderTarget3D heightfield: interior %u pts clear=%u; border %u pairs clear=%u maxDiff=%u; interior %u pairs maxDiff=%u",
        mHfInteriorPoints, mHfInteriorClear, mHfBorderPairs, mHfBorderClear, mHfBorderMaxDiff, mHfInteriorPairs, mHfInteriorMaxDiff);
}

// AC 5: with the horizon camera every pixel below the skirt's far edge (which lies below the horizon line) must be
// terrain or skirt, never the clear colour; with the skirt off the same region must contain clear pixels, which
// proves the check can fail.
void RenderTarget3DRenderModule::EvaluateHorizon(bool skirtOn)
{
    using namespace Dia::Bgfx3D;
    const float w = static_cast<float>(mStartW), h = static_cast<float>(mStartH);
    const Dia::Graphics3D::Camera3D cam = MakeHeightfieldHorizonCamera(w / h);
    const float cx = kHfExtentX * 0.5f;
    float sx = 0.0f, sy = 0.0f;
    ProjectToScreen(cam, cx, 1.0e5f, -kHfHorizonEyeHeight, w, h, sx, sy);   // a point at the eye's height, far away
    mHfHorizonY = static_cast<int>(sy);
    ProjectToScreen(cam, cx, kHfExtentY + HeightfieldParams().skirtMargin, 0.0f, w, h, sx, sy);   // skirt far edge
    mHfSkirtEdgeY = static_cast<int>(sy + 0.5f);
    const Rgba clear = Pixel(mReadBuf, mStartW / 2, 4);   // above the horizon: only the clear colour
    const int idx = skirtOn ? 0 : 1;
    uint32_t total = 0, clearCount = 0;
    for (int y = mHfSkirtEdgeY + 3; y < static_cast<int>(mStartH) - 2; y += 4)
        for (int x = static_cast<int>(mStartW) / 10; x < static_cast<int>(mStartW) * 9 / 10; x += 8)
        {
            ++total;
            if (Near(Pixel(mReadBuf, x, y), clear, 8)) ++clearCount;
        }
    mHfHorizonProbes[idx] = total;
    mHfHorizonClear[idx] = clearCount;
    DIA_LOG_INFO("CluicheTest", "RenderTarget3D heightfield horizon (skirt %s): horizonY=%d skirtEdgeY=%d probes=%u clear=%u skyRef(%u,%u,%u)",
        skirtOn ? "on" : "off", mHfHorizonY, mHfSkirtEdgeY, total, clearCount, clear.r, clear.g, clear.b);
}

// ---- Post-Process Stack (Feature D) ----

bool RenderTarget3DRenderModule::BeginPostStack()
{
    if (!mCanvas3D->InitPostProcessStack(mPostStack))
        return false;
    mPostTarget = new Dia::Bgfx::RenderTarget();
    Dia::Bgfx::RenderTargetDesc desc;
    desc.width = mStartW;
    desc.height = mStartH;
    if (!mPostTarget->Create(desc))
        return false;
    // The plain present is off: the stack's composite owns view 9 and lands in mPostTarget (readable).
    mCanvas3D->SetPresentSceneTarget(false);
    mCanvas3D->SetPostOutputTarget(mPostTarget);
    // The pipeline file lists the stack ("post/stack"): SetPassEnabled(stack) is the on/off toggle (scene g).
    static const char* const kStackJson =
        R"({"layers":["shadow","opaque","decal","cutout","particles","translucent","post","debug3d","ui"],)"
        R"("passes":[{"id":"stack","program":"post/stack"}]})";
    if (!mCanvas3D->GetRenderPipeline().LoadFromString(kStackJson))
        return false;
    // AC 14: bgfx.post_ms, injected like the other gauges (the stage is the app-side registration point).
    mPostMs = Dia::Observation::Metric::MetricRegistry::Instance().RegisterGauge(Dia::Core::StringCRC("bgfx.post_ms"));
    mPostStack.SetMetricMs(mPostMs);
    mPsReady = true;
    DIA_LOG_INFO("CluicheTest", "RenderTarget3D: post stack ready (composite -> %ux%u target)", mStartW, mStartH);
    return true;
}

void RenderTarget3DRenderModule::DrawPostStack()
{
    if (!mPsReady)
        return;
    if (!mCanvas3D->GetRenderPipeline().IsPostStackEnabled())
        return;   // the file turned the stack off: the stage presents the plain scene instead (scene g)
    const float aspect = static_cast<float>(mStartW) / static_cast<float>(mStartH);
    const Dia::Graphics3D::Camera3D camera = PostStackHorizon() ? MakeHeightfieldHorizonCamera(aspect) : MakeHeightfieldSceneCamera(aspect);
    mPostStack.Draw(camera, *mTarget, Dia::Bgfx3D::ViewportRect{ 0, 0, mStartW, mStartH }, 0.0f);
    if (mPostMs != nullptr)
    {
        const double ms = mPostMs->Value();
        mPsPostMsMax = (std::max)(mPsPostMsMax, ms);
        mPsPostMsSum += ms;
        ++mPsPostMsSamples;
    }
}

namespace {
    constexpr uint32_t kPsInk = Rgb(255, 0, 255);          // silhouette ink: not a terrain, clear or sky colour
    constexpr uint32_t kPsHaze = Rgb(200, 220, 255);
    constexpr uint32_t kPsSkyHorizon = Rgb(255, 200, 120), kPsSkyZenith = Rgb(40, 80, 200);
}

void RenderTarget3DRenderModule::ConfigurePostScene(PsScene s)
{
    using namespace Dia::Bgfx3D;
    CompositeParams p;   // every effect off
    switch (s)
    {
    case PsScene::F:
        if (!mPostStack.AddPass(&mPsPass))
            DIA_LOG_ERROR("CluicheTest", "RenderTarget3D: post stack AddPass failed");
        mPsPass.calls = 0;
        mPsPass.validCalls = 0;
        mPsStackEnabledF = mCanvas3D->GetRenderPipeline().IsPostStackEnabled() ? 1u : 0u;
        break;
    case PsScene::G:
        mPostStack.RemovePass(&mPsPass);
        mPsPass.calls = 0;
        mCanvas3D->GetRenderPipeline().SetPassEnabled(Dia::Core::StringCRC("stack"), false);
        mPsStackEnabledG = mCanvas3D->GetRenderPipeline().IsPostStackEnabled() ? 1u : 0u;
        mCanvas3D->SetPostOutputTarget(nullptr);
        mCanvas3D->SetPresentSceneTarget(true);   // the plain present blit shows the scene
        break;
    case PsScene::B:
        p.silhouette.enabled = true;
        p.silhouette.inkColour = kPsInk;
        p.silhouette.wobblePx = 0.0f;
        break;
    case PsScene::C:
        p.sky.enabled = true;
        p.sky.horizon = kPsSkyHorizon;
        p.sky.zenith = kPsSkyZenith;
        p.sky.cloudAmount = 0.0f;
        p.sky.cloudEdgeInk = 0.0f;
        p.silhouette.enabled = true;
        p.silhouette.inkColour = kPsInk;
        p.silhouette.wobblePx = 0.0f;
        break;
    case PsScene::D:
        p.haze.strength = 1.0f;
        p.haze.startDistance = 0.0f;
        p.haze.scaleDistance = 40.0f;
        p.haze.colour = kPsHaze;
        break;
    case PsScene::E:
        p.vignette = 1.0f;
        break;
    default:
        break;
    }
    mPostStack.SetComposite(p);
}

void RenderTarget3DRenderModule::EvaluatePostScene(PsScene s)
{
    using namespace Dia::Bgfx3D;
    const int W = mStartW, H = mStartH;
    const float w = static_cast<float>(W), h = static_cast<float>(H);
    const Dia::Graphics3D::Camera3D cam = PostStackHorizon() ? MakeHeightfieldHorizonCamera(w / h) : MakeHeightfieldSceneCamera(w / h);
    auto toScreen = [&](float x, float y, int& px, int& py) {
        const HeightfieldPoint pt = DisplacedPosition(mHfHeights.data(), mHfTexW, mHfTexH, kHfTexelsPerUnit, kHfHeightScale, x, y);
        float sx = 0.0f, sy = 0.0f;
        ProjectToScreen(cam, pt.x, pt.y, pt.z, w, h, sx, sy);
        px = static_cast<int>(sx + 0.5f);
        py = static_cast<int>(sy + 0.5f);
    };
    auto isInk = [&](const Rgba& c) {
        return std::abs(int(c.r) - 255) + std::abs(int(c.g)) + std::abs(int(c.b) - 255) <= 90;
    };
    char name[32];
    auto both = [&](const char* tag, const char* post, const char* scene, int x, int y) {
        std::snprintf(name, sizeof(name), "ps_%s_%s", tag, post);   AddProbeFrom(mPostReadBuf, name, x, y);
        std::snprintf(name, sizeof(name), "ps_%s_%s", tag, scene);  AddProbeFrom(mReadBuf, name, x, y);
    };

    switch (s)
    {
    case PsScene::A:
    {
        uint32_t maxDelta = 0, samples = 0;
        for (int y = 0; y < H; y += 12)
            for (int x = 0; x < W; x += 12)
            {
                const Rgba a = Pixel(mReadBuf, x, y), b = Pixel(mPostReadBuf, x, y);
                const uint32_t d = static_cast<uint32_t>((std::max)((std::max)(std::abs(int(a.r) - int(b.r)), std::abs(int(a.g) - int(b.g))), std::abs(int(a.b) - int(b.b))));
                if (d > maxDelta) maxDelta = d;
                ++samples;
            }
        mPsIdentitySamples = samples;
        mPsIdentityMaxDelta = maxDelta;
        AddProbeFrom(mPostReadBuf, "ps_a_post_centre", W / 2, H / 2);
        AddProbeFrom(mReadBuf, "ps_a_scene_centre", W / 2, H / 2);
        break;
    }
    case PsScene::B:
    {
        // Flat region: screen bounding box of a smooth patch well inside the field (no depth edge there).
        int x0 = W, y0 = H, x1 = 0, y1 = 0;
        const float cx[4] = { 5.0f, 10.0f, 5.0f, 10.0f }, cy[4] = { 6.0f, 6.0f, 12.0f, 12.0f };
        for (int i = 0; i < 4; ++i)
        {
            int px, py;
            toScreen(cx[i], cy[i], px, py);
            x0 = (std::min)(x0, px); x1 = (std::max)(x1, px); y0 = (std::min)(y0, py); y1 = (std::max)(y1, py);
        }
        uint32_t flat = 0, ink = 0;
        for (int y = y0 + 4; y < y1 - 4; y += 3)
            for (int x = x0 + 4; x < x1 - 4; x += 3)
            {
                ++flat;
                if (isInk(Pixel(mPostReadBuf, x, y))) ++ink;
            }
        uint32_t total = 0;
        for (int y = 0; y < H; y += 2)
            for (int x = 0; x < W; x += 2)
                if (isInk(Pixel(mPostReadBuf, x, y))) ++total;
        mPsFlatSamples = flat;
        mPsInkFlat = ink;
        mPsInkTotal = total;
        DIA_LOG_INFO("CluicheTest", "RenderTarget3D post B: flat box (%d,%d)-(%d,%d) samples=%u ink=%u inkTotal=%u", x0, y0, x1, y1, flat, ink, total);
        break;
    }
    case PsScene::C:
    {
        int sx, skirtY;
        {
            float fx = 0.0f, fy = 0.0f;
            ProjectToScreen(cam, kHfExtentX * 0.5f, kHfExtentY + HeightfieldParams().skirtMargin, 0.0f, w, h, fx, fy);
            sx = static_cast<int>(fx);
            skirtY = static_cast<int>(fy + 0.5f);
        }
        (void)sx;
        both("c", "sky_top", "scene_top", W / 2, 4);
        std::snprintf(name, sizeof(name), "ps_c_sky_low");
        AddProbeFrom(mPostReadBuf, name, W / 2, (std::max)(8, skirtY - 12));
        uint32_t band = 0, ink = 0;
        for (int y = skirtY - 8; y <= skirtY + 8; ++y)
            for (int x = W / 10; x < W * 9 / 10; x += 4)
            {
                ++band;
                if (isInk(Pixel(mPostReadBuf, x, y))) ++ink;
            }
        mPsBandSamples = band;
        mPsInkBand = ink;
        DIA_LOG_INFO("CluicheTest", "RenderTarget3D post C: skirtEdgeY=%d band samples=%u ink=%u", skirtY, band, ink);
        break;
    }
    case PsScene::D:
    {
        const float ys[3] = { 15.0f, 9.0f, 3.0f };
        const char* const tags[3] = { "near", "mid", "far" };
        for (int i = 0; i < 3; ++i)
        {
            int px, py;
            toScreen(18.0f, ys[i], px, py);
            std::snprintf(name, sizeof(name), "ps_d_%s", tags[i]);       AddProbeFrom(mPostReadBuf, name, px, py);
            std::snprintf(name, sizeof(name), "ps_d_scene_%s", tags[i]); AddProbeFrom(mReadBuf, name, px, py);
        }
        break;
    }
    case PsScene::E:
        both("e", "corner", "scene_corner", 8, 8);
        both("e", "centre", "scene_centre", W / 2, H / 2);
        break;
    case PsScene::F:
    {
        uint32_t maxDelta = 0, samples = 0;
        for (int y = 0; y < H; y += 12)
            for (int x = 0; x < W; x += 12)
            {
                const Rgba a = Pixel(mReadBuf, x, y), b = Pixel(mPostReadBuf, x, y);
                const uint32_t d = static_cast<uint32_t>((std::max)((std::max)(std::abs(int(a.r) - int(b.r)), std::abs(int(a.g) - int(b.g))), std::abs(int(a.b) - int(b.b))));
                if (d > maxDelta) maxDelta = d;
                ++samples;
            }
        mPsIdentityFSamples = samples;
        mPsIdentityFMaxDelta = maxDelta;
        mPsPassCallsF = mPsPass.calls;
        mPsPassValidF = mPsPass.validCalls;
        DIA_LOG_INFO("CluicheTest", "RenderTarget3D post F: pass calls=%u valid=%u identity maxDelta=%u stackEnabled=%u", mPsPassCallsF, mPsPassValidF, maxDelta, mPsStackEnabledF);
        break;
    }
    case PsScene::G:
    {
        mPsPassCallsG = mPsPass.calls;
        const int xs[6] = { W / 8, W / 4, W / 2, W * 3 / 4, W / 2, W * 7 / 8 };
        const int ys[6] = { H * 3 / 4, H / 2, H * 3 / 4, H * 3 / 4, H * 7 / 8, H / 2 };
        for (int i = 0; i < 6; ++i)
        {
            std::snprintf(name, sizeof(name), "ps_g_off_%d", i);
            AddProbeFrom(mReadBuf, name, xs[i], ys[i]);
        }
        DIA_LOG_INFO("CluicheTest", "RenderTarget3D post G: pass calls=%u stackEnabled=%u", mPsPassCallsG, mPsStackEnabledG);
        break;
    }
    default:
        break;
    }
}

void RenderTarget3DRenderModule::AddProbe(const char* name, int x, int y)
{
    AddProbeFrom(mReadBuf, name, x, y);
}

void RenderTarget3DRenderModule::AddProbeFrom(const std::vector<uint8_t>& buf, const char* name, int x, int y)
{
    SprProbe p = {};
    std::snprintf(p.name, sizeof(p.name), "%s", name);
    p.x = x;
    p.y = y;
    p.c = Pixel(buf, x, y);
    mProbes.push_back(p);
    DIA_LOG_INFO("CluicheTest", "RenderTarget3D sprite probe %s (%d,%d) = (%u,%u,%u)", p.name, x, y, p.c.r, p.c.g, p.c.b);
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
    fprintf(f, "  \"redirect_ok\": %s, \"no_present_ok\": %s, \"resize_ok\": %s, \"bytes_ok\": %s, \"after_ok\": %s, \"pass_ok\": %s, \"resizes\": %u",
        mResult.redirectOk ? "true" : "false", mResult.noPresentOk ? "true" : "false", mResult.resizeOk ? "true" : "false",
        mResult.bytesOk ? "true" : "false", mResult.afterOk ? "true" : "false", mResult.passOk ? "true" : "false", mResult.resizes);
    fprintf(f, ",\n  \"sprite_numbers\": {\"a_draw_calls\": %u, \"a_instances\": %u, \"c_draw_calls\": %u, \"c_instances\": %u, "
               "\"b_silhouette_mismatch\": %u, \"e_rigid_max_delta\": %u, \"e_flex_diff_pixels\": %u, "
               "\"g_width_px\": %u, \"g_height_px\": %u, \"g_square_width_px\": %u, \"g_square_height_px\": %u, \"g_expected_px\": %u, \"j_draw_calls\": %u, \"j_instances\": %u},\n  \"sprite_probes\": {",
        mADrawCalls, mAInstances, mCDrawCalls, mCInstances, mSilhouetteMismatch, mRigidMaxDelta, mFlexDiffPixels,
        mGWidthPx, mGHeightPx, mGSquareWidthPx, mGSquareHeightPx, mGExpectedPx, mJDrawCalls, mJInstances);
    for (size_t i = 0; i < mProbes.size(); ++i)
        fprintf(f, "%s\n    \"%s\": [%d, %d, %u, %u, %u]", i ? "," : "", mProbes[i].name, mProbes[i].x, mProbes[i].y,
            mProbes[i].c.r, mProbes[i].c.g, mProbes[i].c.b);
    fprintf(f, "\n  },\n  \"heightfield\": {\"chunks\": %u, \"drawn\": %u, \"interior_points\": %u, \"interior_clear\": %u, "
               "\"border_pairs\": %u, \"border_clear\": %u, \"border_max_diff\": %u, \"interior_pairs\": %u, \"interior_max_diff\": %u, "
               "\"horizon_y\": %d, \"skirt_edge_y\": %d, \"horizon_on_probes\": %u, \"horizon_on_clear\": %u, "
               "\"horizon_off_probes\": %u, \"horizon_off_clear\": %u},\n"
               "  \"post\": {\"a_samples\": %u, \"a_max_delta\": %u, \"b_flat_samples\": %u, \"b_ink_flat\": %u, \"b_ink_total\": %u, "
               "\"c_band_samples\": %u, \"c_ink_band\": %u, "
               "\"f_identity_samples\": %u, \"f_identity_max_delta\": %u, \"f_pass_calls\": %u, \"f_pass_valid\": %u, \"f_stack_enabled\": %u, "
               "\"g_pass_calls\": %u, \"g_stack_enabled\": %u, \"post_ms_samples\": %u, \"post_ms_max\": %.4f, \"post_ms_mean\": %.4f}",
        mHfChunks, mHfDrawn, mHfInteriorPoints, mHfInteriorClear, mHfBorderPairs, mHfBorderClear, mHfBorderMaxDiff,
        mHfInteriorPairs, mHfInteriorMaxDiff, mHfHorizonY, mHfSkirtEdgeY, mHfHorizonProbes[0], mHfHorizonClear[0],
        mHfHorizonProbes[1], mHfHorizonClear[1],
        mPsIdentitySamples, mPsIdentityMaxDelta, mPsFlatSamples, mPsInkFlat, mPsInkTotal, mPsBandSamples, mPsInkBand,
        mPsIdentityFSamples, mPsIdentityFMaxDelta, mPsPassCallsF, mPsPassValidF, mPsStackEnabledF,
        mPsPassCallsG, mPsStackEnabledG, mPsPostMsSamples, mPsPostMsMax, mPsPostMsSamples ? mPsPostMsSum / mPsPostMsSamples : 0.0);
    // Instanced Meshes (Feature G). Indices: calls / instances / gauge values per MiScene; box = measured L R T B, expected L R T B.
    auto sc = [](MiScene m) { return static_cast<unsigned>(m); };
    fprintf(f, ",\n  \"instanced\": {\"p1_calls\": %u, \"p1_instances\": %u, \"many_calls\": %u, \"many_instances\": %u, "
               "\"many_gauge_instances\": %u, \"many_gauge_draws\": %u, \"hidden_calls\": %u, \"hidden_instances\": %u, "
               "\"front_calls\": %u, \"front_instances\": %u, \"unknown_calls\": %u, \"unknown_instances\": %u, \"unknown_covered\": %u, "
               "\"p1_covered\": %u, \"p1_mismatch\": %u, \"p1_max_delta\": %u, "
               "\"moved_covered\": %u, \"moved_mismatch\": %u, \"moved_max_delta\": %u, "
               "\"p2_covered\": %u, \"p2_mismatch\": %u, \"p2_max_delta\": %u, "
               "\"y90_covered\": %u, \"y90_mismatch\": %u, \"y90_max_delta\": %u, "
               "\"layer_hidden_diff\": %u, \"layer_front_diff\": %u, "
               "\"many_centres\": %u, \"many_covered\": %u, \"many_gaps\": %u, \"many_gaps_clear\": %u",
        mMiCalls[sc(MiScene::P1Inst)], mMiInstancesDrawn[sc(MiScene::P1Inst)], mMiCalls[sc(MiScene::Many)], mMiInstancesDrawn[sc(MiScene::Many)],
        mMiGaugeInstances[sc(MiScene::Many)], mMiGaugeDrawCalls[sc(MiScene::Many)], mMiCalls[sc(MiScene::LayerHidden)], mMiInstancesDrawn[sc(MiScene::LayerHidden)],
        mMiCalls[sc(MiScene::LayerFront)], mMiInstancesDrawn[sc(MiScene::LayerFront)], mMiCalls[sc(MiScene::LayerUnknown)], mMiInstancesDrawn[sc(MiScene::LayerUnknown)],
        mMiUnknownCovered, mMiCovered[0], mMiMismatch[0], mMiMaxDelta[0], mMiCovered[1], mMiMismatch[1], mMiMaxDelta[1],
        mMiCovered[2], mMiMismatch[2], mMiMaxDelta[2], mMiCovered[3], mMiMismatch[3], mMiMaxDelta[3],
        mMiDiffPixels[0], mMiDiffPixels[1], mMiManyCentres, mMiManyCovered, mMiManyGaps, mMiManyGapsClear);
    const char* const boxNames[4] = { "box_p1", "box_y0", "box_y45", "box_y90" };
    for (int b = 0; b < 4; ++b)
        fprintf(f, ", \"%s\": [%d, %d, %d, %d, %d, %d, %d, %d]", boxNames[b], mMiBox[b][0], mMiBox[b][1], mMiBox[b][2], mMiBox[b][3],
            mMiBox[b][4], mMiBox[b][5], mMiBox[b][6], mMiBox[b][7]);
    fprintf(f, "}\n}\n");
    fclose(f);
}

// ---- Instanced Meshes (Feature G) ----

namespace {
    // The stage's cube (P1) and an off-centre rotated one (P2): reference draw (sim, Matrix44) vs instance (shader maths).
    constexpr float    kMiP1X = 0.0f, kMiP1Y = 0.0f, kMiP1Scale = 2.0f, kMiP1Yaw = 0.0f;
    constexpr float    kMiP2X = 0.9f, kMiP2Y = -0.6f, kMiP2Scale = 1.3f, kMiP2Yaw = 0.6f;
    constexpr float    kMiMovedDx = 0.5f;                // negative control: the instance moved by this much must NOT match the reference
    constexpr float    kMiYawScale = 1.0f, kMiEighthTurn = 0.78539816f, kMiQuarterTurn = 1.57079633f;
    constexpr int      kMiCoverTol = 6;                  // a pixel further than this from the clear colour is covered
    constexpr int      kMiDiffTol = 8;                   // two covered pixels further apart than this count as different
    constexpr int      kMiEdgeMargin = 3;                // instance centres closer to the image edge are not probed
    // Tint / variant scene: five instances on a row, front-face centres probed.
    constexpr float    kMiTintScale = 0.8f;
    // base, red tint, variant 1, variant 2 x tint, out-of-range variant. All beyond |x| = 1.3: the screen centre region is darker (the
    // shadow map's cube footprint, for the normal draw too), which would skew the ratios against the base instance.
    constexpr float    kMiTintX[5] = { -1.8f, -3.6f, 3.0f, 4.2f, 1.8f };
    constexpr uint32_t kMiVariantTable[3] = { Rgb(255, 255, 255), Rgb(0, 255, 0), Rgb(255, 128, 0) };   // entry 0 is never used (variant 0 = base)
    constexpr uint32_t kMiTintRed = Rgb(255, 0, 0), kMiTintHalfRed = Rgb(128, 255, 255), kMiWhite = Rgb(255, 255, 255);
    constexpr uint16_t kMiVariantOutOfRange = 7;         // the table has 3 entries
    // Many instances: one draw, 1200 instances on a grid (tight enough that every centre is on screen).
    constexpr uint32_t kMiManyCols = 50, kMiManyRows = 24;
    constexpr float    kMiManySpacing = 0.2f, kMiManyScale = 0.12f;
    constexpr uint32_t kMiManyGapCols[3] = { 23, 24, 25 };   // gaps between column c and c+1 near the centre (no side faces in the way)
    constexpr uint32_t kMiManyGapRows[4] = { 3, 11, 12, 20 };
    // Layer scenes: a small instance behind / in front of the P1 cube.
    constexpr float    kMiLayerScale = 0.5f, kMiBehindZ = 3.0f, kMiFrontZ = -2.5f;
    constexpr float    kMiFrontX = 1.0f;                // the in-front instance sits beside the cube's centre so it also overlaps clear pixels
    constexpr const char* kMiUnknownLayer = "no_such_layer";

    Dia::Bgfx3D::MeshInstance MakeMi(float x, float y, float z, float scale, float yaw, uint32_t tint, uint16_t variant)
    {
        Dia::Bgfx3D::MeshInstance i = {};
        i.x = x; i.y = y; i.z = z; i.scale = scale; i.yaw = yaw; i.tint = tint; i.variant = variant;
        return i;
    }

    struct MiCompare { uint32_t covered = 0, mismatch = 0, maxDelta = 0, diffPixels = 0; };

    // covered = pixels covered in either image; mismatch = covered in one only; maxDelta = the largest channel delta over
    // pixels covered in both; diffPixels = pixels (covered in either) whose largest channel delta exceeds kMiDiffTol.
    MiCompare MiComparePixels(const std::vector<uint8_t>& a, const std::vector<uint8_t>& b, const uint8_t clearA[3], const uint8_t clearB[3])
    {
        MiCompare c;
        const size_t n = (std::min)(a.size(), b.size()) / 4u;
        for (size_t i = 0; i < n; ++i)
        {
            const uint8_t* pa = &a[i * 4u];
            const uint8_t* pb = &b[i * 4u];
            const bool ca = std::abs(int(pa[0]) - clearA[0]) > kMiCoverTol || std::abs(int(pa[1]) - clearA[1]) > kMiCoverTol || std::abs(int(pa[2]) - clearA[2]) > kMiCoverTol;
            const bool cb = std::abs(int(pb[0]) - clearB[0]) > kMiCoverTol || std::abs(int(pb[1]) - clearB[1]) > kMiCoverTol || std::abs(int(pb[2]) - clearB[2]) > kMiCoverTol;
            if (!ca && !cb)
                continue;
            ++c.covered;
            int d = 0;
            for (int k = 0; k < 3; ++k)
                d = (std::max)(d, std::abs(int(pa[k]) - int(pb[k])));
            if (ca != cb)
                ++c.mismatch;
            else
                c.maxDelta = (std::max)(c.maxDelta, static_cast<uint32_t>(d));
            if (d > kMiDiffTol)
                ++c.diffPixels;
        }
        return c;
    }

    // Bounding box (L, R, T, B pixels, inclusive) of the pixels further than kMiCoverTol from the clear colour; -1 x4 when none.
    void MiMeasureBox(const std::vector<uint8_t>& buf, int w, int h, const uint8_t clear[3], int out[4])
    {
        int l = INT_MAX, r = -1, t = INT_MAX, b = -1;
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x)
            {
                const uint8_t* p = &buf[(static_cast<size_t>(y) * w + x) * 4u];
                if (std::abs(int(p[0]) - clear[0]) > kMiCoverTol || std::abs(int(p[1]) - clear[1]) > kMiCoverTol || std::abs(int(p[2]) - clear[2]) > kMiCoverTol)
                {
                    l = (std::min)(l, x); r = (std::max)(r, x); t = (std::min)(t, y); b = (std::max)(b, y);
                }
            }
        out[0] = r < 0 ? -1 : l; out[1] = r; out[2] = r < 0 ? -1 : t; out[3] = b;
    }

    // Expected silhouette box of the unit cube under the instance transform: the hull of its 8 projected corners.
    void MiExpectedBox(const Dia::Graphics3D::Camera3D& cam, const Dia::Bgfx3D::MeshInstance& inst, float w, float h, int out[4])
    {
        float minX = 1e9f, maxX = -1e9f, minY = 1e9f, maxY = -1e9f;
        for (int c = 0; c < 8; ++c)
        {
            float p[3];
            Dia::Bgfx3D::InstanceTransformPoint(inst, (c & 1) ? 0.5f : -0.5f, (c & 2) ? 0.5f : -0.5f, (c & 4) ? 0.5f : -0.5f, p);
            float sx = 0.0f, sy = 0.0f;
            ProjectToScreen(cam, p[0], p[1], p[2], w, h, sx, sy);
            minX = (std::min)(minX, sx); maxX = (std::max)(maxX, sx); minY = (std::min)(minY, sy); maxY = (std::max)(maxY, sy);
        }
        out[0] = static_cast<int>(std::floor(minX)); out[1] = static_cast<int>(std::ceil(maxX));
        out[2] = static_cast<int>(std::floor(minY)); out[3] = static_cast<int>(std::ceil(maxY));
    }
}

bool RenderTarget3DRenderModule::BeginInstanced()
{
    if (!mCanvas3D->InitInstancedMeshRenderer(mMi))
        return false;
    // AC 8: bgfx.mesh_instances_drawn / bgfx.mesh_instance_draws, injected like the sprite gauges (the stage is the app-side registration point).
    auto& reg = Dia::Observation::Metric::MetricRegistry::Instance();
    mMiGaugeDrawn = reg.RegisterGauge(Dia::Core::StringCRC("bgfx.mesh_instances_drawn"));
    mMiGaugeDraws = reg.RegisterGauge(Dia::Core::StringCRC("bgfx.mesh_instance_draws"));
    mMi.SetMetrics(mMiGaugeDrawn, mMiGaugeDraws);
    mCanvas3D->GetRenderPipeline().SetDefault();   // layer names -> views as the mesh pass expects (drops the post stack file)
    mMiReady = true;
    DIA_LOG_INFO("CluicheTest", "RenderTarget3D: instanced mesh renderer ready");
    return true;
}

void RenderTarget3DRenderModule::DrawInstanced()
{
    if (!mMiReady)
        return;
    // Same camera as the sim's cube scene, and the lighting Canvas3D built for the previous frame's mesh pass
    // (identical to this frame's while the sim's frame data is steady, which the settle ticks guarantee).
    const Dia::Graphics3D::Camera3D camera = MakeCubeSceneCamera(static_cast<float>(mStartW) / static_cast<float>(mStartH));
    mMi.Draw(camera, mCanvas3D->GetRenderPipeline(), mCanvas3D->GetLastMeshLighting());
    mMiLastDraws = mMi.LastDrawCalls();
    mMiLastInstances = mMi.LastInstancesDrawn();
}

void RenderTarget3DRenderModule::SetMiSim(bool cube, float x, float y, float scale, float yaw)
{
    mResult.miCube = cube;
    mResult.miX = x; mResult.miY = y; mResult.miScale = scale; mResult.miYaw = yaw;
}

void RenderTarget3DRenderModule::SetMiInstances(const Dia::Bgfx3D::MeshInstance* inst, uint32_t count)
{
    if (!mMi.SetStaticInstances(Dia::Core::StringCRC("unit_cube"), inst, count))
    {
        DIA_LOG_ERROR("CluicheTest", "RenderTarget3D FAIL: instanced SetStaticInstances rejected %u instances", count);
        mResult.failed = true;
    }
}

void RenderTarget3DRenderModule::ConfigureInstancedScene(MiScene s)
{
    using namespace Dia::Bgfx3D;
    const Dia::Core::StringCRC cube("unit_cube");
    mMi.SetVariantColours(nullptr, 0);
    mMi.SetMeshBinding(cube, Dia::Core::StringCRC("default_3d"), Dia::Core::StringCRC("opaque"));
    auto one = [&](float x, float y, float z, float scale, float yaw)
    {
        const MeshInstance i = MakeMi(x, y, z, scale, yaw, kMiWhite, 0);
        SetMiInstances(&i, 1);
    };
    switch (s)
    {
    case MiScene::P1Ref:    SetMiSim(true, kMiP1X, kMiP1Y, kMiP1Scale, kMiP1Yaw);  SetMiInstances(nullptr, 0); break;
    case MiScene::P1Inst:   SetMiSim(false, 0, 0, 2, 0);                            one(kMiP1X, kMiP1Y, 0.0f, kMiP1Scale, kMiP1Yaw); break;
    case MiScene::P1Moved:  SetMiSim(false, 0, 0, 2, 0);                            one(kMiP1X + kMiMovedDx, kMiP1Y, 0.0f, kMiP1Scale, kMiP1Yaw); break;
    case MiScene::P2Ref:    SetMiSim(true, kMiP2X, kMiP2Y, kMiP2Scale, kMiP2Yaw);  SetMiInstances(nullptr, 0); break;
    case MiScene::P2Inst:   SetMiSim(false, 0, 0, 2, 0);                            one(kMiP2X, kMiP2Y, 0.0f, kMiP2Scale, kMiP2Yaw); break;
    case MiScene::Y0:       SetMiSim(false, 0, 0, 2, 0);                            one(0.0f, 0.0f, 0.0f, kMiYawScale, 0.0f); break;
    case MiScene::Y45:      SetMiSim(false, 0, 0, 2, 0);                            one(0.0f, 0.0f, 0.0f, kMiYawScale, kMiEighthTurn); break;
    case MiScene::Y90:      SetMiSim(false, 0, 0, 2, 0);                            one(0.0f, 0.0f, 0.0f, kMiYawScale, kMiQuarterTurn); break;
    case MiScene::Tint:
    {
        SetMiSim(false, 0, 0, 2, 0);
        mMi.SetVariantColours(kMiVariantTable, 3);
        const MeshInstance inst[5] = {
            MakeMi(kMiTintX[0], 0.0f, 0.0f, kMiTintScale, 0.0f, kMiWhite, 0),                    // base material
            MakeMi(kMiTintX[1], 0.0f, 0.0f, kMiTintScale, 0.0f, kMiTintRed, 0),                  // tint (255,0,0)
            MakeMi(kMiTintX[2], 0.0f, 0.0f, kMiTintScale, 0.0f, kMiWhite, 1),                    // variant 1 = green
            MakeMi(kMiTintX[3], 0.0f, 0.0f, kMiTintScale, 0.0f, kMiTintHalfRed, 2),              // variant 2 (255,128,0) x tint (128,255,255)
            MakeMi(kMiTintX[4], 0.0f, 0.0f, kMiTintScale, 0.0f, kMiWhite, kMiVariantOutOfRange), // out of range: draws like variant 0
        };
        SetMiInstances(inst, 5);
        break;
    }
    case MiScene::Many:
    {
        SetMiSim(false, 0, 0, 2, 0);
        std::vector<MeshInstance> grid;
        grid.reserve(kMiManyCols * kMiManyRows);
        for (uint32_t r = 0; r < kMiManyRows; ++r)
            for (uint32_t c = 0; c < kMiManyCols; ++c)
                grid.push_back(MakeMi((static_cast<float>(c) - (kMiManyCols - 1) * 0.5f) * kMiManySpacing,
                                      (static_cast<float>(r) - (kMiManyRows - 1) * 0.5f) * kMiManySpacing, 0.0f, kMiManyScale, 0.0f, kMiWhite, 0));
        SetMiInstances(grid.data(), static_cast<uint32_t>(grid.size()));
        break;
    }
    case MiScene::LayerHidden: SetMiSim(true, kMiP1X, kMiP1Y, kMiP1Scale, kMiP1Yaw); one(0.0f, 0.0f, kMiBehindZ, kMiLayerScale, 0.0f); break;
    case MiScene::LayerFront:  SetMiSim(true, kMiP1X, kMiP1Y, kMiP1Scale, kMiP1Yaw); one(kMiFrontX, 0.0f, kMiFrontZ, kMiLayerScale, 0.0f); break;
    case MiScene::LayerUnknown:
        SetMiSim(false, 0, 0, 2, 0);
        mMi.SetMeshBinding(cube, Dia::Core::StringCRC("default_3d"), Dia::Core::StringCRC(kMiUnknownLayer));
        one(kMiP1X, kMiP1Y, 0.0f, kMiP1Scale, kMiP1Yaw);   // would cover the centre of the image if it drew
        break;
    default:
        break;
    }
}

void RenderTarget3DRenderModule::EvaluateInstancedScene(MiScene s)
{
    using namespace Dia::Bgfx3D;
    const int W = mStartW, H = mStartH;
    const float w = static_cast<float>(W), h = static_cast<float>(H);
    const Dia::Graphics3D::Camera3D cam = MakeCubeSceneCamera(w / h);
    const unsigned si = static_cast<unsigned>(s);
    const Rgba clear = Pixel(mReadBuf, W - kClearProbeDx, H / 2);
    const uint8_t cl[3] = { clear.r, clear.g, clear.b };
    auto fail = [this](const char* what)
    {
        DIA_LOG_ERROR("CluicheTest", "RenderTarget3D FAIL: %s", what);
        mResult.failed = true;
    };
    auto project = [&](float x, float y, float z, int& px, int& py)
    {
        float sx = 0.0f, sy = 0.0f;
        ProjectToScreen(cam, x, y, z, w, h, sx, sy);
        px = static_cast<int>(sx + 0.5f);
        py = static_cast<int>(sy + 0.5f);
    };
    auto isClear = [&](const Rgba& p) { return Near(p, clear, kMiCoverTol); };

    mMiCalls[si] = mMiLastDraws;
    mMiInstancesDrawn[si] = mMiLastInstances;
    mMiGaugeInstances[si] = mMiGaugeDrawn ? static_cast<uint32_t>(mMiGaugeDrawn->Value() + 0.5) : 0xFFFFFFFFu;
    mMiGaugeDrawCalls[si] = mMiGaugeDraws ? static_cast<uint32_t>(mMiGaugeDraws->Value() + 0.5) : 0xFFFFFFFFu;
    DIA_LOG_INFO("CluicheTest", "RenderTarget3D instanced scene %u: draws=%u instances=%u gauges(drawn=%u, draws=%u) clear(%u,%u,%u)",
        si, mMiLastDraws, mMiLastInstances, mMiGaugeInstances[si], mMiGaugeDrawCalls[si], clear.r, clear.g, clear.b);

    auto parity = [&](const std::vector<uint8_t>& ref, unsigned slot, const char* tag)
    {
        const uint8_t rc[3] = { mMiRefClear.r, mMiRefClear.g, mMiRefClear.b };
        const MiCompare c = MiComparePixels(ref, mReadBuf, rc, cl);
        mMiCovered[slot] = c.covered; mMiMismatch[slot] = c.mismatch; mMiMaxDelta[slot] = c.maxDelta;
        DIA_LOG_INFO("CluicheTest", "RenderTarget3D instanced %s vs reference: covered=%u mismatch=%u maxDelta=%u", tag, c.covered, c.mismatch, c.maxDelta);
        return c;
    };
    auto box = [&](unsigned slot, const MeshInstance& inst, const char* tag)
    {
        int meas[4], expct[4];
        MiMeasureBox(mReadBuf, W, H, cl, meas);
        MiExpectedBox(cam, inst, w, h, expct);
        for (int k = 0; k < 4; ++k) { mMiBox[slot][k] = meas[k]; mMiBox[slot][4 + k] = expct[k]; }
        DIA_LOG_INFO("CluicheTest", "RenderTarget3D instanced %s box measured L%d R%d T%d B%d expected L%d R%d T%d B%d", tag,
            meas[0], meas[1], meas[2], meas[3], expct[0], expct[1], expct[2], expct[3]);
    };

    switch (s)
    {
    case MiScene::P1Ref:
        mMiRef1 = mReadBuf;
        mMiRefClear = clear;
        AddProbeFrom(mReadBuf, "mi_ref_centre", W / 2, H / 2);
        AddProbeFrom(mReadBuf, "mi_clear", W - kClearProbeDx, H / 2);
        break;
    case MiScene::P1Inst:
    {
        const MiCompare c = parity(mMiRef1, 0, "P1");
        box(0, MakeMi(kMiP1X, kMiP1Y, 0.0f, kMiP1Scale, kMiP1Yaw, kMiWhite, 0), "P1");
        if (mMiLastDraws != 1 || mMiLastInstances != 1) fail("instanced P1: expected one draw of one instance");
        if (c.maxDelta > 2) fail("instanced P1: lit pixels differ from the normal draw by more than 2/255");
        break;
    }
    case MiScene::P1Moved:
        parity(mMiRef1, 1, "P1 moved (negative control)");
        break;
    case MiScene::P2Ref:
        mMiRef2 = mReadBuf;
        break;
    case MiScene::P2Inst:
    {
        const MiCompare c = parity(mMiRef2, 2, "P2");
        if (c.maxDelta > 2) fail("instanced P2: lit pixels differ from the normal draw by more than 2/255");
        break;
    }
    case MiScene::Y0:
        mMiY0 = mReadBuf;
        box(1, MakeMi(0.0f, 0.0f, 0.0f, kMiYawScale, 0.0f, kMiWhite, 0), "yaw 0");
        break;
    case MiScene::Y45:
        box(2, MakeMi(0.0f, 0.0f, 0.0f, kMiYawScale, kMiEighthTurn, kMiWhite, 0), "yaw 45");
        break;
    case MiScene::Y90:
    {
        box(3, MakeMi(0.0f, 0.0f, 0.0f, kMiYawScale, kMiQuarterTurn, kMiWhite, 0), "yaw 90");
        const uint8_t rc[3] = { cl[0], cl[1], cl[2] };
        const MiCompare c = MiComparePixels(mMiY0, mReadBuf, rc, cl);   // a quarter turn of a cube is the same cube
        mMiCovered[3] = c.covered; mMiMismatch[3] = c.mismatch; mMiMaxDelta[3] = c.maxDelta;
        DIA_LOG_INFO("CluicheTest", "RenderTarget3D instanced yaw 90 vs yaw 0: covered=%u mismatch=%u maxDelta=%u", c.covered, c.mismatch, c.maxDelta);
        break;
    }
    case MiScene::Tint:
    {
        static const char* const names[5] = { "mi_tint_base", "mi_tint_red", "mi_var1_green", "mi_var2_x_tint", "mi_var_oor" };
        for (int i = 0; i < 5; ++i)
        {
            int px, py;
            project(kMiTintX[i], 0.0f, -kMiTintScale * 0.5f, px, py);
            AddProbeFrom(mReadBuf, names[i], px, py);
        }
        break;
    }
    case MiScene::Many:
    {
        mMiManyCentres = mMiManyCovered = mMiManyGaps = mMiManyGapsClear = 0;
        for (uint32_t r = 0; r < kMiManyRows; ++r)
            for (uint32_t c = 0; c < kMiManyCols; ++c)
            {
                int px, py;
                project((static_cast<float>(c) - (kMiManyCols - 1) * 0.5f) * kMiManySpacing,
                        (static_cast<float>(r) - (kMiManyRows - 1) * 0.5f) * kMiManySpacing, -kMiManyScale * 0.5f, px, py);
                if (px < kMiEdgeMargin || py < kMiEdgeMargin || px >= W - kMiEdgeMargin || py >= H - kMiEdgeMargin)
                    continue;
                ++mMiManyCentres;
                if (!isClear(Pixel(mReadBuf, px, py)))
                    ++mMiManyCovered;
            }
        for (uint32_t gc : kMiManyGapCols)
            for (uint32_t gr : kMiManyGapRows)
            {
                int px, py;
                project((static_cast<float>(gc) + 0.5f - (kMiManyCols - 1) * 0.5f) * kMiManySpacing,
                        (static_cast<float>(gr) - (kMiManyRows - 1) * 0.5f) * kMiManySpacing, -kMiManyScale * 0.5f, px, py);
                ++mMiManyGaps;
                if (isClear(Pixel(mReadBuf, px, py)))
                    ++mMiManyGapsClear;
            }
        if (mMiLastDraws != 1) fail("instanced many: expected one draw call");
        if (mMiLastInstances != kMiManyCols * kMiManyRows) fail("instanced many: instance count wrong");
        if (mMiManyCovered != mMiManyCentres) fail("instanced many: an instance centre is not drawn");
        break;
    }
    case MiScene::LayerHidden:
    {
        const uint8_t rc[3] = { mMiRefClear.r, mMiRefClear.g, mMiRefClear.b };
        mMiDiffPixels[0] = MiComparePixels(mMiRef1, mReadBuf, rc, cl).diffPixels;
        AddProbeFrom(mReadBuf, "mi_layer_hidden", W / 2, H / 2);
        DIA_LOG_INFO("CluicheTest", "RenderTarget3D instanced hidden-behind-cube vs cube alone: %u differing pixels", mMiDiffPixels[0]);
        if (mMiDiffPixels[0] != 0) fail("instanced layer: an instance behind the cube is visible (no depth test against the opaque view)");
        break;
    }
    case MiScene::LayerFront:
    {
        const uint8_t rc[3] = { mMiRefClear.r, mMiRefClear.g, mMiRefClear.b };
        mMiDiffPixels[1] = MiComparePixels(mMiRef1, mReadBuf, rc, cl).diffPixels;
        AddProbeFrom(mReadBuf, "mi_layer_front", W / 2, H / 2);
        DIA_LOG_INFO("CluicheTest", "RenderTarget3D instanced in-front-of-cube vs cube alone: %u differing pixels", mMiDiffPixels[1]);
        break;
    }
    case MiScene::LayerUnknown:
    {
        uint32_t covered = 0;
        for (size_t i = 0; i + 3 < mReadBuf.size(); i += 4)
            if (std::abs(int(mReadBuf[i]) - cl[0]) > kMiCoverTol || std::abs(int(mReadBuf[i + 1]) - cl[1]) > kMiCoverTol || std::abs(int(mReadBuf[i + 2]) - cl[2]) > kMiCoverTol)
                ++covered;
        mMiUnknownCovered = covered;
        DIA_LOG_INFO("CluicheTest", "RenderTarget3D instanced unknown layer: covered pixels %u", covered);
        if (mMiLastDraws != 0 || mMiLastInstances != 0) fail("instanced unknown layer: expected no draw");
        break;
    }
    default:
        break;
    }
}

void RenderTarget3DRenderModule::Teardown()
{
    mSpritesReady = false;
    mHfReady = false;
    mPsReady = false;
    mMiReady = false;
    mMi.Shutdown();
    mPostStack.RemovePass(&mPsPass);
    mPostStack.Shutdown();
    if (mCanvas3D)
        mCanvas3D->SetPostOutputTarget(nullptr);   // unbinds view 9 before the target goes
    if (mPostTarget)
    {
        mPostTarget->Destroy();
        delete mPostTarget;
        mPostTarget = nullptr;
    }
    mHf.Shutdown();
    delete mHfTexture;
    mHfTexture = nullptr;
    mSprites.Shutdown();
    mAtlas.Shutdown();
    if (mCanvas3D)
    {
        mCanvas3D->GetRenderPipeline().SetDefault();   // drop the post pass loaded by the pass phases; restores layer order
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
