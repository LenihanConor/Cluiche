#pragma once
#include "Modules/TestStages/TestStageModuleBase.h"
#include "Modules/TestStages/ToonShadingResult.h"
#include "Modules/TestStages/ToonShadingParams.h"
#include <DiaApplicationFlow/ModuleRefV2.h>
#include <DiaApplicationFlow/PUAffinity.h>
#include <DiaCore/CRC/StringCRC.h>
#include <DiaStreams/StreamWriter.h>
#include <DiaStreams/StreamReader.h>
#include <DiaGraphics3D/FrameData3D.h>

#ifdef DIA_DEBUG
#include "Modules/VisualDebuggerModule.h"
#include "Modules/DomainStateRelayModule.h"
#include "Modules/SimQueryHostModule.h"
#include "Modules/TestStages/ToonShadingDebugDomain.h"
#include <memory>
#endif

namespace CluicheTest {

// Sim half of the ToonShading stage: keeps the Canvas3D frame loop running (empty frame), reports the render
// half's status, and OWNS every look parameter (ToonShadingParamSet, loaded from the stage's params/ sidecars). Each Sim
// frame it publishes the packed parameters to the render half over the "ToonShadingParams" FrameStream. The panel
// (ToonShadingDebugDomain, via the state relay) and the cluichetest.toonshading.* sim-hosted commands change values here,
// on SimPU, so the render thread never shares mutable state with them.
// The render half (ToonShadingRenderModule) draws the animated height field full-screen.
class ToonShadingTestStageModule : public TestStageModuleBase
{
public:
    static const Dia::Core::StringCRC kTypeId;
    static constexpr Dia::ApplicationFlow::PUAffinity kAllowedPUs = Dia::ApplicationFlow::PUAffinity::kSim;
    static constexpr const char* kDescription = "DiaToonShading showcase: one animated procedural height field shaded with the toon shader library";
    explicit ToonShadingTestStageModule(const Dia::Core::StringCRC& instanceId);

protected:
    Dia::Core::StringCRC GetStageName() const override;
    // stage.holdOpen lifts the budget so a live tweak session is not timed out.
    unsigned int GetBudgetFrames() const override { return HoldOpen() ? 0xFFFFFFFFu : kHoldFrames + 450; }
    const Dia::Core::StringCRC* GetCheckpointNames(unsigned int& outCount) const override;
    void OnStart(Dia::Automation::AutomationService* service) override;
    void OnUpdate(float deltaTime) override;
    void OnStop() override;
    void OnConnectStreams(Dia::ApplicationFlow::Application& app) override;

private:
    // Frames the stage stays up after the first frames are drawn (~15 s at 30 Hz): long enough for a live tweak
    // session (E2E or by hand) before the automation release returns to Boot.
    static constexpr unsigned int kHoldFrames = 450;
    // Frames to wait for the stage_root alias before the parameter load fails the stage (~2 s at 60 Hz).
    static constexpr unsigned int kParamLoadAttempts = 120;

    void TryLoadParams();
    bool HoldOpen() const;

    Dia::ApplicationFlow::StreamWriter<Dia::Graphics3D::FrameData3D> mRenderOutput{this, "SimToRender3D"};
    Dia::ApplicationFlow::StreamReader<ToonShadingResult>            mResultInput{this, "ToonShadingResult"};
    Dia::ApplicationFlow::StreamWriter<ToonShadingParamFrame>        mParamsOutput{this, "ToonShadingParams"};

    Dia::Graphics3D::FrameData3D mFrame;
    int                          mOutcome = 0;   // 0 pending, 1 passed, 2 shader load failed, 3 parameter load failed
    ToonShadingParamSet          mParams;
    ToonShadingParamFrame        mParamFrame;
    uint32_t                     mPublishedRevision = 0;
    unsigned int                 mHoldFrames = 0;
    bool                         mParamsLoaded = false;
    unsigned int                 mParamLoadAttempts = 0;
    bool                         mWasHeld = false;

#ifdef DIA_DEBUG
    void TryBuildPanel();   // retried each frame until the relay's channel is up (it starts after this module)
    void TeardownPanel();
    void RegisterCommands();
    void UnregisterCommands();

    Dia::ApplicationFlow::ModuleRef<Cluiche::AppFlow::VisualDebuggerModule>   mVisualDebuggerRef{this};
    Dia::ApplicationFlow::ModuleRef<Cluiche::AppFlow::DomainStateRelayModule> mStateRelayRef{this};
    Dia::ApplicationFlow::ModuleRef<Cluiche::AppFlow::SimQueryHostModule>     mSimQueryHostRef{this};
    std::unique_ptr<ToonShadingDebugDomain> mDomain;
    Dia::VisualDebugger::IDebugDomain*      mPanelDomain = nullptr;   // owned by the relay; null when not attached
    bool                                    mDomainRegistered = false;
    bool                                    mPanelGaveUp = false;
    unsigned int                            mPanelAttempts = 0;
    bool                                    mCommandsRegistered = false;
#endif
};

} // namespace CluicheTest
