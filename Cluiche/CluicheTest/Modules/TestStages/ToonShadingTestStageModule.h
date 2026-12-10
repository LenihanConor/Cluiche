#pragma once
#include "Modules/TestStages/TestStageModuleBase.h"
#include "Modules/TestStages/ToonShadingResult.h"
#include <DiaApplicationFlow/PUAffinity.h>
#include <DiaCore/CRC/StringCRC.h>
#include <DiaStreams/StreamWriter.h>
#include <DiaStreams/StreamReader.h>
#include <DiaGraphics3D/FrameData3D.h>

namespace CluicheTest {

// Sim half of the ToonShading stage: keeps the Canvas3D frame loop running (empty frame) and reports the render
// half's status. The render half (ToonShadingRenderModule) draws the animated height field full-screen.
class ToonShadingTestStageModule : public TestStageModuleBase
{
public:
    static const Dia::Core::StringCRC kTypeId;
    static constexpr Dia::ApplicationFlow::PUAffinity kAllowedPUs = Dia::ApplicationFlow::PUAffinity::kSim;
    static constexpr const char* kDescription = "DiaToonShading showcase: one animated procedural height field shaded with the toon shader library";
    explicit ToonShadingTestStageModule(const Dia::Core::StringCRC& instanceId);

protected:
    Dia::Core::StringCRC GetStageName() const override;
    unsigned int GetBudgetFrames() const override { return 300; }
    const Dia::Core::StringCRC* GetCheckpointNames(unsigned int& outCount) const override;
    void OnStart(Dia::Automation::AutomationService* service) override;
    void OnUpdate(float deltaTime) override;
    void OnStop() override;
    void OnConnectStreams(Dia::ApplicationFlow::Application& app) override;

private:
    Dia::ApplicationFlow::StreamWriter<Dia::Graphics3D::FrameData3D> mRenderOutput{this, "SimToRender3D"};
    Dia::ApplicationFlow::StreamReader<ToonShadingResult>            mResultInput{this, "ToonShadingResult"};

    Dia::Graphics3D::FrameData3D mFrame;
    int                          mOutcome = 0;   // 0 pending, 1 passed, 2 failed
};

} // namespace CluicheTest
