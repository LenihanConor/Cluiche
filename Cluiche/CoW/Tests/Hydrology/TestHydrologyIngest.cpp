// Hydrology F3 Task 17: world ingest through HydrologyModule / HydrologyStage (ACs 6 stepped half, 7 module half, 8, 9, 13 smoke,
// 44 module half). Hand-built worlds and the lake-only path only; real-world ingest waits for WorldGen amendment 8 (Task 25).
#include <World/Hydrology/HydrologyModule.h>   // first: pulls WorldGenerationModule.h before windows.h
#include "HydrologyStageTestFixture.h"
#include "../WorldStep/WorldStepTestRig.h"
#include <DiaMessageBus/Bus.h>
#include <World/Hydrology/HydrologyMessages.h>
#include <World/WorldGen/WorldGenerationMessages.h>

namespace
{
using Dia::ApplicationFlow::StartResult;
using Dia::Core::StringCRC;
using Dia::Observation::Health::HealthStatus;

class IngestProbe : public CoW::HydrologyModule
{
public:
    explicit IngestProbe(const StringCRC& id) : CoW::HydrologyModule(id) {}
    StartResult CallStart() { return DoStart(); }
    Dia::ApplicationFlow::StopResult CallStop() { return DoStop(); }
};

struct IngestHold : public CoW::WorldStep::IGenerationHold
{
    void Hold() override {}
    void Release() override {}
};

// A world source whose answer the test chooses.
class ScriptedSource : public CoW::Hydrology::IHydrologyWorldSource
{
public:
    enum class Mode { kLand, kLakesOnly, kLakesOnlyProtected, kReject, kLakesOnlyDryBasin };

    bool GetWorld(CoW::WorldStep::WorldView& view, HydrologyTerrain& terrain, Dia::Core::Containers::String256& err) override
    {
        ++calls;
        switch (mode)
        {
        case Mode::kReject:
            err.Format("%s", rejectReason);
            return false;
        case Mode::kLand:
            terrain = MakeLandTerrain();
            break;
        case Mode::kLakesOnly:
        case Mode::kLakesOnlyProtected:
        case Mode::kLakesOnlyDryBasin:
            terrain = mode == Mode::kLakesOnlyDryBasin ? Draoi::HexWorld::Hydrology::MakeLakesOnlyWorldWithDryBasin()
                                                       : Draoi::HexWorld::Hydrology::MakeLakesOnlyWorld();
            for (uint32_t i = 0; i < terrain.biome.Size(); ++i) { terrain.biome[i] = T::B("Biome.Grassland"); }
            if (mode == Mode::kLakesOnlyProtected)
            {
                Dia::Core::Containers::DynamicArray<uint32_t> none, sites;
                none.Reserve(4);
                sites.Reserve(4);
                sites.Add(protectedCell);
                Draoi::HexWorld::Hydrology::MarkProtected(terrain, none, none, none, sites);
            }
            break;
        }
        view.present = true;
        view.width = kW;
        view.height = kH;
        return true;
    }

    Mode mode = Mode::kLand;
    const char* rejectReason = "";
    uint32_t protectedCell = 0;
    uint32_t calls = 0;
};

struct IngestRig
{
    IngestRig()
        : harness(WsTest::Config("hydro", 7, true))
        , module(StringCRC("HydrologyModule"))
        , fixed(kN)
    {
        bus.Initialize();
        bus.RegisterType<CoW::WorldGenerationComplete, 4>();
        bus.RegisterType<CoW::WorldGenerationFailed, 4>();
        bus.RegisterType<CoW::HydrologyUpdated, 4>();
        updates = bus.Subscribe<CoW::HydrologyUpdated>(StringCRC("HydrologyIngestWatcher"),
                                                       [this](const CoW::HydrologyUpdated& m) { lastWeek = m.week; });
        failedWatcher = bus.Subscribe<CoW::WorldGenerationFailed>(StringCRC("HydrologyIngestFailedWatcher"),
                                                                  [this](const CoW::WorldGenerationFailed&) { ++failedSeen; });
        CoW::HydrologyModule::TestHosts hosts;
        hosts.worldStep = &harness.module;
        hosts.bus = &bus;
        hosts.worldSource = &source;
        hosts.generationHold = &hold;
        module.UseTestHosts(hosts);
        module.SetBiomeRegistry(&T::ShippedBiomeRegistry());
        module.GetStage().SetParametersForTest(params);
        module.GetStage().SetLaunchMode(CoW::Hydrology::HydrologyStage::LaunchMode::kSynchronous);
        fixed.SetConstant(0.2f, 0.5f);
        module.SetFixedInput(fixed);
    }
    ~IngestRig() { module.CallStop(); }

    void Announce(uint32_t revision)
    {
        CoW::WorldGenerationComplete msg;
        msg.worldRevision = revision;
        ASSERT_TRUE(bus.Broadcast(msg));
        bus.Update();
        module.GetStage().Update();
    }
    void AnnounceFailure()
    {
        CoW::WorldGenerationFailed msg;
        ASSERT_TRUE(bus.Broadcast(msg));
        bus.Update();
        module.GetStage().Update();
    }
    void Step(uint64_t day)
    {
        auto& stage = module.GetStage();
        stage.Capture(static_cast<Dia::DeferredStep::StepKey>(day));
        stage.Run(exec);
        stage.Commit();
        bus.Update();
    }

    Dia::CellLayers::Testing::LogCapture log{ "HYD" };
    WsTest::Harness harness;
    IngestProbe module;
    Dia::MessageBus::Bus bus;
    ScriptedSource source;
    IngestHold hold;
    FixedWaterInput fixed;
    HydrologyParameters params = Draoi::HexWorld::Hydrology::MakeTestParameters(T::ShippedBiomeRegistry());
    Dia::ParallelExecutor::SerialExecutor exec;
    Dia::MessageBus::BusSubscriptionHandle updates, failedWatcher;
    uint64_t lastWeek = 0;
    unsigned failedSeen = 0;
};

constexpr uint32_t kCauseInit = static_cast<uint32_t>(CoW::Hydrology::CauseCode::kInitFailed);
constexpr uint32_t kCauseGen = static_cast<uint32_t>(CoW::Hydrology::CauseCode::kGenerationFailed);
}

// AC 7 module half: a world the source rejects is not ready, logs an Error naming the reason, is Failing kInitFailed, starts no
// job and publishes no WorldGenerationFailed.
TEST(HydrologyIngest, SourceRejectionFailsInitWithReasonStartsNoJobAndPublishesNoGenerationFailed)
{
    IngestRig rig;
    rig.source.mode = ScriptedSource::Mode::kReject;
    rig.source.rejectReason = "lake basin 2 has no cell outside its footprint";
    ASSERT_EQ(StartResult::kReady, rig.module.CallStart());
    rig.Announce(3);

    auto& stage = rig.module.GetStage();
    EXPECT_FALSE(rig.module.IsReady(3));
    EXPECT_EQ(HealthStatus::kFailing, stage.GetHealth().status);
    EXPECT_EQ(kCauseInit, stage.GetCauseCode());
    EXPECT_EQ(1u, rig.log.Count(Level::kError, "lake basin 2 has no cell outside its footprint"));
    EXPECT_FALSE(stage.HasPending());
    EXPECT_FALSE(stage.HasActive());
    EXPECT_FALSE(stage.SpinUpRunning());
    EXPECT_EQ(0u, rig.failedSeen);
}

// AC 7 module half: a terrain the source accepts but Initialise rejects ends the same way.
TEST(HydrologyIngest, TerrainRejectedByInitialiseFailsInitWithReason)
{
    IngestRig rig;
    rig.source.mode = ScriptedSource::Mode::kLakesOnlyDryBasin;
    ASSERT_EQ(StartResult::kReady, rig.module.CallStart());
    rig.Announce(3);

    auto& stage = rig.module.GetStage();
    EXPECT_FALSE(rig.module.IsReady(3));
    EXPECT_EQ(HealthStatus::kFailing, stage.GetHealth().status);
    EXPECT_EQ(kCauseInit, stage.GetCauseCode());
    EXPECT_GE(rig.log.Count(Level::kError, "rejected by Initialise"), 1u);
    EXPECT_EQ(0u, rig.failedSeen);
}

// A rejection is not permanent: the next good world recovers the stage.
TEST(HydrologyIngest, NextGoodWorldRecoversFromARejection)
{
    IngestRig rig;
    rig.source.mode = ScriptedSource::Mode::kReject;
    rig.source.rejectReason = "bad terrain";
    ASSERT_EQ(StartResult::kReady, rig.module.CallStart());
    rig.Announce(3);
    ASSERT_FALSE(rig.module.IsReady(3));

    rig.source.mode = ScriptedSource::Mode::kLand;
    rig.Announce(4);
    EXPECT_TRUE(rig.module.IsReady(4));
    EXPECT_EQ(HealthStatus::kOK, rig.module.GetStage().GetHealth().status);
}

// AC 8
TEST(HydrologyIngest, IsReadyIsFalseUntilTheSimExistsTrueForItsRevisionFalseForTheNext)
{
    IngestRig rig;
    ASSERT_EQ(StartResult::kReady, rig.module.CallStart());
    EXPECT_FALSE(rig.module.IsReady(5));
    rig.Announce(5);
    EXPECT_TRUE(rig.module.IsReady(5));
    EXPECT_FALSE(rig.module.IsReady(6));
    EXPECT_FALSE(rig.module.IsReady(4));
}

// AC 9
TEST(HydrologyIngest, SecondCompleteForTheSameRevisionDoesNothing)
{
    IngestRig rig;
    ASSERT_EQ(StartResult::kReady, rig.module.CallStart());
    rig.Announce(5);
    ASSERT_EQ(1u, rig.source.calls);
    rig.Step(7 * 3);
    const uint64_t week = rig.module.GetSnapshot().GetWeek();
    ASSERT_NE(0u, week);

    rig.Announce(5);
    EXPECT_EQ(1u, rig.source.calls);                        // the source was not read again
    EXPECT_TRUE(rig.module.IsReady(5));
    EXPECT_EQ(week, rig.module.GetSnapshot().GetWeek());     // the stepped sim was not re-initialised

    rig.Announce(6);                                        // a new revision still ingests
    EXPECT_EQ(2u, rig.source.calls);
    EXPECT_TRUE(rig.module.IsReady(6));
}

// AC 13 smoke
TEST(HydrologyIngest, WorldGenerationFailedIsFailingGenerationFailedNotReadyAndDropsTheWorld)
{
    IngestRig rig;
    ASSERT_EQ(StartResult::kReady, rig.module.CallStart());
    rig.Announce(5);
    ASSERT_TRUE(rig.module.IsReady(5));

    rig.AnnounceFailure();
    auto& stage = rig.module.GetStage();
    EXPECT_FALSE(rig.module.IsReady(5));
    EXPECT_EQ(HealthStatus::kFailing, stage.GetHealth().status);
    EXPECT_EQ(kCauseGen, stage.GetCauseCode());
    EXPECT_FALSE(stage.SpinUpRunning());
    EXPECT_FALSE(stage.HasPending());
    EXPECT_FALSE(stage.HasActive());
    EXPECT_EQ(0u, rig.module.GetSnapshot().GetCellCount());

    rig.Announce(5);   // the same revision may be announced again after a failure
    EXPECT_TRUE(rig.module.IsReady(5));
}

// AC 44 module half
TEST(HydrologyIngest, SnapshotIsEmptyBeforeTheFirstWorldAndWorldSizedAfterWithTheLastPublishedWeek)
{
    IngestRig rig;
    ASSERT_EQ(StartResult::kReady, rig.module.CallStart());
    EXPECT_EQ(0u, rig.module.GetSnapshot().GetCellCount());

    rig.Announce(5);
    ASSERT_TRUE(rig.module.IsReady(5));
    EXPECT_EQ(kN, rig.module.GetSnapshot().GetCellCount());

    rig.Step(7 * 4);
    rig.Step(7 * 5);
    EXPECT_NE(0u, rig.lastWeek);
    EXPECT_EQ(rig.lastWeek, rig.module.GetSnapshot().GetWeek());
    EXPECT_EQ(kN, rig.module.GetSnapshot().GetCellCount());
}

// AC 6 (lake-only half) smoke: one Info for the lake-only path, per ingested revision.
TEST(HydrologyIngest, LakeOnlyWorldLogsExactlyOneInfo)
{
    IngestRig rig;
    rig.source.mode = ScriptedSource::Mode::kLakesOnly;
    ASSERT_EQ(StartResult::kReady, rig.module.CallStart());
    rig.Announce(5);
    rig.Announce(5);   // idempotent: no second Info
    EXPECT_EQ(1u, rig.log.Count(Level::kInfo, "lakes only"));
    EXPECT_EQ(0u, rig.log.Count(Level::kWarning));

    rig.source.mode = ScriptedSource::Mode::kLand;
    rig.Announce(6);
    EXPECT_EQ(1u, rig.log.Count(Level::kInfo, "lakes only"));
}

// AC 6 stepped half: through the stepped simulation, lake cells are Deep and protected cells are Fordable.
TEST(HydrologyIngest, SteppedLakeOnlyWorldHasDeepLakesAndFordableProtectedCells)
{
    using Draoi::HexWorld::Hydrology::Passability;
    IngestRig rig;
    rig.source.mode = ScriptedSource::Mode::kLakesOnlyProtected;
    rig.source.protectedCell = 2 * kW + 1;   // lake column x=1, row 2
    ASSERT_EQ(StartResult::kReady, rig.module.CallStart());
    rig.Announce(5);
    ASSERT_TRUE(rig.module.IsReady(5));
    for (uint64_t week = 1; week <= 3; ++week) { rig.Step(7 * week); }

    const auto snap = rig.module.GetSnapshot();
    ASSERT_EQ(kN, snap.GetCellCount());
    EXPECT_EQ(Passability::Deep, snap.PassabilityAt(1 * kW + 1));       // lake cell, unprotected
    EXPECT_EQ(Passability::Deep, snap.PassabilityAt(3 * kW + 1));
    EXPECT_EQ(Passability::Fordable, snap.PassabilityAt(2 * kW + 1));   // lake cell, protected
    EXPECT_EQ(Passability::Deep, snap.PassabilityAt(2 * kW + 4));       // the second lake
}
