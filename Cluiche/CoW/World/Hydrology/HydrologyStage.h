// The hydrology world-step stage: WorldStepStageBase instantiated over the Draoi hydrology simulation (Task 11 skeleton).
// Mirrors WeatherStage. Parameters (Task 13), ingest (Task 17), spin-up (Tasks 18-19), the module (Task 16) come later.
// Spec: docs/specs/applications/cow/systems/draoihexworldhydrology/hydrology-module.md
#pragma once

#include <DiaCore/Strings/String256.h>
#include <DraoiHexWorld/BiomeRegistry.h>
#include <DraoiHexWorldHydrology/HydrologySimulation.h>
#include <World/Hydrology/HydrologyCause.h>
#include <World/Hydrology/HydrologyEntry.h>
#include <World/Hydrology/HydrologyInputResolver.h>
#include <World/Hydrology/HydrologyStepLatch.h>
#include <World/Hydrology/SinkTable.h>
#include <World/WorldStep/WorldStepStageBase.h>

#include <functional>
#include <memory>
#include <mutex>

namespace CoW {
namespace Hydrology {

typedef WorldStep::WorldStepStageBase<Draoi::HexWorld::Hydrology::HydrologySimulation, HydrologyEntry, HydrologyStepLatch>
    HydrologyStageBase;

// Where the stage reads the world from. The module adapts WorldGenerationModule (Task 17); tests hand-build terrain.
// SimPU only. Fills `view` (width, height, present; revision is pre-set by the caller) and `terrain`; false = no world,
// with `err` naming the reason when the world was rejected.
class IHydrologyWorldSource
{
public:
    virtual ~IHydrologyWorldSource() {}
    virtual bool GetWorld(WorldStep::WorldView& view, Draoi::HexWorld::Hydrology::HydrologyTerrain& terrain,
                          Dia::Core::Containers::String256& err) = 0;
};

// What the spin-up job reads: an immutable copy taken on SimPU when the world was announced.
struct HydrologySpinUpInput
{
    Draoi::HexWorld::Hydrology::HydrologyTerrain terrain;
    Draoi::HexWorld::Hydrology::HydrologyParameters params;
};

class HydrologyHooks : public HydrologyStageBase::Hooks
{
public:
    typedef Draoi::HexWorld::Hydrology::HydrologySimulation Sim;

    bool InitialiseSim(Sim& sim, const WorldStep::WorldView& world, HydrologyStageBase::CauseCode& cause) override;
    bool ExtraReady() const override { return HasWaterInput(); }
    bool LatchInputs(HydrologyStepLatch& latch, Dia::DeferredStep::StepKey key) override;
    void ApplyEntry(Sim& working, HydrologyStepLatch& latch, const HydrologyEntry& entry) override;
    void RunStep(Sim& working, const HydrologyStepLatch& latch, Dia::ParallelExecutor::IParallelExecutor& executor) override;
    void PublishCommit(const Sim& committed, uint32_t stepDay) override;
    void CaptureSim(Sim& working, HydrologyStepLatch& latch) override;
    void CommitSim(Sim& sim, uint32_t stepDay) override;

    bool HasWaterInput() const { return weatherView != nullptr || fixedInput != nullptr; }

    // The step's parameters. SEAM: Task 13 replaces this value with a ParamBinding<HydrologyParameters> snapshot.
    void SnapshotParameters(Draoi::HexWorld::Hydrology::HydrologyParameters& out) const { out = params; }

    // SimPU: the spin-up input for a revision becomes current (an older one is dropped).
    void Publish(uint32_t revision, std::shared_ptr<const HydrologySpinUpInput> input);
    void Invalidate();

    Draoi::HexWorld::Hydrology::HydrologyParameters params;
    const Draoi::HexWorld::BiomeRegistry* registry = nullptr;
    const IWeatherWorkingView* weatherView = nullptr;                          // borrowed
    const Draoi::HexWorld::Hydrology::FixedWaterInput* fixedInput = nullptr;   // borrowed
    SinkTable sinks;
    const WorldStep::WorldView* worldView = nullptr;                           // the base's current world (set by the stage)

    // Health seams the stage wires.
    std::function<void(const char*)> reportDegraded;
    std::function<void()> clearDegraded;
    // Called once per APPLIED step after sim.Commit and SetCommittedWeek (never for a discarded step): the committed week.
    std::function<void(uint64_t)> publishHydrology;

private:
    mutable std::mutex mLock;
    uint32_t mInputRevision = 0;
    std::shared_ptr<const HydrologySpinUpInput> mInput;
    bool mDegradedByHooks = false;      // a Degraded cause set here and not yet cleared
    bool mViewOverDriverLogged = false;
};

namespace Detail {
struct HooksHolder
{
    HydrologyHooks hooks;
};
} // namespace Detail

class HydrologyStage : private Detail::HooksHolder, public HydrologyStageBase
{
public:
    // kThread is the base's worker thread; kSynchronous runs the spin-up job inside OnWorldComplete (tests).
    enum class LaunchMode : uint8_t { kThread, kSynchronous };

    HydrologyStage();
    ~HydrologyStage() override { hooks.Invalidate(); }

    // Polls the spin-up slot (base), then re-evaluates the water-input fault. SimPU only.
    void Update();

    void SetLaunchMode(LaunchMode mode) { mMode = mode; }
    void SetWorldSource(IHydrologyWorldSource* source) { mSource = source; }
    void SetRegistry(const Draoi::HexWorld::BiomeRegistry* registry) { hooks.registry = registry; }
    // SEAM (Task 13 replaces it with the ParamBinding snapshot): the parameters every step latches.
    void SetParametersForTest(const Draoi::HexWorld::Hydrology::HydrologyParameters& params) { hooks.params = params; }

    // Water input. Borrowed pointers (null = none); a set view wins over a driver. Read only inside Capture on SimPU.
    void SetWeatherView(const IWeatherWorkingView* view) { hooks.weatherView = view; }
    void SetFixedInput(const Draoi::HexWorld::Hydrology::FixedWaterInput* driver) { hooks.fixedInput = driver; }

    // Sink providers (forwarded to the stage-owned table). false = refused (see SinkTable).
    bool RegisterSinkProvider(Dia::Core::StringCRC id, IWaterSinkProvider* provider) { return hooks.sinks.Register(id, provider); }
    bool UnregisterSinkProvider(Dia::Core::StringCRC id) { return hooks.sinks.Unregister(id); }
    const SinkTable& Sinks() const { return hooks.sinks; }

    // Called once per applied step with the committed week (after sim.Commit and SetCommittedWeek). The module posts
    // HydrologyUpdated{week} on the bus from here.
    void SetPublishSeam(std::function<void(uint64_t)> fn) { hooks.publishHydrology = std::move(fn); }

    // Queue API (SimPU; applied in arrival order at the next Capture). false = queue full (one Warning, Degraded kQueueFull).
    bool QueueBiomeChange(uint32_t cell, Draoi::HexWorld::BiomeIndex biome);

    // A world revision was announced: copies terrain and parameters into a spin-up input and starts the spin-up. SimPU only.
    void OnWorldComplete(uint32_t revision);
    void OnWorldFailed();

    // The readable (committed) sim, or null before a sim exists for the target world. SimPU; not held across a Capture.
    const Draoi::HexWorld::Hydrology::HydrologySimulation* CommittedSim() const
    {
        const Draoi::HexWorld::Hydrology::HydrologySimulation* sim = ReadableSim();
        return (sim != nullptr && sim->IsInitialised()) ? sim : nullptr;
    }

protected:
    void LaunchJob(uint32_t revision, uint32_t generation, const WorldStep::WorldView& world) override;

private:
    // Failing kNoWaterInput (one Error) while no view and no driver is set; recovers once one is.
    void CheckWaterInput();

    IHydrologyWorldSource* mSource = nullptr;
    LaunchMode mMode = LaunchMode::kThread;
};

} // namespace Hydrology
} // namespace CoW
