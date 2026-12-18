#include "Testbeds/WorldGenTestbed/WorldGenTestbedModule.h"

#include <DiaApplicationFlow/Application.h>
#include <DiaApplicationFlow/ProcessingUnit.h>
#include <DiaApplicationFlow/RegistrationMacrosV2.h>
#include <DiaInput/EKey.h>
#include <DiaGraphics/CellField/CellFieldRegistry.h>
#include <DiaValueSchema/ValueSchemaService.h>
#include <DiaObservation/Log/DiaLog.h>
#include <DiaObservation/Capture/DiaCapture.h>

namespace CoW {

const Dia::Core::StringCRC WorldGenTestbedModule::kTypeId("WorldGenTestbedModule");

WorldGenTestbedModule::WorldGenTestbedModule(const Dia::Core::StringCRC& instanceId)
    : SimModule(instanceId)
{}

Dia::ApplicationFlow::StartResult WorldGenTestbedModule::DoStart()
{
    using Dia::ApplicationFlow::StartResult;
    using LoadState = Cluiche::AppFlow::AssetLoadStatus::State;

    if (!mWaitLogged)
    {
        DIA_LOG_INFO("WGEN", "WorldGenTestbedModule: waiting for stage assets");
        mWaitLogged = true;
    }

    if (!mAssetRuntime.IsAvailable() || !mAssetLoadStatus.IsAvailable())
        return StartResult::kLoading;

    const Cluiche::AppFlow::AssetLoadStatus& status = mAssetLoadStatus.Get();
    if (status.stageId != Dia::Core::StringCRC("WorldGenTestbed"))
        return StartResult::kLoading;

    if (status.state == LoadState::kFailed)
    {
        DIA_LOG_ERROR("WGEN", "WorldGenTestbedModule: stage asset load failed");
        return StartResult::kFailed;
    }
    if (status.state != LoadState::kComplete)
        return StartResult::kLoading;

#ifdef DIA_DEBUG
    // Wait (bounded) for the relay and visual debugger; without them the stage still works headless.
    if (!mPanelAdapter && !TryBuildPanel(mPanelWaitFrames >= 299))
    {
        if (++mPanelWaitFrames < 300)
            return StartResult::kLoading;
        if (!mPanelWarned)
        {
            DIA_LOG_WARNING("WGEN", "WorldGenTestbedModule: state relay / visual debugger unavailable - World Generation card not shown");
            mPanelWarned = true;
        }
    }
#endif

    mExitRequested = false;
    DIA_LOG_INFO("WGEN", "WorldGenTestbedModule: started (WorldGenTestbed stage running, %u assets) - press Escape to return to Boot",
                 status.loaded);
    return StartResult::kReady;
}

void WorldGenTestbedModule::DoUpdate(const Dia::SimTime::SimTimeContext& ctx)
{
#ifdef DIA_DEBUG
    if (mViewHost)
        mViewHost->Update(ctx);   // size check, input -> camera -> pointer frame (the viewer draws from the debug layer)
#else
    (void)ctx;
#endif

    if (mExitRequested)
        return;

    if (Cluiche::AppFlow::InputStreamModule* input = mInput.Get())
    {
        if (input->WasKeyPressed(Dia::Input::EKey::Escape))
        {
            DIA_LOG_INFO("WGEN", "WorldGenTestbedModule: Escape pressed - returning to Boot");
            mExitRequested = true;
            NavigateTo(Dia::Core::StringCRC("Boot"));
        }
    }
}

Dia::ApplicationFlow::StopResult WorldGenTestbedModule::DoStop()
{
    DIA_LOG_INFO("WGEN", "WorldGenTestbedModule: stopped");
    mWaitLogged = false;
#ifdef DIA_DEBUG
    TeardownPanel();
#endif
    return Dia::ApplicationFlow::StopResult::kDone;
}

#ifdef DIA_DEBUG
bool WorldGenTestbedModule::TryBuildPanel(bool finalAttempt)
{
    WorldGenerationModule* wg = mWorldGen.Get();
    Cluiche::AppFlow::DomainStateRelayModule* relay = mStateRelay.Get();
    Cluiche::AppFlow::VisualDebuggerModule* vd = mVisualDebugger.Get();
    if (wg == nullptr || relay == nullptr || vd == nullptr)
        return false;

    // The map view needs services that publish a few frames after start; wait for them unless this is the last attempt.
    const bool viewReady = Dia::CellLayers::FindCellLayerRegistry(mLayerRegistryStream) != nullptr &&
                           mCellFieldStream.IsAvailable() && mCamera.Get() != nullptr;
    if (!viewReady && !finalAttempt)
        return false;

    auto domain = std::make_unique<WorldGenDebugDomain>(*wg);
    Dia::VisualDebugger::IDebugDomain* adapter = relay->Attach(*domain);
    if (adapter == nullptr)
    {
        DIA_LOG_WARNING("WGEN", "WorldGenTestbedModule: DomainStateRelay has no free slot - World Generation card not shown");
        mPanelWarned = true;
        return false;
    }
    mPanelDomainImpl = std::move(domain);
    mPanelAdapter = adapter;

    if (viewReady && TryBuildView(*vd))
    {
        mPanelDomainImpl->SetView(mViewHost.get());
    }
    else if (!mViewWarned)
    {
        DIA_LOG_WARNING("WGEN", "WorldGenTestbedModule: map view unavailable (CellLayerRegistry / CellFieldRegistry / Camera2D) - card works without the viewer");
        mViewWarned = true;
    }

    RegisterViewQuery();
    vd->RegisterDomain(*adapter);
    mPanelRegistered = true;
    DIA_LOG_INFO("WGEN", "WorldGenTestbedModule: World Generation card registered with the visual debugger");
    return true;
}

bool WorldGenTestbedModule::TryBuildView(Cluiche::AppFlow::VisualDebuggerModule& vd)
{
    WorldGenerationModule* wg = mWorldGen.Get();
    WorldGenViewHost::Deps deps;
    deps.registry  = Dia::CellLayers::FindCellLayerRegistry(mLayerRegistryStream);
    deps.cellField = mCellFieldStream.IsAvailable() ? &mCellFieldStream.Get() : nullptr;
    deps.schema    = mSchemaStream.IsAvailable() ? &mSchemaStream.Get() : nullptr;
    if (Cluiche::AppFlow::SimQueryHostModule* host = mSimQueryHost.Get())
    {
        mViewRegistrar = std::make_unique<WorldGenMirrorRegistrar>(*host);
        deps.registrar = mViewRegistrar.get();
    }
    deps.camera = mCamera.Get();
    deps.input  = mInput.Get();
    deps.sharedGrid = &wg->HexGridOwner();   // one grid for every registrant of this world
    if (deps.schema == nullptr)
        DIA_LOG_WARNING("WGEN", "WorldGenTestbedModule: no ValueSchemaService - map layers show without schema data");

    mViewHost = std::make_unique<WorldGenViewHost>(wg->GetSession(), deps);
    if (!mViewHost->Build())
    {
        mViewHost.reset();
        mViewRegistrar.reset();
        return false;
    }
    vd.GetLayerManager().Register(&mViewHost->DebugLayer(), 10, Dia::Core::StringCRC("WorldGenTestbed"));
    mViewLayerRegistered = true;
    if (CowDebugSectionsModule* sections = mDebugSections.Get())
    {
        if (Dia::CellLayers::CellLayerViewerDomain* viewer = mViewHost->Viewer())
            sections->SetViewerDomain(viewer, mViewHost.get());   // shared `viewer` section; cleared in TeardownView
    }
    // The `viewer` section's body is the viewer domain's own state read from the domain map, so the domain is relayed to Main
    // and registered like any other card (the page hides its separate card while a card uses the section). Same attach /
    // register pattern as the World Generation card; detached again in TeardownView.
    if (Dia::CellLayers::CellLayerViewerDomain* viewer = mViewHost->Viewer())
    {
        if (Cluiche::AppFlow::DomainStateRelayModule* relay = mStateRelay.Get())
        {
            if (Dia::VisualDebugger::IDebugDomain* adapter = relay->Attach(*viewer))
            {
                vd.RegisterDomain(*adapter);
                mViewerAdapter = adapter;
            }
            else
            {
                DIA_LOG_WARNING("WGEN", "WorldGenTestbedModule: DomainStateRelay has no free slot - viewer section has no source domain");
            }
        }
    }
    return true;
}

void WorldGenTestbedModule::RegisterViewQuery()
{
    Cluiche::AppFlow::SimQueryHostModule* host = mSimQueryHost.Get();
    if (host == nullptr || mViewQueryRegistered)
        return;
    Dia::DebugServer::SimHelpInfo help;
    help.meta.description = "World generation map view status: built, layerVersion (revision last uploaded), uploadCount, readFailures, "
                       "droppedCount (largest DebugDraw dropped count seen), gridWidth/gridHeight, colourMode, selection";
    help.meta.category = "worldgen";
    help.meta.owner = "WorldGenTestbedModule";
    help.meta.noArgs = true;
    mViewQueryRegistered = host->RegisterQuery("cow.worldgen.view", help, [this](const Json::Value&) -> Json::Value
    {
        Json::Value r(Json::objectValue);
        r["success"] = true;
        const bool built = mViewHost && mViewHost->IsBuilt();
        r["built"] = built;
        if (built)
        {
            r["layerVersion"] = mViewHost->LayerVersion();
            r["uploadCount"] = mViewHost->UploadCount();
            r["readFailures"] = static_cast<Json::UInt64>(mViewHost->ReadFailures());
            r["droppedCount"] = mViewHost->DroppedCount();
            const auto d = mViewHost->Grid().Dimensions();
            r["gridWidth"] = d.width;
            r["gridHeight"] = d.height;
            r["colourMode"] = mViewHost->GetColourMode();
            int x = 0, y = 0;
            if (mViewHost->GetSelection(x, y))
            {
                r["selection"]["x"] = x;
                r["selection"]["y"] = y;
            }
            else
            {
                r["selection"] = Json::Value(Json::nullValue);
            }
        }
        return r;
    });
    if (!mViewQueryRegistered)
        DIA_LOG_ERROR("WGEN", "WorldGenTestbedModule: cow.worldgen.view registration rejected by SimQueryHost");

    // Acceptance screenshots: queue a DiaObservation frame capture; the PNG lands in <out>/captures/run/<tag>.png.
    Dia::DebugServer::SimHelpInfo capHelp;
    capHelp.meta.description = "Queue a frame capture of the next presented frame under {tag} (PNG written to captures/run/<tag>.png)";
    capHelp.meta.category = "worldgen";
    capHelp.meta.owner = "WorldGenTestbedModule";
    if (!host->RegisterQuery("cow.worldgen.capture", capHelp, [](const Json::Value& args) -> Json::Value
    {
        Json::Value r(Json::objectValue);
        const std::string tag = args.isObject() && args["tag"].isString() ? args["tag"].asString() : std::string();
        auto* cm = Dia::Observation::SessionManager::GetActiveCaptureManager();
        if (tag.empty() || cm == nullptr)
        {
            r["success"] = false;
            r["error"] = tag.empty() ? "tag is required" : "no active capture manager";
            return r;
        }
        Dia::Observation::Capture::CaptureMetadata meta;
        meta.tag = Dia::Core::StringCRC(tag.c_str());
        meta.trigger = Dia::Observation::Capture::TriggerSource::kCode;
        strncpy_s(meta.context, sizeof(meta.context), "worldgen acceptance", _TRUNCATE);
        const auto status = cm->RequestCapture(meta);
        r["success"] = status == Dia::Observation::Capture::CaptureRequestStatus::kAccepted;
        r["status"] = static_cast<int>(status);
        return r;
    }))
        DIA_LOG_ERROR("WGEN", "WorldGenTestbedModule: cow.worldgen.capture registration rejected by SimQueryHost");
}

void WorldGenTestbedModule::UnregisterViewQuery()
{
    if (!mViewQueryRegistered)
        return;
    if (auto* host = mSimQueryHost.Get())
    {
        host->UnregisterQuery("cow.worldgen.view");
        host->UnregisterQuery("cow.worldgen.capture");
    }
    mViewQueryRegistered = false;
}

void WorldGenTestbedModule::TeardownView()
{
    UnregisterViewQuery();
    if (mViewerAdapter != nullptr)
    {
        if (auto* vd = mVisualDebugger.Get())
            vd->UnregisterDomain(*mViewerAdapter);
        if (mViewHost)
        {
            if (Dia::CellLayers::CellLayerViewerDomain* viewer = mViewHost->Viewer())
            {
                if (auto* relay = mStateRelay.Get())
                    relay->Detach(*viewer);
            }
        }
        mViewerAdapter = nullptr;
    }
    if (CowDebugSectionsModule* sections = mDebugSections.Get())
        sections->SetViewerDomain(nullptr);   // before the host (and its viewer domain) is destroyed
    if (mViewLayerRegistered)
    {
        if (auto* vd = mVisualDebugger.Get())
            vd->GetLayerManager().Unregister(mViewHost->DebugLayer().GetLayerName());
        mViewLayerRegistered = false;
    }
    if (mPanelDomainImpl)
        mPanelDomainImpl->SetView(nullptr);
    if (mViewHost)
        mViewHost->Teardown();   // viewer + uploader + cells.* commands, before the relay detaches the domain
    mViewHost.reset();
    mViewRegistrar.reset();      // after the host: Teardown unregisters through it
}

void WorldGenTestbedModule::TeardownPanel()
{
    TeardownView();
    if (mPanelRegistered && mPanelAdapter != nullptr)
    {
        if (auto* vd = mVisualDebugger.Get())
            vd->UnregisterDomain(*mPanelAdapter);
    }
    if (mPanelAdapter != nullptr && mPanelDomainImpl)
    {
        if (auto* relay = mStateRelay.Get())
            relay->Detach(*mPanelDomainImpl);   // before the domain is destroyed
    }
    mPanelRegistered = false;
    mPanelAdapter = nullptr;
    mPanelDomainImpl.reset();
    mPanelWaitFrames = 0;
    mPanelWarned = false;
    mViewWarned = false;
}
#endif

void WorldGenTestbedModule::NavigateTo(const Dia::Core::StringCRC& target)
{
    // Same rule as SimNavigationHandlerModule: while AutomationModule holds
    // navigation, a plain TransitionTo() would wait on the guard forever.
    if (mAutomation.IsAvailable() && mAutomation.Get().IsHolding())
        mAutomation.Get().ReleaseNavigationHold(target);
    else
        TransitionTo(target);
}

void WorldGenTestbedModule::OnConnectStreams(Dia::ApplicationFlow::Application& app)
{
    mAssetLoadStatus.Connect(app);
    mAssetRuntime.Connect(app);
    mAutomation.Connect(app);
#ifdef DIA_DEBUG
    mCellFieldStream.Connect(app);
    mSchemaStream.Connect(app);
    mLayerRegistryStream.Connect(app);
#endif
}

} // namespace CoW

namespace { using WorldGenTestbedModule_ = CoW::WorldGenTestbedModule; }
DIA_MODULE(WorldGenTestbedModule_);
DIA_DESCRIBE(WorldGenTestbedModule_::kTypeId, "Placeholder logic for the WorldGenTestbed stage: logs on start, idles, Escape returns to Boot.");
