// Heavy owner headers first: RandomStream.h (via WorldGenerationModule.h) breaks if a windows min/max macro is already defined.
#include "World/WorldGen/WorldGenerationModule.h"
#include "Debug/DebugSections/CowDebugSectionsModule.h"
#include "Testbeds/WeatherTestbed/WeatherTestbedCard.h"

#ifdef DIA_DEBUG

#include <DiaApplicationFlow/Application.h>
#include <DiaApplicationFlow/IApplicationControl.h>
#include <DiaApplicationFlow/ProcessingUnit.h>
#include <DiaApplicationFlow/RegistrationMacrosV2.h>
#include <DiaObservation/Log/DiaLog.h>

namespace CoW {

const Dia::Core::StringCRC CowDebugSectionsModule::kTypeId("CowDebugSectionsModule");

CowDebugSectionsModule::CowDebugSectionsModule(const Dia::Core::StringCRC& instanceId)
    : SimModule(instanceId)
{}

CowDebugSectionsModule::~CowDebugSectionsModule() = default;

void CowDebugSectionsModule::OnConnectStreams(Dia::ApplicationFlow::Application& app)
{
    mLayerRegistryStream.Connect(app);
}

DebugSections::CowDebugSectionSet::Owners CowDebugSectionsModule::BuildOwners()
{
    DebugSections::CowDebugSectionSet::Owners owners;
    owners.gameSpeed = mGameSpeedRef.Get();
    owners.worldStep = mWorldStepRef.Get();
    owners.worldBundle = mWorldBundleRef.Get();
    owners.worldGen = mWorldGenRef.Get();
    owners.weather = mWeatherRef.Get();
    // Launch rows: the preset comes from Application::GetCurrentPreset (cached at start); scenario / watch / mode are
    // whatever the stage recorded through SetLaunchRecord (empty until it does).
    owners.launch = [this]() {
        DebugSections::WorldLaunchInfo info;
        info.preset = mLaunchPreset;
        info.scenario = mLaunchScenario;
        info.watch = mLaunchWatch;
        info.mode = mLaunchMode;
        return info;
    };
    if (WeatherTestbedModule* testbed = mTestbedRef.Get())
    {
        owners.worldAugment = WeatherTestbedCard::MakeWorldAugment(*testbed);
    }
    return owners;
}

void CowDebugSectionsModule::DoUpdate(const Dia::SimTime::SimTimeContext&)
{
    if (!mLayerRegistryLogged && Dia::CellLayers::FindCellLayerRegistry(mLayerRegistryStream) != nullptr)
    {
        mLayerRegistryLogged = true;
        DIA_LOG_INFO("CoW", "CowDebugSectionsModule: CellLayerRegistry stream connected, layer tool refs resolve");
    }
    mSet.Update();
}

Dia::ApplicationFlow::StartResult CowDebugSectionsModule::DoStart()
{
    Cluiche::AppFlow::VisualDebuggerModule* vd = mVisualDebuggerRef.Get();
    if (!vd)
    {
        DIA_LOG_WARNING("CoW", "CowDebugSectionsModule: VisualDebuggerModule not present, no shared debug sections registered");
        return Dia::ApplicationFlow::StartResult::kReady;
    }

    mSet.Resolver().SetLayerRegistryProvider([this]() -> const Dia::CellLayers::CellLayerRegistry* {
        return Dia::CellLayers::FindCellLayerRegistry(mLayerRegistryStream);
    });
    // kParam: resolved by the set's ParamSourceRegistry (worldgen and weather files are added at Start).
    mLaunchPreset.clear();
    if (Dia::ApplicationFlow::IApplicationControl* app = GetApplication())
    {
        const Dia::Core::StringCRC preset = app->GetCurrentPreset();
        if (preset != Dia::Core::StringCRC::kZero)
        {
            mLaunchPreset = preset.AsChar();
        }
    }

    mSet.Start(vd->GetSectionRegistry(),
               [vd](const Dia::VisualDebugger::IToolRefResolver* resolver) { vd->SetToolRefResolver(resolver); },
               BuildOwners());
    return Dia::ApplicationFlow::StartResult::kReady;
}

Dia::ApplicationFlow::StopResult CowDebugSectionsModule::DoStop()
{
    // Unregister only while VisualDebuggerModule is alive (it owns the registry); otherwise just drop our objects.
    if (mVisualDebuggerRef.Get())
    {
        mSet.Stop();
    }
    else
    {
        mSet.Detach();
    }
    return Dia::ApplicationFlow::StopResult::kDone;
}

} // namespace CoW

namespace { using CowDebugSectionsModule_ = CoW::CowDebugSectionsModule; }
DIA_MODULE(CowDebugSectionsModule_);
DIA_DESCRIBE(CowDebugSectionsModule_::kTypeId, "Registers CoW shared debug panel sections and the tool-ref resolver");

#endif // DIA_DEBUG
