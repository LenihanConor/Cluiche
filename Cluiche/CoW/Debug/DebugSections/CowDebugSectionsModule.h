#pragma once

#ifdef DIA_DEBUG

#include <DiaApplicationFlow/SimModule.h>
#include <DiaApplicationFlow/PUAffinity.h>
#include <DiaApplicationFlow/ModuleRefV2.h>
#include <DiaCore/CRC/StringCRC.h>
#include <DiaCore/SimTime/SimTimeContext.h>
#include <DiaStreams/ServiceStreamReader.h>
#include <array>
#include <string>
#include <DiaCellLayers/CellLayerRegistry.h>
#include "Modules/CellLayersModule.h"
#include "Modules/VisualDebuggerModule.h"
#include "Debug/DebugSections/CowDebugSectionSet.h"
#include "Game/GameSpeed/GameSpeedControllerModule.h"
#include "World/WorldStep/WorldStepModule.h"
#include "World/AssetBundle/HexWorldAssetBundleModule.h"
#include "World/WorldGen/WorldGenerationModule.h"
#include "World/Weather/WeatherModule.h"
#include "Testbeds/WeatherTestbed/WeatherTestbedModule.h"

namespace CoW {
class IWorldGenView;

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
    // `view` (optional) adds the system tree and look controls to the section.
    void SetViewerDomain(Dia::CellLayers::CellLayerViewerDomain* domain, IWorldGenView* view = nullptr) { mViewerDomain = domain; mViewerView = view; mSet.SetViewerDomain(domain, view); }

    // kParam sources: any system that binds a ParameterFile may register it (and remove it on stop). The worldgen and weather
    // owners are registered automatically at start, so most callers need neither. A source resolves a `kParam` ref when its
    // loaded file has the key. Same PU (Sim) as the caller.
    bool AddParamSource(const Dia::Attribute::ParameterFile* file) { return mSet.AddParamSource(file); }
    bool RemoveParamSource(const Dia::Attribute::ParameterFile* file) { return mSet.RemoveParamSource(file); }

    // True once the CellLayerRegistry service stream has been seen connected and committed (backs the kLayer refs).
    bool LayerRegistryConnected() const { return mLayerRegistryLogged; }
    // The launch preset text this stage was started with (empty = none); the `world` section's preset row.
    const std::string& LaunchPreset() const { return mLaunchPreset; }
    // The rest of the launch record (scenario, watch text, mode) for the `world` section's rows. Application retains only the
    // preset, so a stage that was launched with these calls this once at start (or whenever they change). Empty = row stays
    // empty. Same PU (Sim) as the caller.
    void SetLaunchRecord(std::string scenario, std::string watch, std::string mode)
    {
        mLaunchScenario = std::move(scenario);
        mLaunchWatch = std::move(watch);
        mLaunchMode = std::move(mode);
    }

protected:
    Dia::ApplicationFlow::StartResult DoStart() override;
    void DoUpdate(const Dia::SimTime::SimTimeContext&) override;
    Dia::ApplicationFlow::StopResult DoStop() override;
    void OnConnectStreams(Dia::ApplicationFlow::Application& app) override;

private:
    DebugSections::CowDebugSectionSet::Owners BuildOwners();
    using OwnerKey = std::array<const void*, 6>;   // the resolved owner modules (null = absent / not active)
    OwnerKey CurrentOwnerKey();
    void RefreshSet();   // starts the set, or restarts it when the active owner set changed

    Dia::ApplicationFlow::ModuleRef<Cluiche::AppFlow::VisualDebuggerModule> mVisualDebuggerRef{this};
    // Optional owners: an absent owner means its section is absent (spec AC 11).
    Dia::ApplicationFlow::ModuleRef<GameSpeedControllerModule> mGameSpeedRef{this};
    Dia::ApplicationFlow::ModuleRef<WorldStepModule> mWorldStepRef{this};
    Dia::ApplicationFlow::ModuleRef<HexWorldAssetBundleModule> mWorldBundleRef{this};
    Dia::ApplicationFlow::ModuleRef<WorldGenerationModule> mWorldGenRef{this};
    Dia::ApplicationFlow::ModuleRef<WeatherModule> mWeatherRef{this};
    Dia::ApplicationFlow::ModuleRef<WeatherTestbedModule> mTestbedRef{this};   // optional: feeds the world rows (Testbed row 33)
    // Optional (present in stages with a CellLayersModule): backs the kLayer tool refs.
    Dia::ApplicationFlow::ServiceStreamReader<Dia::CellLayers::CellLayerRegistry> mLayerRegistryStream{this, Dia::CellLayers::CellLayersModule::kServiceStreamId};
    DebugSections::CowDebugSectionSet mSet;
    std::string mLaunchPreset;
    std::string mLaunchScenario;
    std::string mLaunchWatch;
    std::string mLaunchMode;
    bool mLayerRegistryLogged = false;
    bool mSetStarted = false;
    OwnerKey mStartedOwners{};
    IWorldGenView* mViewerView = nullptr;
    Dia::CellLayers::CellLayerViewerDomain* mViewerDomain = nullptr;   // remembered so a restart keeps the viewer section
};

} // namespace CoW

#endif // DIA_DEBUG
