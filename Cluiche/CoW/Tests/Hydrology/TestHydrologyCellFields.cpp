// Hydrology F3 Task 20: the hydro.* WorldCellFields slot on HydrologyModule (AC 64). Driven headless through the module's
// test seam, as TestHydrologyModule.cpp does.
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
using Draoi::HexWorld::Hydrology::BasinKind;

class CellFieldsProbe : public CoW::HydrologyModule
{
public:
    explicit CellFieldsProbe(const StringCRC& id) : CoW::HydrologyModule(id) {}
    StartResult CallStart() { return DoStart(); }
    Dia::ApplicationFlow::StopResult CallStop() { return DoStop(); }
    void CallUpdate()
    {
        Dia::SimTime::SimTimeContext ctx{ Dia::Core::TimeAbsolute::Zero(), Dia::Core::TimeRelative::Zero(), 0, 1.0f, false };
        DoUpdate(ctx);
    }
};

struct Rig
{
    Rig()
        : harness(WsTest::Config("hydro", 7, true))
        , module(StringCRC("HydrologyModule"))
        , fixed(kN)
    {
        bus.Initialize();
        bus.RegisterType<CoW::WorldGenerationComplete, 4>();
        bus.RegisterType<CoW::WorldGenerationFailed, 4>();
        bus.RegisterType<CoW::HydrologyUpdated, 4>();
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
    ~Rig() { module.CallStop(); }

    void Announce(uint32_t revision)
    {
        CoW::WorldGenerationComplete msg;
        msg.worldRevision = revision;
        ASSERT_TRUE(bus.Broadcast(msg));
        bus.Update();
        module.CallUpdate();   // spin-up (synchronous) finished: the world becomes readable
    }
    void Capture(uint64_t day) { module.GetStage().Capture(static_cast<Dia::DeferredStep::StepKey>(day)); }
    void Run() { module.GetStage().Run(exec); }
    void Commit() { module.GetStage().Commit(); bus.Update(); }
    void Step(uint64_t day) { Capture(day); Run(); Commit(); }

    float Read(const char* field, uint32_t cell)
    {
        Draoi::HexWorld::WorldCellFields& f = module.GetCellFields();
        f.SetCell(cell);
        return f.GetFloat(StringCRC("hydro"), StringCRC(field));
    }

    WsTest::Harness harness;
    CellFieldsProbe module;
    Dia::MessageBus::Bus bus;
    FakeWorldSource source;
    FakeHold hold;
    FixedWaterInput fixed;
    HydrologyParameters params = Draoi::HexWorld::Hydrology::MakeTestParameters(T::ShippedBiomeRegistry());
    Dia::ParallelExecutor::SerialExecutor exec;
};

const char* const kAllFields[] = { "surface_water", "soil_moisture", "ground_water", "river_flow", "open_water",
                                   "ice", "glacier", "passability", "flooded", "basin_kind" };

std::vector<float> ReadAll(Rig& rig, const char* field)
{
    std::vector<float> out;
    for (uint32_t c = 0; c < kN; ++c) { out.push_back(rig.Read(field, c)); }
    return out;
}
}

TEST(HydrologyCellFields, EmptyBeforeTheFirstWorld)
{
    Rig rig;
    ASSERT_EQ(StartResult::kReady, rig.module.CallStart());
    for (const char* name : kAllFields)
    {
        EXPECT_FALSE(rig.module.GetCellFields().Has(StringCRC("hydro"), StringCRC(name))) << name;
    }
}

TEST(HydrologyCellFields, EveryFieldIsRegisteredOnceTheWorldIsReady)
{
    Rig rig;
    ASSERT_EQ(StartResult::kReady, rig.module.CallStart());
    rig.Announce(5);
    ASSERT_TRUE(rig.module.IsReady(5));
    for (const char* name : kAllFields)
    {
        EXPECT_TRUE(rig.module.GetCellFields().Has(StringCRC("hydro"), StringCRC(name))) << name;
    }
}

TEST(HydrologyCellFields, ReadsTheCommittedValuePerCell)
{
    Rig rig;
    ASSERT_EQ(StartResult::kReady, rig.module.CallStart());
    rig.Announce(5);
    rig.Step(CoW::kDaysPerWeek * 3);
    rig.Step(CoW::kDaysPerWeek * 4);
    const HydrologySimulation* sim = rig.module.GetStage().CommittedSim();
    ASSERT_NE(nullptr, sim);
    const auto& fields = sim->Fields();
    float soilSum = 0.0f, riverSum = 0.0f;
    for (uint32_t c = 0; c < kN; ++c)
    {
        EXPECT_EQ(fields.soilMoisture[c], rig.Read("soil_moisture", c)) << "cell " << c;
        EXPECT_EQ(fields.riverFlow[c], rig.Read("river_flow", c)) << "cell " << c;
        EXPECT_EQ(fields.surfaceWater[c], rig.Read("surface_water", c)) << "cell " << c;
        EXPECT_EQ(fields.groundWater[c], rig.Read("ground_water", c)) << "cell " << c;
        EXPECT_EQ(fields.ice[c], rig.Read("ice", c)) << "cell " << c;
        EXPECT_EQ(fields.openWater[c], rig.Read("open_water", c)) << "cell " << c;
        EXPECT_EQ(fields.glacier[c], rig.Read("glacier", c)) << "cell " << c;
        EXPECT_EQ(static_cast<float>(fields.passability[c]), rig.Read("passability", c)) << "cell " << c;
        rig.module.GetCellFields().SetCell(c);
        const bool flooded = rig.module.GetCellFields().GetBool(StringCRC("hydro"), StringCRC("flooded"));
        EXPECT_EQ(fields.flooded[c] != 0, flooded) << "cell " << c;
        EXPECT_EQ(flooded ? 1.0f : 0.0f, rig.Read("flooded", c)) << "cell " << c;
        soilSum += rig.Read("soil_moisture", c);
        riverSum += rig.Read("river_flow", c);
    }
    EXPECT_GT(soilSum, 0.0f);
    EXPECT_GT(riverSum, 0.0f);
}

TEST(HydrologyCellFields, BasinKindReadsNoneLakeAndDry)
{
    Rig rig;
    ASSERT_EQ(StartResult::kReady, rig.module.CallStart());
    rig.Announce(5);
    const HydrologySimulation* sim = rig.module.GetStage().CommittedSim();
    ASSERT_NE(nullptr, sim);
    uint32_t none = 0, lake = 0, dry = 0;
    for (uint32_t c = 0; c < kN; ++c)
    {
        const float v = rig.Read("basin_kind", c);
        EXPECT_EQ(static_cast<float>(static_cast<uint8_t>(sim->BasinKindOf(c))), v) << "cell " << c;
        if (v == static_cast<float>(static_cast<uint8_t>(BasinKind::None))) { ++none; }
        else if (v == static_cast<float>(static_cast<uint8_t>(BasinKind::Lake))) { ++lake; }
        else if (v == static_cast<float>(static_cast<uint8_t>(BasinKind::Dry))) { ++dry; }
    }
    EXPECT_GT(none, 0u);
    EXPECT_GT(lake, 0u);
    EXPECT_GT(dry, 0u);
}

TEST(HydrologyCellFields, AReadBetweenCaptureAndCommitReturnsThePreviousCommittedValue)
{
    Rig rig;
    ASSERT_EQ(StartResult::kReady, rig.module.CallStart());
    rig.Announce(5);
    rig.Step(CoW::kDaysPerWeek * 3);
    const char* const watched[] = { "soil_moisture", "river_flow", "surface_water", "ground_water", "open_water" };
    std::vector<std::vector<float>> before;
    for (const char* name : watched) { before.push_back(ReadAll(rig, name)); }

    rig.Capture(CoW::kDaysPerWeek * 4);
    rig.Run();
    for (size_t i = 0; i < before.size(); ++i)
    {
        EXPECT_EQ(before[i], ReadAll(rig, watched[i])) << watched[i] << " changed before Commit";
    }
    rig.Commit();
    bool anyChanged = false;
    for (size_t i = 0; i < before.size(); ++i) { anyChanged = anyChanged || before[i] != ReadAll(rig, watched[i]); }
    EXPECT_TRUE(anyChanged) << "the step changed nothing, so the check above proves nothing";
}

TEST(HydrologyCellFields, EmptyAfterStop)
{
    Rig rig;
    ASSERT_EQ(StartResult::kReady, rig.module.CallStart());
    rig.Announce(5);
    ASSERT_TRUE(rig.module.GetCellFields().Has(StringCRC("hydro"), StringCRC("soil_moisture")));
    rig.module.CallStop();
    for (const char* name : kAllFields)
    {
        EXPECT_FALSE(rig.module.GetCellFields().Has(StringCRC("hydro"), StringCRC(name))) << name;
    }
}

TEST(HydrologyCellFields, ASecondWorldReRegistersAndReadsTheNewWorld)
{
    Rig rig;
    ASSERT_EQ(StartResult::kReady, rig.module.CallStart());
    rig.Announce(5);
    rig.Step(CoW::kDaysPerWeek * 3);
    rig.Step(CoW::kDaysPerWeek * 4);
    const std::vector<float> firstWorld = ReadAll(rig, "soil_moisture");

    // A new world: the old sim is no longer readable until the new one is spun up.
    CoW::WorldGenerationComplete msg;
    msg.worldRevision = 6;
    ASSERT_TRUE(rig.bus.Broadcast(msg));
    rig.bus.Update();
    EXPECT_TRUE(rig.module.GetCellFields().Has(StringCRC("hydro"), StringCRC("soil_moisture")));
    for (uint32_t c = 0; c < kN; ++c) { EXPECT_EQ(0.0f, rig.Read("soil_moisture", c)); }

    rig.module.CallUpdate();
    ASSERT_TRUE(rig.module.IsReady(6));
    const HydrologySimulation* sim = rig.module.GetStage().CommittedSim();
    ASSERT_NE(nullptr, sim);
    for (const char* name : kAllFields) { EXPECT_TRUE(rig.module.GetCellFields().Has(StringCRC("hydro"), StringCRC(name))) << name; }
    for (uint32_t c = 0; c < kN; ++c) { EXPECT_EQ(sim->Fields().soilMoisture[c], rig.Read("soil_moisture", c)) << "cell " << c; }
    EXPECT_NE(firstWorld, ReadAll(rig, "soil_moisture"));   // a fresh spin-up, not the stepped first world
}
