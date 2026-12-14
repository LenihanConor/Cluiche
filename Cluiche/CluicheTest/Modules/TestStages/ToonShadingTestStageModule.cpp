#include "Modules/TestStages/ToonShadingTestStageModule.h"

#include <DiaApplicationFlow/Application.h>
#include <DiaApplicationFlow/RegistrationMacrosV2.h>
#include <DiaAutomation/AutomationService.h>
#include <DiaCore/Time/TimeAbsolute.h>
#include <DiaObservation/Log/DiaLog.h>

#include <DiaCore/FilePath/PathStore.h>
#include <cstdlib>
#include <string>

#ifdef DIA_DEBUG
#include <DiaAPI/CommandRegistry/ValueParam.h>
#include <DiaDebugServer/SimHelpInfo.h>
#endif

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
    mPublishedRevision = 0;
    mHoldFrames = 0;
    mParamsLoaded = false;
    mParamLoadAttempts = 0;
    mWasHeld = false;
    TryLoadParams();

    service->RegisterCheckpoint(this, Dia::Core::StringCRC("test.toon_shading.passed"),
        [this]() -> Dia::Automation::CheckpointResult {
            return { mOutcome == 1, mOutcome == 1 ? "height field drawn" : (mOutcome == 2 ? "shader load failed" : (mOutcome == 3 ? "parameter load failed" : "pending")),
                     mOutcome == 1 ? 1.0f : 0.0f };
        });
}

// Parameters: ranges and defaults come from the sidecars under <stage_root>/params (TOON-006). The asset service
// registers the stage_root alias on stage entry, which can land after this module starts, so a missing alias is
// retried each frame for kParamLoadAttempts frames. A load fault, or the alias never appearing, fails the stage.
void ToonShadingTestStageModule::TryLoadParams()
{
    std::string error;
    const Dia::Core::Path::Alias alias("stage_root");
    if (!Dia::Core::PathStore::IsPathAliasRegistered(alias))
    {
        if (++mParamLoadAttempts < kParamLoadAttempts)
            return;
        error = "path alias 'stage_root' is not registered";
    }
    else
    {
        const std::string dir = std::string(Dia::Core::PathStore::ResolvePathToCString(alias)) + "/params";
        mParamsLoaded = mParams.LoadFromDirectory(dir, error);
    }
    if (!mParamsLoaded)
    {
        DIA_LOG_ERROR("CluicheTest", "ToonShadingTestStage: parameter load failed: %s", error.c_str());
        mOutcome = 3;
        return;
    }
    if (mParamLoadAttempts > 0)
        DIA_LOG_INFO("CluicheTest", "ToonShadingTestStage: parameters loaded after waiting %u frames for stage_root", mParamLoadAttempts);
#ifdef DIA_DEBUG
    mPanelAttempts = 0;
    mPanelGaveUp = false;
    mDomain = std::make_unique<ToonShadingDebugDomain>(mParams);
    RegisterCommands();
#endif
}

bool ToonShadingTestStageModule::HoldOpen() const
{
    float v = 0.0f;
    return mParamsLoaded && mParams.Get("stage.holdOpen", v) && v >= 0.5f;
}

void ToonShadingTestStageModule::OnUpdate(float /*deltaTime*/)
{
    // Empty 3D frame: keeps Canvas3D clearing and ordering its views; the field itself is drawn render-side.
    mFrame.Clear();
    mRenderOutput.Write(mFrame, Dia::Core::TimeAbsolute::Zero());

    if (!mParamsLoaded && mOutcome != 3)
        TryLoadParams();

#ifdef DIA_DEBUG
    if (mParamsLoaded && !mDomainRegistered && !mPanelGaveUp)
        TryBuildPanel();
#endif

    // Publish the packed parameters every frame (a FrameStream value); repack only when something changed.
    if (mParamsLoaded)
    {
        if (mParams.Revision() != mPublishedRevision)
        {
            mParams.Pack(mParamFrame);
            mPublishedRevision = mParams.Revision();
        }
        mParamsOutput.Write(mParamFrame, Dia::Core::TimeAbsolute::Zero());
    }

    if (IsResolved())
        return;
    if (mOutcome == 3)
    {
        ReportFailed();
        return;
    }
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
        if (mOutcome != 1)
        {
            DIA_LOG_INFO("CluicheTest", "ToonShadingTestStage: height field drawn (%u frames)", r->frames);
            mOutcome = 1;   // the checkpoint passes now; the stage stays up for kHoldFrames so the parameters can be tweaked live
            mHoldFrames = 0;
        }
        else if (HoldOpen())
        {
            if (!mWasHeld)
                DIA_LOG_INFO("CluicheTest", "ToonShadingTestStage: held open (stage.holdOpen); set it to 0 to finish");
            mWasHeld = true;
        }
        else if (mWasHeld || ++mHoldFrames >= kHoldFrames)
            ReportPassed();   // released from a hold, or the normal hold elapsed
    }
}

void ToonShadingTestStageModule::OnStop()
{
#ifdef DIA_DEBUG
    UnregisterCommands();
    TeardownPanel();
#endif
    mFrame.Clear();
    mRenderOutput.Write(mFrame, Dia::Core::TimeAbsolute::Zero());
}

void ToonShadingTestStageModule::OnConnectStreams(Dia::ApplicationFlow::Application& app)
{
    TestStageModuleBase::OnConnectStreams(app);
    mRenderOutput.Connect(app);
    mResultInput.Connect(app);
    mParamsOutput.Connect(app);
}

#ifdef DIA_DEBUG

void ToonShadingTestStageModule::TryBuildPanel()
{
    // The DebugDomain registry is read on Main, so it gets the relay's snapshot adapter, never the live domain. The
    // relay hands out an adapter only once its state channel exists, which is after this module's DoStart: retry.
    Cluiche::AppFlow::DomainStateRelayModule* relay = mStateRelayRef.Get();
    auto* vd = mVisualDebuggerRef.Get();
    if (mDomain && relay != nullptr && vd != nullptr)
    {
        mPanelDomain = relay->Attach(*mDomain);
        if (mPanelDomain != nullptr)
        {
            vd->RegisterDomain(*mPanelDomain);
            mDomainRegistered = true;
            DIA_LOG_INFO("CluicheTest", "ToonShadingTestStage: parameter panel registered (%u controls)", mParams.ControlCount());
            return;
        }
    }
    constexpr unsigned kMaxAttempts = 600;   // ~20 s at 30 Hz
    if (++mPanelAttempts >= kMaxAttempts)
    {
        mPanelGaveUp = true;
        DIA_LOG_ERROR("CluicheTest", "ToonShadingTestStage: DomainStateRelay or VisualDebugger unavailable - the parameter panel cannot appear");
    }
}

void ToonShadingTestStageModule::TeardownPanel()
{
    if (mDomainRegistered && mPanelDomain != nullptr)
    {
        if (auto* vd = mVisualDebuggerRef.Get())
            vd->UnregisterDomain(*mPanelDomain);
    }
    mDomainRegistered = false;
    if (mPanelDomain != nullptr && mDomain)
    {
        if (auto* relay = mStateRelayRef.Get())
            relay->Detach(*mDomain);   // drops the adapter and stops publishing before the domain is destroyed
    }
    mPanelDomain = nullptr;
    mDomain.reset();
}

namespace {
    constexpr const char* kSetCommand = "cluichetest.toonshading.set";
    constexpr const char* kRestoreCommand = "cluichetest.toonshading.restore";
    constexpr const char* kGetQuery = "cluichetest.toonshading.get";

    bool ReadNumber(const Json::Value& v, float& out)
    {
        if (v.isNumeric()) { out = v.asFloat(); return true; }
        if (v.isString())
        {
            char* end = nullptr;
            const std::string text = v.asString();
            const float f = std::strtof(text.c_str(), &end);
            if (end != text.c_str() && *end == '\0') { out = f; return true; }
        }
        return false;
    }
}

// Sim-hosted commands: the handlers run on SimPU (inside the host's DoUpdate), beside the parameter set, so a value set
// by name from DiaAPI / the DebugServer / E2E never races the Sim frame that packs it.
void ToonShadingTestStageModule::RegisterCommands()
{
    Cluiche::AppFlow::SimQueryHostModule* host = mSimQueryHostRef.Get();
    if (host == nullptr)
    {
        DIA_LOG_WARNING("CluicheTest", "ToonShadingTestStage: SimQueryHostModule unavailable - cluichetest.toonshading.* commands not served");
        return;
    }
    static const Dia::API::ValueParam kSetParams[] = {
        { "key", "string", true, "Attribute key, e.g. light.bandCount, hatch.strokeAngle, stage.inkOn (see cluichetest.toonshading.get)" },
        { "value", "float", true, "New value; clamped to the sidecar range, whole for int and bool (0 or 1) attributes" } };
    static const Dia::API::ValueParam kKeyParam[] = {
        { "key", "string", false, "Attribute key (default: all)" } };

    Dia::DebugServer::SimHelpInfo help;
    help.meta.category = "cluichetest";
    help.meta.owner = "CluicheTest";

    help.meta.description = "Set one ToonShading look attribute by key; applied on the next frame. Returns {key, applied, clamped}.";
    help.meta.params = kSetParams; help.meta.paramCount = 2;
    help.meta.effect = Dia::API::CommandEffect::kControl;
    const bool setOk = host->RegisterCommand(kSetCommand, help, [this](const Json::Value& params) -> Json::Value
    {
        Json::Value out(Json::objectValue);
        float value = 0.0f;
        if (!params.isObject() || !params["key"].isString() || !ReadNumber(params["value"], value))
        {
            out["error"] = "needs {key:string, value:number}";
            return out;
        }
        float applied = 0.0f;
        switch (mParams.Set(params["key"].asCString(), value, &applied))
        {
        case ToonShadingParamSet::SetResult::UnknownKey: out["error"] = "unknown key '" + params["key"].asString() + "'"; break;
        case ToonShadingParamSet::SetResult::Rejected:   out["error"] = "value rejected (not a finite number)"; break;
        default:
            out["key"] = params["key"].asString();
            out["applied"] = applied;
            out["clamped"] = (applied != value);
            break;
        }
        return out;
    });

    help.meta.description = "Restore ToonShading attributes to the stage's starting values (one key, or all). Returns {restored}.";
    help.meta.params = kKeyParam; help.meta.paramCount = 1;
    help.meta.effect = Dia::API::CommandEffect::kControl;
    const bool restoreOk = host->RegisterCommand(kRestoreCommand, help, [this](const Json::Value& params) -> Json::Value
    {
        Json::Value out(Json::objectValue);
        if (params.isObject() && params["key"].isString())
        {
            if (!mParams.Restore(params["key"].asCString()))
            {
                out["error"] = "unknown key '" + params["key"].asString() + "'";
                return out;
            }
            out["restored"] = params["key"].asString();
        }
        else
        {
            mParams.RestoreAll();
            out["restored"] = "all";
        }
        return out;
    });

    help.meta.description = "Read ToonShading attributes. With key: {key, value, min, max, default}; without: {controls:[...]} for every attribute.";
    const bool getOk = host->RegisterQuery(kGetQuery, help, [this](const Json::Value& params) -> Json::Value
    {
        if (params.isObject() && params["key"].isString())
            return mParams.DescribeJson(params["key"].asCString());
        Json::Value out(Json::objectValue);
        out["revision"] = mParams.Revision();
        out["controls"] = mParams.ControlsJson();
        return out;
    });

    mCommandsRegistered = setOk || restoreOk || getOk;
    if (!(setOk && restoreOk && getOk))
        DIA_LOG_ERROR("CluicheTest", "ToonShadingTestStage: cluichetest.toonshading.* registration failed (set %d, restore %d, get %d)", setOk, restoreOk, getOk);
}

void ToonShadingTestStageModule::UnregisterCommands()
{
    if (!mCommandsRegistered)
        return;
    if (Cluiche::AppFlow::SimQueryHostModule* host = mSimQueryHostRef.Get())
    {
        host->UnregisterQuery(kSetCommand);   // handlers capture this
        host->UnregisterQuery(kRestoreCommand);
        host->UnregisterQuery(kGetQuery);
    }
    mCommandsRegistered = false;
}

#endif // DIA_DEBUG

} // namespace CluicheTest

namespace { using ToonShadingTestStageModule_ = CluicheTest::ToonShadingTestStageModule; }
DIA_MODULE(ToonShadingTestStageModule_);
