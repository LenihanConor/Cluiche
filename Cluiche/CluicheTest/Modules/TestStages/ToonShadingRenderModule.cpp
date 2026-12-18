#include "Modules/TestStages/ToonShadingRenderModule.h"

#include "Modules/KernelModule.h"
#include <DiaApplicationFlow/Application.h>
#include <DiaApplicationFlow/RegistrationMacrosV2.h>
#include <DiaBgfx/Resources/ShaderProgram.h>
#include <DiaBgfx3D/Canvas3D.h>
#include <DiaBgfx3D/RenderPipeline.h>
#include <DiaCore/Time/TimeAbsolute.h>
#include <DiaObservation/Log/DiaLog.h>

#include <bgfx/bgfx.h>

#include <cstring>

namespace CluicheTest {

namespace {
    constexpr unsigned kReadyFrames = 10;
    constexpr const char* kShaderRoot = "assets/shaders";   // Canvas default cooked shader root
}

const Dia::Core::StringCRC ToonShadingRenderModule::kTypeId("ToonShadingRenderModule");

ToonShadingRenderModule::ToonShadingRenderModule(const Dia::Core::StringCRC& instanceId)
    : RenderModule(instanceId)
{}

ToonShadingRenderModule::~ToonShadingRenderModule() = default;

Dia::ApplicationFlow::StartResult ToonShadingRenderModule::DoStart()
{
    if (!mCanvasService.IsAvailable())
        return Dia::ApplicationFlow::StartResult::kLoading;
    mCanvas3D = static_cast<Dia::Bgfx3D::Canvas3D*>(&mCanvasService.Get());
    if (!mCanvas3D->IsInitialised())
        return Dia::ApplicationFlow::StartResult::kLoading;

    mResult = ToonShadingResult{};
    mTicks = 0;
    mHaveParams = false;
    mProgram = std::make_unique<Dia::Bgfx::ShaderProgram>();
    const char* backend = "dx11";
    switch (bgfx::getRendererType())
    {
    case bgfx::RendererType::Direct3D12: backend = "dx12"; break;
    case bgfx::RendererType::Vulkan:     backend = "vulkan"; break;
    default: break;
    }
    if (!mProgram->Load(kShaderRoot, backend, "toonshading", "toonshading"))
    {
        DIA_LOG_ERROR("CluicheTest", "ToonShading: shader program load failed (backend %s)", backend);
        mResult.failed = true;
        mResultOutput.Write(mResult, Dia::Core::TimeAbsolute::Zero());
        return Dia::ApplicationFlow::StartResult::kReady;
    }
    mSceneUniform = bgfx::createUniform("u_toonScene", bgfx::UniformType::Vec4, 2).idx;
    mComposeUniform = bgfx::createUniform("u_toonCompose", bgfx::UniformType::Vec4, 4).idx;
    mTogglesUniform = bgfx::createUniform("u_toonToggles", bgfx::UniformType::Vec4, 2).idx;
    mLightUniform = bgfx::createUniform("u_toonLight", bgfx::UniformType::Vec4, 1).idx;
    mHatchUniform = bgfx::createUniform("u_toonHatch", bgfx::UniformType::Vec4, 2).idx;
    mInkUniform = bgfx::createUniform("u_toonInk", bgfx::UniformType::Vec4, 1).idx;
    mLineUniform = bgfx::createUniform("u_toonLine", bgfx::UniformType::Vec4, 1).idx;
    mPaletteUniform = bgfx::createUniform("u_toonPalette", bgfx::UniformType::Vec4, 2).idx;
    mPaletteColoursUniform = bgfx::createUniform("u_toonPaletteColours", bgfx::UniformType::Vec4, 3).idx;
    mBandGradeUniform = bgfx::createUniform("u_toonBandGrade", bgfx::UniformType::Vec4, 3).idx;
    mGrainUniform = bgfx::createUniform("u_toonGrain", bgfx::UniformType::Vec4, 1).idx;
    mShadowUniform = bgfx::createUniform("u_toonShadow", bgfx::UniformType::Vec4, 2).idx;
    mExtraUniform = bgfx::createUniform("u_toonExtra", bgfx::UniformType::Vec4, ToonStageParams::kExtraSlots).idx;
    mViewId = mCanvas3D->GetRenderPipeline().ViewIdForLayer(Dia::Core::StringCRC("decal"));
    DIA_LOG_INFO("CluicheTest", "ToonShading: program loaded (backend %s), drawing on view %u", backend, static_cast<unsigned>(mViewId));
    return Dia::ApplicationFlow::StartResult::kReady;
}

void ToonShadingRenderModule::DoUpdate(const Dia::SimTime::RenderTimeContext& /*ctx*/)
{
    if (!mCanvas3D || !mProgram || !mProgram->IsValid() || mResult.failed)
        return;

    if (const ToonShadingParamFrame* latest = mParamsInput.FetchLatest())
    {
        mParams = *latest;
        mHaveParams = true;
    }
    if (!mHaveParams)
        return;   // the sim half has not published yet (or failed to load the sidecars: it then fails the stage)

    bgfx::VertexLayout layout;
    layout.begin()
        .add(bgfx::Attrib::Position, 3, bgfx::AttribType::Float)
        .add(bgfx::Attrib::TexCoord0, 2, bgfx::AttribType::Float)
        .end();
    if (bgfx::getAvailTransientVertexBuffer(6, layout) < 6)
        return;
    bgfx::TransientVertexBuffer tvb;
    bgfx::allocTransientVertexBuffer(&tvb, 6, layout);
    struct V { float x, y, z, u, v; };
    V* q = reinterpret_cast<V*>(tvb.data);
    q[0] = { -1.f, -1.f, 0.f, 0.f, 1.f };
    q[1] = {  1.f, -1.f, 0.f, 1.f, 1.f };
    q[2] = {  1.f,  1.f, 0.f, 1.f, 0.f };
    q[3] = { -1.f, -1.f, 0.f, 0.f, 1.f };
    q[4] = {  1.f,  1.f, 0.f, 1.f, 0.f };
    q[5] = { -1.f,  1.f, 0.f, 0.f, 0.f };

    // Every uniform is a straight copy of a packed array the sim half produced from the attribute sets. The only value
    // computed here is the noise-space offset (ResolveSceneOffset): pinned time or drift RATE * tick count, plus the seed.
    const auto set = [](uint16_t idx, const float* data, uint16_t slots) {
        bgfx::UniformHandle h; h.idx = idx;
        bgfx::setUniform(h, data, slots);
    };
    const float* stage = mParams.stage;
    float scene[ToonStageParams::kSceneSlots * 4];
    std::memcpy(scene, stage + ToonStageParams::kSceneSlot * 4, sizeof(scene));
    const ToonSceneOffset offset = ResolveSceneOffset(stage, mTicks);   // pinned time + seed, or drift * tick
    scene[1] = offset.x;
    scene[2] = offset.y;
    set(mSceneUniform, scene, ToonStageParams::kSceneSlots);
    set(mComposeUniform, stage + ToonStageParams::kComposeSlot * 4, ToonStageParams::kComposeSlots);
    set(mPaletteColoursUniform, stage + ToonStageParams::kPaletteColourSlot * 4, ToonStageParams::kPaletteColourSlots);
    set(mTogglesUniform, stage + ToonStageParams::kToggleSlot * 4, ToonStageParams::kToggleSlots);
    set(mExtraUniform, stage + ToonStageParams::kExtraSlot * 4, ToonStageParams::kExtraSlots);
    set(mLightUniform, mParams.light, 1);
    set(mHatchUniform, mParams.hatch, 2);
    set(mInkUniform, mParams.ink, 1);
    set(mLineUniform, mParams.line, 1);
    set(mPaletteUniform, mParams.palette, 2);
    set(mBandGradeUniform, mParams.bandGrade, 3);
    set(mGrainUniform, mParams.grain, 1);
    set(mShadowUniform, mParams.shadow, 2);

    const uint16_t w = static_cast<uint16_t>(Cluiche::AppFlow::KernelModule::GetWindowWidth());
    const uint16_t h = static_cast<uint16_t>(Cluiche::AppFlow::KernelModule::GetWindowHeight());
    bgfx::setViewRect(mViewId, 0, 0, w, h);
    bgfx::setVertexBuffer(0, &tvb, 0, 6);
    bgfx::setState(BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A);
    bgfx::ProgramHandle ph; ph.idx = mProgram->GetProgramHandle();
    bgfx::submit(mViewId, ph);

    ++mTicks;
    mResult.frames = mTicks;
    mResult.ready = mTicks >= kReadyFrames;
    mResultOutput.Write(mResult, Dia::Core::TimeAbsolute::Zero());
}

void ToonShadingRenderModule::Teardown()
{
    // RenderModule (which owns the Canvas) can stop before this module: bgfx is then already shut down and has
    // freed every handle, so destroying them again would dereference a dead context. Drop them without destroying.
    if (!mCanvas3D || !mCanvas3D->IsInitialised())
    {
        for (uint16_t* idx : { &mSceneUniform, &mComposeUniform, &mTogglesUniform, &mLightUniform, &mHatchUniform, &mInkUniform, &mLineUniform, &mPaletteUniform, &mPaletteColoursUniform, &mBandGradeUniform, &mGrainUniform, &mShadowUniform, &mExtraUniform })
            *idx = 0xFFFF;
        (void)mProgram.release();   // ~ShaderProgram would call bgfx::destroy on a freed context
        return;
    }
    for (uint16_t* idx : { &mSceneUniform, &mComposeUniform, &mTogglesUniform, &mLightUniform, &mHatchUniform, &mInkUniform, &mLineUniform, &mPaletteUniform, &mPaletteColoursUniform, &mBandGradeUniform, &mGrainUniform, &mShadowUniform, &mExtraUniform })
    {
        if (*idx != 0xFFFF)
        {
            bgfx::UniformHandle u; u.idx = *idx;
            bgfx::destroy(u);
            *idx = 0xFFFF;
        }
    }
    mProgram.reset();
}

Dia::ApplicationFlow::StopResult ToonShadingRenderModule::DoStop()
{
    Teardown();
    mCanvas3D = nullptr;
    mResult = ToonShadingResult{};
    mResultOutput.Write(mResult, Dia::Core::TimeAbsolute::Zero());
    return Dia::ApplicationFlow::StopResult::kDone;
}

void ToonShadingRenderModule::OnConnectStreams(Dia::ApplicationFlow::Application& app)
{
    mResultOutput.Connect(app);
    mCanvasService.Connect(app);
    mParamsInput.Connect(app);
}

} // namespace CluicheTest

namespace { using ToonShadingRenderModule_ = CluicheTest::ToonShadingRenderModule; using ToonShadingResult_ = CluicheTest::ToonShadingResult; }
DIA_MODULE(ToonShadingRenderModule_);
DIA_STREAM_TYPE(ToonShadingResult_);
namespace { using ToonShadingParamFrame_ = CluicheTest::ToonShadingParamFrame; }
DIA_STREAM_TYPE(ToonShadingParamFrame_);
DIA_DESCRIBE(ToonShadingRenderModule_::kTypeId, "Draws the ToonShadingTestStage full-screen height-field shader.");
