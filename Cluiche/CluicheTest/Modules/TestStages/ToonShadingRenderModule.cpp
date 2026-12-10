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
    if (mSceneUniform != 0xFFFF)
    {
        bgfx::UniformHandle u; u.idx = mSceneUniform;
        bgfx::destroy(u);
        mSceneUniform = 0xFFFF;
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
