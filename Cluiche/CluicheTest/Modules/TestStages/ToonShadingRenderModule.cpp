#include "Modules/TestStages/ToonShadingRenderModule.h"

#include "Modules/KernelModule.h"
#include <DiaApplicationFlow/Application.h>
#include <DiaApplicationFlow/RegistrationMacrosV2.h>
#include <DiaBgfx/Resources/ShaderProgram.h>
#include <DiaBgfx3D/Canvas3D.h>
#include <DiaBgfx3D/RenderPipeline.h>
#include <DiaCore/Time/TimeAbsolute.h>
#include <DiaObservation/Log/DiaLog.h>
#include <DiaToonShading/BandGradeParams.h>
#include <DiaToonShading/GrainParams.h>
#include <DiaToonShading/HatchParams.h>
#include <DiaToonShading/InkParams.h>
#include <DiaToonShading/LightParams.h>
#include <DiaToonShading/LineParams.h>
#include <DiaToonShading/PaletteParams.h>

#include <bgfx/bgfx.h>

namespace CluicheTest {

namespace {
    // Task 2 scene inputs (frequency, octaves, ...). Task 5 replaces these with attribute-bound parameters.
    constexpr float kFrequency  = 6.0f;
    constexpr float kOctaves    = 5.0f;
    constexpr float kLacunarity = 2.0f;
    constexpr float kGain       = 0.5f;
    constexpr float kRidgedMix  = 0.3f;
    constexpr float kDriftX     = 0.011f;    // noise-space drift per tick
    constexpr float kDriftY     = 0.007f;
    // Task 3 composition inputs (stage-owned layout, see fs_toonshading.sc u_toonCompose). Task 5 binds these as attributes.
    constexpr float kLightX = -0.5f, kLightY = 0.6f, kLightZ = 0.7f;   // direction to the light
    constexpr float kHeightScale      = 0.12f;
    constexpr float kIsoLevel         = 0.45f;
    constexpr float kIsoWidthPx       = 2.5f;
    constexpr float kContourInterval  = 0.08f;
    constexpr float kContourWidthPx   = 1.0f;
    constexpr float kHatchSlopeGain   = 0.6f;
    constexpr float kHatchPixelScale  = 0.05f;   // world units per pixel
    constexpr float kHatchStrength    = 0.75f;
    constexpr float kInkWeight        = 1.0f;
    constexpr float kInkR = 0.05f, kInkG = 0.04f, kInkB = 0.08f;
    constexpr float kPaperLevel       = 0.9f;
    // Task 4 colour and surface inputs. Task 5 binds these as attributes.
    constexpr float kPrimaryR = 0.80f,   kPrimaryG = 0.72f,   kPrimaryB = 0.52f;   // sand
    constexpr float kSecondaryR = 0.42f, kSecondaryG = 0.62f, kSecondaryB = 0.38f; // moss
    constexpr float kAccentR = 0.78f,    kAccentG = 0.36f,    kAccentB = 0.28f;    // clay
    constexpr float kPaletteScale = 3.0f, kPaletteSecondary = 0.5f, kPaletteAccent = 0.7f, kPaletteSoftness = 0.05f;
    constexpr float kGradeSat0 = -0.5f, kGradeSat1 = 0.0f, kGradeSat2 = 0.35f, kGradeSat3 = 0.7f;   // by height band
    constexpr float kGradeT0 = 0.25f, kGradeT1 = 0.4f, kGradeT2 = 0.55f, kGradeT3 = 0.7f, kGradeWidth = 0.08f;
    constexpr float kGrainStrength = 0.12f, kGrainCells = 512.0f;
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
    mViewId = mCanvas3D->GetRenderPipeline().ViewIdForLayer(Dia::Core::StringCRC("decal"));
    DIA_LOG_INFO("CluicheTest", "ToonShading: program loaded (backend %s), drawing on view %u", backend, static_cast<unsigned>(mViewId));
    return Dia::ApplicationFlow::StartResult::kReady;
}

void ToonShadingRenderModule::DoUpdate(const Dia::SimTime::RenderTimeContext& /*ctx*/)
{
    if (!mCanvas3D || !mProgram || !mProgram->IsValid() || mResult.failed)
        return;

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

    const float t = static_cast<float>(mTicks);
    const float scene[8] = {
        kFrequency, kDriftX * t, kDriftY * t, kOctaves,
        kLacunarity, kGain, kRidgedMix, 0.0f,
    };
    bgfx::UniformHandle u; u.idx = mSceneUniform;
    bgfx::setUniform(u, scene, 2);

    // Library parameter groups: packed with the library's own Pack() layout (defaults mirror the sidecars).
    // Task 5 replaces these default-constructed structs with attribute-bound ToonParamBlocks.
    const auto setPacked = [](uint16_t idx, const auto& params, uint16_t slots) {
        float data[12] = {};
        Dia::ToonShading::SlotWriter w(data, slots);
        params.Pack(w);
        bgfx::UniformHandle h; h.idx = idx;
        bgfx::setUniform(h, data, slots);
    };
    setPacked(mLightUniform, Dia::ToonShading::LightParams{}, 1);
    setPacked(mHatchUniform, Dia::ToonShading::HatchParams{}, 2);
    setPacked(mInkUniform, Dia::ToonShading::InkParams{}, 1);
    setPacked(mLineUniform, Dia::ToonShading::LineParams{}, 1);

    Dia::ToonShading::PaletteParams palette;
    palette.noiseScale = kPaletteScale;
    palette.secondaryThreshold = kPaletteSecondary;
    palette.accentThreshold = kPaletteAccent;
    palette.edgeSoftness = kPaletteSoftness;
    setPacked(mPaletteUniform, palette, 2);
    Dia::ToonShading::BandGradeParams grade;
    grade.threshold0 = kGradeT0; grade.threshold1 = kGradeT1; grade.threshold2 = kGradeT2; grade.threshold3 = kGradeT3;
    grade.sat0 = kGradeSat0; grade.sat1 = kGradeSat1; grade.sat2 = kGradeSat2; grade.sat3 = kGradeSat3;
    grade.width = kGradeWidth;
    setPacked(mBandGradeUniform, grade, 3);
    Dia::ToonShading::GrainParams grain;
    grain.strength = kGrainStrength;
    grain.cellsPerUv = kGrainCells;
    setPacked(mGrainUniform, grain, 1);
    const float paletteColours[12] = {
        kPrimaryR, kPrimaryG, kPrimaryB, 0.f,
        kSecondaryR, kSecondaryG, kSecondaryB, 0.f,
        kAccentR, kAccentG, kAccentB, 0.f,
    };
    bgfx::UniformHandle upc; upc.idx = mPaletteColoursUniform;
    bgfx::setUniform(upc, paletteColours, 3);

    const float compose[16] = {
        kLightX, kLightY, kLightZ, kHeightScale,
        kIsoLevel, kIsoWidthPx, kContourInterval, kContourWidthPx,
        kHatchSlopeGain, kHatchPixelScale, kHatchStrength, kInkWeight,
        kInkR, kInkG, kInkB, kPaperLevel,
    };
    bgfx::UniformHandle uc; uc.idx = mComposeUniform;
    bgfx::setUniform(uc, compose, 4);

    // Per-technique toggles (ramp, hatch, ink, contours | palette, grade, grain, unused): all on by default.
    const float toggles[8] = { 1.f, 1.f, 1.f, 1.f, 1.f, 1.f, 1.f, 0.f };
    bgfx::UniformHandle ut; ut.idx = mTogglesUniform;
    bgfx::setUniform(ut, toggles, 2);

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
        for (uint16_t* idx : { &mSceneUniform, &mComposeUniform, &mTogglesUniform, &mLightUniform, &mHatchUniform, &mInkUniform, &mLineUniform, &mPaletteUniform, &mPaletteColoursUniform, &mBandGradeUniform, &mGrainUniform })
            *idx = 0xFFFF;
        (void)mProgram.release();   // ~ShaderProgram would call bgfx::destroy on a freed context
        return;
    }
    for (uint16_t* idx : { &mSceneUniform, &mComposeUniform, &mTogglesUniform, &mLightUniform, &mHatchUniform, &mInkUniform, &mLineUniform, &mPaletteUniform, &mPaletteColoursUniform, &mBandGradeUniform, &mGrainUniform })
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
}

} // namespace CluicheTest

namespace { using ToonShadingRenderModule_ = CluicheTest::ToonShadingRenderModule; using ToonShadingResult_ = CluicheTest::ToonShadingResult; }
DIA_MODULE(ToonShadingRenderModule_);
DIA_STREAM_TYPE(ToonShadingResult_);
DIA_DESCRIBE(ToonShadingRenderModule_::kTypeId, "Draws the ToonShadingTestStage full-screen height-field shader.");
