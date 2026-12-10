#include "Modules/TestStages/ToonShadingTestStageModule.h"

#include <DiaApplicationFlow/Application.h>
#include <DiaApplicationFlow/RegistrationMacrosV2.h>
#include <DiaAutomation/AutomationService.h>
#include <DiaCore/Time/TimeAbsolute.h>
#include <DiaObservation/Log/DiaLog.h>

namespace CluicheTest {

const Dia::Core::StringCRC ToonShadingTestStageModule::kTypeId("ToonShadingTestStageModule");

ToonShadingTestStageModule::ToonShadingTestStageModule(const Dia::Core::StringCRC& instanceId)
    : TestStageModuleBase(instanceId)
{}

Dia::Core::StringCRC ToonShadingTestStageModule::GetStageName() const
{
    return Dia::Core::StringCRC("ToonShadingTestStage");
}

const Dia::Core::StringCRC* ToonShadingTestStageModule::GetCheckpointNames(unsigned int& outCount) const
{
    static const Dia::Core::StringCRC names[] = {
        Dia::Core::StringCRC("test.toon_shading.passed")
    };
    outCount = 1;
    return names;
}

void ToonShadingTestStageModule::OnStart(Dia::Automation::AutomationService* service)
{
    mOutcome = 0;
    service->RegisterCheckpoint(this, Dia::Core::StringCRC("test.toon_shading.passed"),
        [this]() -> Dia::Automation::CheckpointResult {
            return { mOutcome == 1, mOutcome == 1 ? "height field drawn" : (mOutcome == 2 ? "shader load failed" : "pending"),
                     mOutcome == 1 ? 1.0f : 0.0f };
        });
}

void ToonShadingTestStageModule::OnUpdate(float /*deltaTime*/)
{
    // Empty 3D frame: keeps Canvas3D clearing and ordering its views; the field itself is drawn render-side.
    mFrame.Clear();
    mRenderOutput.Write(mFrame, Dia::Core::TimeAbsolute::Zero());

    if (IsResolved())
        return;
    const ToonShadingResult* r = mResultInput.FetchLatest();
    if (!r)
        return;
    if (r->failed)
    {
        DIA_LOG_ERROR("CluicheTest", "ToonShadingTestStage: render half reported a shader load failure");
        mOutcome = 2;
        ReportFailed();
    }
    else if (r->ready)
    {
        DIA_LOG_INFO("CluicheTest", "ToonShadingTestStage: height field drawn (%u frames)", r->frames);
        mOutcome = 1;
        ReportPassed();
    }
}

void ToonShadingTestStageModule::OnStop()
{
    mFrame.Clear();
    mRenderOutput.Write(mFrame, Dia::Core::TimeAbsolute::Zero());
}

void ToonShadingTestStageModule::OnConnectStreams(Dia::ApplicationFlow::Application& app)
{
    TestStageModuleBase::OnConnectStreams(app);
    mRenderOutput.Connect(app);
    mResultInput.Connect(app);
}

} // namespace CluicheTest

namespace { using ToonShadingTestStageModule_ = CluicheTest::ToonShadingTestStageModule; }
DIA_MODULE(ToonShadingTestStageModule_);
