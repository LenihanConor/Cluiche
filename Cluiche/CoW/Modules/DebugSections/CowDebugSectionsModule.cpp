// Heavy owner headers first: RandomStream.h (via WorldGenerationModule.h) breaks if a windows min/max macro is already defined.
#include "Modules/WorldGen/WorldGenerationModule.h"
#include "Modules/DebugSections/CowDebugSectionsModule.h"

#ifdef DIA_DEBUG

#include <DiaApplicationFlow/Application.h>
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
    return owners;
}

void CowDebugSectionsModule::DoUpdate(const Dia::SimTime::SimTimeContext&)
{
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
    // kParam: no Sim-reachable index of bound DiaAttribute sidecars exists yet (each system keeps its own
    // ParameterFile privately); the param provider stays unset, so param refs read as unresolved.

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
