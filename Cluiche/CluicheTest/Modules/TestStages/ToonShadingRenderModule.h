#pragma once
#include <DiaApplicationFlow/RenderModule.h>
#include <DiaApplicationFlow/PUAffinity.h>
#include <DiaStreams/StreamWriter.h>
#include <DiaStreams/ServiceStreamReader.h>
#include <DiaCore/CRC/StringCRC.h>
#include <DiaGraphics/Interface/ICanvas.h>
#include "Modules/TestStages/ToonShadingResult.h"
#include "Modules/TestStages/ToonShadingParams.h"
#include <DiaStreams/StreamReader.h>
#include <cstdint>
#include <memory>

namespace Dia { namespace Bgfx { class ShaderProgram; } }
namespace Dia { namespace Bgfx3D { class Canvas3D; } }

namespace CluicheTest {

// Render-thread half of ToonShadingTestStage: draws the full-screen quad with the stage-owned fragment shader
// (fs_toonshading, composed from the DiaToonShading includes) into the Canvas3D "decal" pipeline view. bgfx
// resources may only be touched on the render thread. Every look value arrives from the sim half as a packed
// ToonShadingParamFrame over the "ToonShadingParams" FrameStream (the sim half owns the attribute sets); this module
// only copies those floats into uniforms. Nothing is drawn until the first frame arrives.
class ToonShadingRenderModule : public Dia::ApplicationFlow::RenderModule
{
public:
    static const Dia::Core::StringCRC kTypeId;
    static constexpr Dia::ApplicationFlow::PUAffinity kAllowedPUs = Dia::ApplicationFlow::PUAffinity::kRender;
    static constexpr const char* kDescription = "Draws the ToonShadingTestStage full-screen height-field shader";
    explicit ToonShadingRenderModule(const Dia::Core::StringCRC& instanceId);
    ~ToonShadingRenderModule() override;

protected:
    Dia::ApplicationFlow::StartResult DoStart() override;
    void DoUpdate(const Dia::SimTime::RenderTimeContext& ctx) override;
    Dia::ApplicationFlow::StopResult DoStop() override;
    void OnConnectStreams(Dia::ApplicationFlow::Application& app) override;

private:
    void Teardown();

    Dia::ApplicationFlow::StreamWriter<ToonShadingResult>               mResultOutput{this, "ToonShadingResult"};
    Dia::ApplicationFlow::ServiceStreamReader<Dia::Graphics::ICanvas>   mCanvasService{this, "KernelCanvas"};
    Dia::ApplicationFlow::StreamReader<ToonShadingParamFrame>           mParamsInput{this, "ToonShadingParams"};

    Dia::Bgfx3D::Canvas3D*                      mCanvas3D = nullptr;
    std::unique_ptr<Dia::Bgfx::ShaderProgram>   mProgram;
    uint16_t                                    mSceneUniform = 0xFFFF;   // bgfx uniform handle index (vec4[2])
    uint16_t                                    mComposeUniform = 0xFFFF;
    uint16_t                                    mTogglesUniform = 0xFFFF;
    uint16_t                                    mLightUniform = 0xFFFF;
    uint16_t                                    mHatchUniform = 0xFFFF;
    uint16_t                                    mInkUniform = 0xFFFF;
    uint16_t                                    mLineUniform = 0xFFFF;
    uint16_t                                    mPaletteUniform = 0xFFFF;
    uint16_t                                    mPaletteColoursUniform = 0xFFFF;
    uint16_t                                    mBandGradeUniform = 0xFFFF;
    uint16_t                                    mGrainUniform = 0xFFFF;
    uint16_t                                    mShadowUniform = 0xFFFF;
    uint16_t                                    mExtraUniform = 0xFFFF;
    uint16_t                                    mViewId = 0;
    unsigned                                    mTicks = 0;               // simulated-time source: tick count, not wall clock
    ToonShadingResult                           mResult;
    ToonShadingParamFrame                       mParams;                  // latest frame from the sim half
    bool                                        mHaveParams = false;
};

} // namespace CluicheTest
