#pragma once

#ifdef DIA_DEBUG

#include <DiaApplicationFlow/SimModule.h>
#include <DiaApplicationFlow/PUAffinity.h>
#include <DiaApplicationFlow/ModuleRefV2.h>
#include <DiaCore/CRC/StringCRC.h>
#include <DiaCore/SimTime/SimTimeContext.h>
#include <DiaStreams/ServiceStreamReader.h>
#include <DiaCellLayers/CellLayerRegistry.h>
#include "Modules/CellLayersModule.h"
#include "Modules/VisualDebuggerModule.h"
#include "Modules/DebugSections/CowDebugSectionSet.h"
#include "Modules/GameSpeed/GameSpeedControllerModule.h"
#include "Modules/WorldStep/WorldStepModule.h"
#include "Modules/HexWorldAssetBundle/HexWorldAssetBundleModule.h"
#include "Modules/WorldGen/WorldGenerationModule.h"

namespace CoW {

// Registers CoW's shared debug panel sections (clock, world, health, viewer) in VisualDebuggerModule's section
// registry and supplies the tool-ref resolver. Sim PU. A section is registered only if its owner module is present
// in the stage. Spec: docs/specs/applications/cow/systems/cowtestbedhost/cow-shared-debug-sections.md
class CowDebugSectionsModule : public Dia::ApplicationFlow::SimModule
{
public:
    static const Dia::Core::StringCRC kTypeId;
    static constexpr Dia::ApplicationFlow::PUAffinity kAllowedPUs = Dia::ApplicationFlow::PUAffinity::kSim;
    static constexpr const char* kDescription = "Registers CoW shared debug panel sections and the tool-ref resolver";

    explicit CowDebugSectionsModule(const Dia::Core::StringCRC& instanceId);
    ~CowDebugSectionsModule() override;

    const DebugSections::CowDebugSectionSet& Sections() const { return mSet; }

    // Runtime source of the `viewer` section: the stage module that owns a view host passes its CellLayerViewerDomain
    // once built, and null before the host is destroyed. Same PU (Sim) as the caller.
    void SetViewerDomain(Dia::CellLayers::CellLayerViewerDomain* domain) { mSet.SetViewerDomain(domain); }

protected:
    Dia::ApplicationFlow::StartResult DoStart() override;
    void DoUpdate(const Dia::SimTime::SimTimeContext&) override;
    Dia::ApplicationFlow::StopResult DoStop() override;
    void OnConnectStreams(Dia::ApplicationFlow::Application& app) override;

private:
    DebugSections::CowDebugSectionSet::Owners BuildOwners();

    Dia::ApplicationFlow::ModuleRef<Cluiche::AppFlow::VisualDebuggerModule> mVisualDebuggerRef{this};
    // Optional owners: an absent owner means its section is absent (spec AC 11).
    Dia::ApplicationFlow::ModuleRef<GameSpeedControllerModule> mGameSpeedRef{this};
    Dia::ApplicationFlow::ModuleRef<WorldStepModule> mWorldStepRef{this};
    Dia::ApplicationFlow::ModuleRef<HexWorldAssetBundleModule> mWorldBundleRef{this};
    Dia::ApplicationFlow::ModuleRef<WorldGenerationModule> mWorldGenRef{this};
    // Optional (present in stages with a CellLayersModule): backs the kLayer tool refs.
    Dia::ApplicationFlow::ServiceStreamReader<Dia::CellLayers::CellLayerRegistry> mLayerRegistryStream{this, Dia::CellLayers::CellLayersModule::kServiceStreamId};
    DebugSections::CowDebugSectionSet mSet;
};

} // namespace CoW

#endif // DIA_DEBUG
