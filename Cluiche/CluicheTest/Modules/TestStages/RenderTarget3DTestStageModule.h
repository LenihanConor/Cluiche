#pragma once
#include "Modules/TestStages/TestStageModuleBase.h"
#include "Modules/TestStages/RenderTarget3DResult.h"
#include <DiaApplicationFlow/PUAffinity.h>
#include <DiaCore/CRC/StringCRC.h>
#include <DiaStreams/StreamWriter.h>
#include <DiaStreams/StreamReader.h>
#include <DiaStreams/ServiceStreamReader.h>
#include <DiaGraphics3D/FrameData3D.h>
#include <DiaMesh3D/Mesh3DAssetHandler.h>
#include <atomic>

namespace CluicheTest {

// Sim half of the scene-render-target stage: submits a lit cube plus a debug 2D rectangle on top of it
// to the real Canvas3D frame loop and reports the result of the render-thread sequence run by
// RenderTarget3DRenderModule. The backbuffer pixel checks (AC 4, AC 8, present on/off) are made by
// the E2E scenario on the captured PNGs.
class RenderTarget3DTestStageModule : public TestStageModuleBase
{
public:
    static const Dia::Core::StringCRC kTypeId;
    static constexpr Dia::ApplicationFlow::PUAffinity kAllowedPUs = Dia::ApplicationFlow::PUAffinity::kSim;
    static constexpr const char* kDescription = "Canvas3D scene render target in a real window: redirect, present, UI on top, resizes, capture";
    explicit RenderTarget3DTestStageModule(const Dia::Core::StringCRC& instanceId);

protected:
    bool AreDependenciesReady() override;
    Dia::Core::StringCRC GetStageName() const override;
    unsigned int GetBudgetFrames() const override { return 1400; }
    const Dia::Core::StringCRC* GetCheckpointNames(unsigned int& outCount) const override;
    void OnStart(Dia::Automation::AutomationService* service) override;
    void OnUpdate(float deltaTime) override;
    void OnStop() override;
    void OnConnectStreams(Dia::ApplicationFlow::Application& app) override;

private:
    Dia::ApplicationFlow::StreamWriter<Dia::Graphics3D::FrameData3D>                mRenderOutput{this, "SimToRender3D"};
    Dia::ApplicationFlow::StreamReader<RenderTarget3DResult>                        mResultInput{this, "RenderTarget3DResult"};
    Dia::ApplicationFlow::ServiceStreamReader<Dia::Mesh3D::Mesh3DAssetHandler>      mMeshHandlerService{this, "KernelMeshHandler"};

    Dia::Graphics3D::FrameData3D mFrame;
    std::atomic<int>             mOutcome{0};   // 0 pending, 1 passed, 2 failed
    char                         mSummary[160] = "pending";
};

} // namespace CluicheTest
