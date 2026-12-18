#pragma once

#ifdef DIA_DEBUG

#include <DiaVisualDebugger/Domain/DebugSectionRegistry.h>
#include <DiaVisualDebugger/Domain/ISection.h>
#include "Debug/DebugSections/CowToolRefResolver.h"
#include "Debug/DebugSections/HealthSection.h"
#include "Debug/DebugSections/ParamSourceRegistry.h"
#include "Debug/DebugSections/StepBudget.h"
#include "Debug/DebugSections/WorldSection.h"
#include "Debug/DebugSections/WorldGenTimingContributor.h"
#include "Testbeds/WeatherTestbed/WeatherTestbedCardModel.h"

#include <functional>
#include <memory>
#include <vector>

namespace CoW {
class IWorldGenView;
class GameSpeedControllerModule;
class WorldStepModule;
class HexWorldAssetBundleModule;
class WorldGenerationModule;
class WeatherModule;
}
namespace Dia { namespace CellLayers { class CellLayerViewerDomain; } }

namespace CoW { namespace DebugSections {

// The plain (module-free, unit-testable) core of CowDebugSectionsModule: owns the CoW ISection objects and the
// tool-ref resolver, registers them in a DebugSectionRegistry on Start and removes them on Stop.
//
// ADDING A SECTION (tasks 5-8), touching only these places:
//   1. New files DebugSections/<Name>Section.h/.cpp implementing Dia::VisualDebugger::ISection.
//   2. Owners (below): add one pointer to the section's owner (null = owner absent in this stage).
//   3. AddSections() in CowDebugSectionSet.cpp: add ONE line
//          if (owners.myOwner) Add(std::make_unique<MySection>(*owners.myOwner));
//      Absent owner = section never created or registered (spec AC 11).
//   4. CowDebugSectionsModule.h/.cpp: add a ModuleRef<OwnerModule> member and one line in BuildOwners()
//      (owners.myOwner = mMyOwnerRef.Get();).
// Unregistering is generic (Stop walks everything Add registered); no per-section teardown lines.
class CowDebugSectionSet
{
public:
    // Owner modules resolved by the module via ModuleRef; null when the stage does not have the owner.
    // Tasks 5-8 add one pointer each (forward-declare the owner type above).
    struct Owners
    {
        GameSpeedControllerModule* gameSpeed = nullptr;   // clock section
        WorldStepModule* worldStep = nullptr;             // clock mode row + health section
        HexWorldAssetBundleModule* worldBundle = nullptr; // world section
        WorldGenerationModule* worldGen = nullptr;        // optional: health timing contributor, world cells, param source
        WeatherModule* weather = nullptr;                 // optional: param source (the stage's bound ParameterFile)
        // Optional launch rows of the world section (preset / scenario / watch / mode); empty = rows stay empty.
        WorldLaunchProvider launch;
        // Optional stage overlay on the world rows (WeatherTestbed bundle status + baseline note); empty = none.
        WorldDataAugment worldAugment;
        // Optional WeatherTestbed card (plan row 18): stats source and command poster; both empty = no card section.
        std::function<WeatherTestbedCardStats()> testbedStats;
        std::function<bool(const WeatherTestbedCardCommand&, std::string*)> testbedPost;
        // Optional sidecar text for the per-size step budget; empty = read the shipped file through its catalogue alias.
        std::string stepBudgetSidecarText;
    };

    using SetResolverFn = std::function<void(const Dia::VisualDebugger::IToolRefResolver*)>;

    CowDebugSectionSet() { mResolver.SetParamProvider([this](Dia::Core::StringCRC key) { return mParams.Has(key); }); }
    ~CowDebugSectionSet() { Stop(); }
    CowDebugSectionSet(const CowDebugSectionSet&) = delete;
    CowDebugSectionSet& operator=(const CowDebugSectionSet&) = delete;

    // Registers every section whose owner is present and installs the resolver through setResolver.
    // The registry and the callback's target must outlive the set (or Stop must run first).
    void Start(Dia::VisualDebugger::DebugSectionRegistry& registry, SetResolverFn setResolver, const Owners& owners);
    // Per-sim-frame refresh of dynamic contributors (the worldgen timing rows). No-op when none exist.
    void Update();
    // Unregisters every section this set registered, destroys them and restores a null resolver. Idempotent.
    void Stop();

    // Drops everything without touching the registry (the registry's owner is already gone). Idempotent.
    void Detach();

    // Runtime source for the `viewer` section (AC 9): non-null registers it (replacing a different domain's), null
    // unregisters it. Remembered before Start and registered then; Stop/Detach forget it. Same domain again = no-op.
    // `view` (optional, non-owning) adds the system list and look controls to the section state and enables its `look` command.
    void SetViewerDomain(Dia::CellLayers::CellLayerViewerDomain* domain, IWorldGenView* view = nullptr);

    bool IsStarted() const { return mRegistry != nullptr; }
    CowToolRefResolver& Resolver() { return mResolver; }
    size_t SectionCount() const { return mSections.size(); }
    bool HasTimingContributor() const { return mTiming != nullptr; }

    // kParam sources (see ParamSourceRegistry). Owners that bind a ParameterFile (worldGen, weather) are added by Start and
    // removed by Stop/Detach; other systems may add or remove their own at any time (before or after Start). Absent = no-op.
    bool AddParamSource(const Dia::Attribute::ParameterFile* file) { return mParams.Add(file); }
    bool AddParamSource(const void* owner, ParamSourceRegistry::Source source) { return mParams.Add(owner, std::move(source)); }
    bool RemoveParamSource(const Dia::Attribute::ParameterFile* file) { return mParams.Remove(file); }
    bool RemoveParamSource(const void* owner) { return mParams.Remove(owner); }
    const ParamSourceRegistry& ParamSources() const { return mParams; }

private:
    void AddSections(const Owners& owners);
    // Takes ownership; registers with the registry. On a rejected (duplicate) registration the section is dropped
    // and an error is logged by the registry.
    bool Add(std::unique_ptr<Dia::VisualDebugger::ISection> section);

    Dia::VisualDebugger::DebugSectionRegistry* mRegistry = nullptr;
    SetResolverFn mSetResolver;
    CowToolRefResolver mResolver;
    ParamSourceRegistry mParams;
    const void* mWorldGenParamToken = nullptr;   // owner tokens of the sources Start added (removed by Stop/Detach)
    const void* mWeatherParamToken = nullptr;
    StepBudget mStepBudget;                               // per-size health budget; also a kParam source
    void AddOwnerParamSources(const Owners& owners);
    void RemoveOwnerParamSources();
    std::vector<std::unique_ptr<Dia::VisualDebugger::ISection>> mSections;
    void RemoveViewerSection();
    Dia::CellLayers::CellLayerViewerDomain* mViewerDomain = nullptr;   // non-owning source of the viewer section
    IWorldGenView*                          mViewerView = nullptr;     // non-owning look/system source of the viewer section
    HealthSection* mHealth = nullptr;                     // non-owning, points into mSections
    std::unique_ptr<WorldGenTimingContributor> mTiming;    // stopped before sections are unregistered
};

} } // namespace CoW::DebugSections

#endif // DIA_DEBUG
