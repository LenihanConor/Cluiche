// Hydrology F3 Task 22: determinism through the module (ACs 54 and 55).
//   AC 54: "deferred": true and false give bit-identical committed hydrology state after 104 applied weeks, with a fake weather view.
//   AC 55: bit-identical at 1, 2, 7 and 16 ranges per ParallelFor with the real capped executor on a real job system.
// The real WorldStepModule drives the real HydrologyModule through the same test seams as TestHydrologyModule.cpp. The fake view
// regenerates its buffers on every GetWorkingOutput call from a call counter, so each week reads different input, and a run is a
// pure function of (seed, number of Captures).
#include <World/Hydrology/HydrologyModule.h>   // first: pulls WorldGenerationModule.h before windows.h
#include "HydrologyStageTestFixture.h"
#include "../WorldStep/WorldStepTestRig.h"

#include <DiaDeferredStep/CapConfig.h>
#include <DiaDeferredStep/JobStepLauncher.h>
#include <DiaMessageBus/Bus.h>
#include <DiaThreading/JobSystem.h>
#include <World/Hydrology/HydrologyMessages.h>
#include <World/WorldGen/WorldGenerationMessages.h>

#include <chrono>
#include <cstdio>

namespace
{
using Dia::ApplicationFlow::StartResult;
using Dia::Core::StringCRC;

constexpr uint64_t kWeeks = 104;

class DeterminismProbe : public CoW::HydrologyModule
{
public:
    explicit DeterminismProbe(const StringCRC& id) : CoW::HydrologyModule(id) {}
    StartResult CallStart() { return DoStart(); }
    Dia::ApplicationFlow::StopResult CallStop() { return DoStop(); }
    void CallUpdate()
    {
        Dia::SimTime::SimTimeContext ctx{ Dia::Core::TimeAbsolute::Zero(), Dia::Core::TimeRelative::Zero(), 0, 1.0f, false };
        DoUpdate(ctx);
    }
};

// A weather view whose output changes on every call (Capture reads it exactly once per step), deterministically from the seed.
class VaryingView : public CoW::Hydrology::IWeatherWorkingView
{
public:
    explicit VaryingView(uint32_t seed) : mSeed(seed), mWater(kN), mTemp(kN), mSnow(kN, 0.0f), mGlacier(kN, 0.0f) {}
    bool GetWorkingOutput(CoW::Hydrology::WeatherWorkingPointers& out) const override
    {
        ++mCalls;
        for (uint32_t i = 0; i < kN; ++i)
        {
            mWater[i] = 0.05f + 0.6f * Hash01(mCalls, i);
            mTemp[i] = 0.15f + 0.8f * Hash01(mCalls + 7919u, i);
        }
        out.waterToGround = mWater.data();
        out.temperature = mTemp.data();
        out.snowPack = mSnow.data();
        out.glacierInput = mGlacier.data();
        out.cellCount = kN;
        return true;
    }
    bool FillGroundWaterInfluence(Dia::Core::Containers::DynamicArray<float>&) const override { return false; }
    uint32_t Calls() const { return mCalls; }

private:
    float Hash01(uint32_t a, uint32_t b) const
    {
        uint32_t x = a * 2654435761u ^ ((b + 1u) * 40503u) ^ (mSeed * 97u);
        x ^= x >> 13;
        x *= 0x5bd1e995u;
        x ^= x >> 15;
        return static_cast<float>(x & 0xFFFFFFu) / 16777216.0f;
    }
    uint32_t mSeed;
    mutable uint32_t mCalls = 0;
    mutable std::vector<float> mWater, mTemp, mSnow, mGlacier;
};

template <class A>
void Append(std::vector<uint8_t>& out, const A& a)
{
    const uint32_t n = static_cast<uint32_t>(a.Size());
    const uint8_t* p = n == 0 ? nullptr : reinterpret_cast<const uint8_t*>(&a[0]);
    out.insert(out.end(), p, p + (n == 0 ? 0 : n * sizeof(a[0])));
}

// Every committed array the module exposes, as bytes: equality is bit equality.
std::vector<uint8_t> CommittedBytes(const Draoi::HexWorld::Hydrology::HydrologySimulation& sim)
{
    std::vector<uint8_t> out;
    const auto& f = sim.Fields();
    Append(out, f.surfaceWater);
    Append(out, f.soilMoisture);
    Append(out, f.groundWater);
    Append(out, f.riverStore);
    Append(out, f.riverFlow);
    Append(out, f.ice);
    Append(out, f.openWater);
    Append(out, f.glacier);
    Append(out, f.flooded);
    Append(out, f.passability);
    Append(out, sim.Basins().volume);
    Append(out, sim.Basins().iceFraction);
    const uint64_t week = sim.CommittedWeek();
    const uint8_t* w = reinterpret_cast<const uint8_t*>(&week);
    out.insert(out.end(), w, w + sizeof(week));
    return out;
}

// The real WorldStepModule over a given launcher, the real HydrologyModule registered as stage "hydro", a varying fake view.
struct DeterminismRig
{
    DeterminismRig(Dia::DeferredStep::IStepLauncher& launcher, bool deferred, uint32_t viewSeed,
                   Dia::DeferredStep::Testing::ManualStepLauncher* manual = nullptr)
        : manualLauncher(manual)
        , scheduler(launcher)
        , worldStep(StringCRC("WorldStepModule"))
        , module(StringCRC("HydrologyModule"))
        , view(viewSeed)
        , fixed(kN)
    {
        worldStep.CallConfigure(WsTest::Config("hydro", 7, deferred).c_str());
        CoW::WorldStepModule::TestHosts wh;
        wh.scheduler = &scheduler;
        wh.queryHost = &host;
        worldStep.UseTestHosts(wh);
        EXPECT_EQ(StartResult::kReady, worldStep.CallStart());

        bus.Initialize();
        bus.RegisterType<CoW::WorldGenerationComplete, 4>();
        bus.RegisterType<CoW::WorldGenerationFailed, 4>();
        bus.RegisterType<CoW::HydrologyUpdated, 4>();
        CoW::HydrologyModule::TestHosts hosts;
        hosts.worldStep = &worldStep;
        hosts.bus = &bus;
        hosts.worldSource = &source;
        hosts.generationHold = &hold;
        module.UseTestHosts(hosts);
        module.SetBiomeRegistry(&T::ShippedBiomeRegistry());
        module.GetStage().SetParametersForTest(params);
        module.GetStage().SetLaunchMode(CoW::Hydrology::HydrologyStage::LaunchMode::kSynchronous);
        EXPECT_TRUE(fixed.SetConstant(0.3f, 0.6f));
        module.SetFixedInput(fixed);     // the 52-week spin-up runs on the driver (AC 67)
        module.SetWeatherView(&view);    // every live step reads the fake view
        EXPECT_EQ(StartResult::kReady, module.CallStart());
        started = true;

        CoW::WorldGenerationComplete msg;
        msg.worldRevision = 5;
        EXPECT_TRUE(bus.Broadcast(msg));
        bus.Update();
        module.GetStage().Update();
        module.CallUpdate();
        EXPECT_TRUE(module.IsReady(5));
    }
    ~DeterminismRig()
    {
        if (started)
        {
            module.CallStop();   // unregisters the stage from the coordinator
            worldStep.CallStop();
        }
    }

    // Replays the production tick order until `weeks` steps have been applied, then returns the committed bytes of that moment
    // (checked before the next kick can capture, so a deferred run has no step in flight). Empty when it never got there.
    std::vector<uint8_t> RunUntilApplied(uint64_t weeks, uint64_t maxDay = 2000)
    {
        for (uint64_t day = 1; day <= maxDay; ++day)
        {
            worldStep.OnSimulationTick(WsTest::MakeTick(day));
            scheduler.Tick(worldStep.GetCurrentKey());
            if (worldStep.ApplyCount() >= weeks) { return Committed(); }
            module.CallUpdate();
            worldStep.CallUpdate();
            bus.Update();
            if (manualLauncher != nullptr) { manualLauncher->CompleteAll(); }   // an early finish, as Harness::StepTick does
            if (worldStep.ApplyCount() >= weeks) { return Committed(); }
        }
        return std::vector<uint8_t>();
    }
    std::vector<uint8_t> Committed() const
    {
        const auto* sim = module.GetStage().CommittedSim();
        return sim != nullptr ? CommittedBytes(*sim) : std::vector<uint8_t>();
    }

    Dia::DeferredStep::Testing::ManualStepLauncher* manualLauncher;
    Dia::DeferredStep::DeferredStepScheduler scheduler;
    WsTest::TestQueryHost host;
    WsTest::Probe worldStep;
    DeterminismProbe module;
    Dia::MessageBus::Bus bus;
    FakeWorldSource source;
    FakeHold hold;
    VaryingView view;
    FixedWaterInput fixed;
    HydrologyParameters params = Draoi::HexWorld::Hydrology::MakeTestParameters(T::ShippedBiomeRegistry());
    bool started = false;
};

// The reference: the synchronous mode (every week is Capture, Run, Commit inline on the sim thread, serial executor).
std::vector<uint8_t> SynchronousRun(uint32_t viewSeed, double* wallMs = nullptr)
{
    Dia::DeferredStep::Testing::ManualStepLauncher launcher;
    DeterminismRig rig(launcher, false, viewSeed, &launcher);
    const auto begin = std::chrono::steady_clock::now();
    std::vector<uint8_t> bytes = rig.RunUntilApplied(kWeeks);
    if (wallMs != nullptr) { *wallMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - begin).count(); }
    EXPECT_EQ(kWeeks, rig.worldStep.ApplyCount());
    EXPECT_EQ(static_cast<uint32_t>(kWeeks), rig.view.Calls());   // one Capture, so one view read, per applied week
    return bytes;
}
}

// AC 54: deferred true and false give bit-identical committed state after 104 applied weeks.
TEST(HydrologyDeterminism, DeferredEqualsSynchronousAfter104Weeks)
{
    double syncMs = 0.0;
    const std::vector<uint8_t> sync = SynchronousRun(11, &syncMs);
    ASSERT_FALSE(sync.empty());

    // Deferred on the real pool (ManualStepLauncher holds only 64 launches, fewer than 104 weeks).
    Dia::Threading::JobSystem jobs;
    jobs.Initialize(4);
    Dia::DeferredStep::CapConfig cap;
    cap.workerCap = 2;
    cap.rangesPerWorker = 4;
    Dia::DeferredStep::JobStepLauncher launcher(jobs, cap);
    double deferredMs = 0.0;
    std::vector<uint8_t> bytes;
    {
    DeterminismRig deferred(launcher, true, 11);
    const auto begin = std::chrono::steady_clock::now();
    bytes = deferred.RunUntilApplied(kWeeks);
    deferredMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - begin).count();
    EXPECT_EQ(kWeeks, deferred.worldStep.ApplyCount());
    EXPECT_TRUE(deferred.worldStep.IsDeferred());
    }
    jobs.Shutdown();
    ASSERT_FALSE(bytes.empty());
    EXPECT_EQ(sync.size(), bytes.size());
    EXPECT_TRUE(sync == bytes) << "deferred and synchronous committed state differ after " << kWeeks << " weeks";
    printf("[hydrology determinism] 104 weeks on the %ux%u test grid, Debug: synchronous %.1f ms, deferred %.1f ms\n", kW, kH, syncMs, deferredMs);
    RecordProperty("sync_104_weeks_ms", static_cast<int>(syncMs));
    RecordProperty("deferred_104_weeks_ms", static_cast<int>(deferredMs));
}

// Control: the comparison is sensitive. A different view seed gives different committed state, so equality above is not two
// untouched initial states, and the state really moved from the spin-up.
TEST(HydrologyDeterminism, ADifferentWeatherInputGivesDifferentCommittedState)
{
    const std::vector<uint8_t> a = SynchronousRun(11);
    const std::vector<uint8_t> b = SynchronousRun(12);
    ASSERT_FALSE(a.empty());
    ASSERT_EQ(a.size(), b.size());
    EXPECT_FALSE(a == b);

    // The same seed twice is identical (the run is a pure function of the seed).
    EXPECT_TRUE(a == SynchronousRun(11));

    // And 104 weeks differ from the state right after spin-up.
    Dia::DeferredStep::Testing::ManualStepLauncher launcher;
    DeterminismRig fresh(launcher, false, 11, &launcher);
    EXPECT_FALSE(a == fresh.Committed());
}

// AC 55: bit-identical at 1, 2, 7 and 16 ranges per ParallelFor with the real capped executor on a real job system. The worker cap
// is 1, so ranges-per-worker is the range count. Each run is deferred (the step really runs on a worker) and is compared with the
// synchronous run.
TEST(HydrologyDeterminism, RealCappedExecutorIsBitIdenticalAtOneTwoSevenAndSixteenRanges)
{
    const std::vector<uint8_t> sync = SynchronousRun(11);
    ASSERT_FALSE(sync.empty());

    Dia::Threading::JobSystem jobs;
    jobs.Initialize(4);
    for (uint32_t ranges : { 1u, 2u, 7u, 16u })
    {
        Dia::DeferredStep::CapConfig cap;
        cap.workerCap = 1;
        cap.rangesPerWorker = ranges;
        Dia::DeferredStep::JobStepLauncher launcher(jobs, cap);
        {
            DeterminismRig rig(launcher, true, 11);
            const std::vector<uint8_t> bytes = rig.RunUntilApplied(kWeeks);
            ASSERT_FALSE(bytes.empty()) << "ranges " << ranges;
            EXPECT_EQ(kWeeks, rig.worldStep.ApplyCount()) << "ranges " << ranges;
            EXPECT_TRUE(sync == bytes) << "ranges " << ranges << ": committed state differs from the synchronous run";
            EXPECT_GT(launcher.GetCapGate().GetStats().admitted, 0u) << "ranges " << ranges;   // it ran through the capped executor
        }
    }
    jobs.Shutdown();
}
