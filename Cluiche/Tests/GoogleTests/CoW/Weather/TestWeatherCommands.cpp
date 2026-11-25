// A4 weather debug Feature 5: typed command model, parser and sinks (AC 13-15, 17, 19).
#include "WeatherParamTestKit.h"
#include <Shared/Weather/Debug/WeatherCommand.h>
#include <Shared/Weather/Debug/WeatherCommandSink.h>
#include <DraoiHexWorld/WorldCellFields.h>
#include <DraoiHexWorldWeather/WeatherSimulation.h>

namespace
{
using namespace WeatherParamKit;
using CoW::Weather::CommandError;
using CoW::Weather::WeatherCommand;
using CoW::Weather::WeatherCommandContext;
using CoW::Weather::WeatherCommandKind;
using CoW::Weather::WeatherVerb;
using CoW::Weather::ParseWeatherCommand;
using CoW::Weather::BuildForcingsFromCommand;
using CoW::Weather::QueuedSink;
using CoW::Weather::DirectSink;
using Draoi::HexWorld::Weather::ForcingKind;
using Draoi::HexWorld::Weather::WeatherForcing;
using Draoi::HexWorld::Weather::WeatherSimulation;

// ---- Fixtures ------------------------------------------------------------------------------------------------------

class WeatherCommandParseTest : public ::testing::Test
{
protected:
    WeatherCommandContext MakeContext(uint32_t cellCount = 100)
    {
        WeatherCommandContext ctx;
        ctx.cellCount = cellCount;
        // Fake resolvers for testing
        ctx.resolveSelector = [](const char* name, Dia::Core::Containers::DynamicArray<uint32_t>& cells) -> bool {
            if (strcmp(name, "valid_region") == 0)
            {
                cells.Add(10);
                cells.Add(11);
                cells.Add(12);
                return true;
            }
            return false;
        };
        ctx.checkPreset = [](const char* name, Dia::Core::Containers::DynamicArray<Dia::Core::Containers::String64>& avail) -> bool {
            if (strcmp(name, "known_preset") == 0) { return true; }
            avail.Add(Dia::Core::Containers::String64("preset_a"));
            avail.Add(Dia::Core::Containers::String64("preset_b"));
            return false;
        };
        ctx.checkCycle = [](const char* id) -> bool {
            return strcmp(id, "solar.cloud_base") == 0;
        };
        return ctx;
    }

    Json::Value Obj()
    {
        Json::Value v(Json::objectValue);
        return v;
    }
};

class WeatherCommandSinkTest : public ParamStageTest
{
protected:
    void SetUp() override
    {
        ParamStageTest::SetUp();
        ASSERT_TRUE(Load()) << err.key << ": " << err.reason;
        SpinUp(1);
        ASSERT_TRUE(stage.IsReadyForRevision(1));
    }
};

// ---- AC 14: Parse validation ---------------------------------------------------------------------------------------

TEST_F(WeatherCommandParseTest, ForceStormValidReturnsTrue)
{
    auto ctx = MakeContext();
    WeatherCommand cmd;
    CommandError err;

    Json::Value args = Obj();
    args["action"] = "storm";
    args["cell"] = 5;
    args["intensity"] = 0.8;
    args["weeks"] = 10;
    args["radius"] = 5;

    EXPECT_TRUE(ParseWeatherCommand(WeatherVerb::Force, args, ctx, cmd, err));
    EXPECT_EQ(WeatherCommandKind::ForceStorm, cmd.kind);
    EXPECT_EQ(5u, cmd.cell);
    EXPECT_FLOAT_EQ(0.8f, cmd.intensity);
    EXPECT_EQ(10u, cmd.weeks);
    EXPECT_EQ(5u, cmd.radius);
}

TEST_F(WeatherCommandParseTest, ForceStormDefaultRadiusIs3)
{
    auto ctx = MakeContext();
    WeatherCommand cmd;
    CommandError err;

    Json::Value args = Obj();
    args["action"] = "storm";
    args["cell"] = 5;
    args["intensity"] = 0.8;
    args["weeks"] = 10;
    // No radius specified

    EXPECT_TRUE(ParseWeatherCommand(WeatherVerb::Force, args, ctx, cmd, err));
    EXPECT_EQ(3u, cmd.radius);
}

TEST_F(WeatherCommandParseTest, ForceStormMissingCellReturnsFalse)
{
    auto ctx = MakeContext();
    WeatherCommand cmd;
    CommandError err;

    Json::Value args = Obj();
    args["action"] = "storm";
    args["intensity"] = 0.8;
    args["weeks"] = 10;

    EXPECT_FALSE(ParseWeatherCommand(WeatherVerb::Force, args, ctx, cmd, err));
    EXPECT_STREQ("cell", err.field.AsCStr());
}

TEST_F(WeatherCommandParseTest, ForceStormCellOutOfRangeReturnsFalse)
{
    auto ctx = MakeContext(10);
    WeatherCommand cmd;
    CommandError err;

    Json::Value args = Obj();
    args["action"] = "storm";
    args["cell"] = 15;
    args["intensity"] = 0.8;
    args["weeks"] = 10;

    EXPECT_FALSE(ParseWeatherCommand(WeatherVerb::Force, args, ctx, cmd, err));
    EXPECT_STREQ("cell", err.field.AsCStr());
}

TEST_F(WeatherCommandParseTest, ForceStormIntensityOutOfRangeReturnsFalse)
{
    auto ctx = MakeContext();
    WeatherCommand cmd;
    CommandError err;

    Json::Value args = Obj();
    args["action"] = "storm";
    args["cell"] = 5;
    args["intensity"] = 1.5;
    args["weeks"] = 10;

    EXPECT_FALSE(ParseWeatherCommand(WeatherVerb::Force, args, ctx, cmd, err));
    EXPECT_STREQ("intensity", err.field.AsCStr());
}

TEST_F(WeatherCommandParseTest, ForceStormWeeksOutOfRangeReturnsFalse)
{
    auto ctx = MakeContext();
    WeatherCommand cmd;
    CommandError err;

    Json::Value args = Obj();
    args["action"] = "storm";
    args["cell"] = 5;
    args["intensity"] = 0.8;
    args["weeks"] = 20;   // max 13 for storm

    EXPECT_FALSE(ParseWeatherCommand(WeatherVerb::Force, args, ctx, cmd, err));
    EXPECT_STREQ("weeks", err.field.AsCStr());
}

TEST_F(WeatherCommandParseTest, ForceHighPressureValidReturnsTrue)
{
    auto ctx = MakeContext();
    WeatherCommand cmd;
    CommandError err;

    Json::Value args = Obj();
    args["action"] = "high_pressure";
    args["cell"] = 10;
    args["intensity"] = 0.6;
    args["weeks"] = 20;

    EXPECT_TRUE(ParseWeatherCommand(WeatherVerb::Force, args, ctx, cmd, err));
    EXPECT_EQ(WeatherCommandKind::ForceHighPressure, cmd.kind);
    EXPECT_EQ(10u, cmd.cell);
    EXPECT_FLOAT_EQ(0.6f, cmd.intensity);
    EXPECT_EQ(20u, cmd.weeks);
}

TEST_F(WeatherCommandParseTest, ForceRainValidReturnsTrue)
{
    auto ctx = MakeContext();
    WeatherCommand cmd;
    CommandError err;

    Json::Value args = Obj();
    args["action"] = "rain";
    args["cell"] = 7;
    args["amount"] = 0.5;

    EXPECT_TRUE(ParseWeatherCommand(WeatherVerb::Force, args, ctx, cmd, err));
    EXPECT_EQ(WeatherCommandKind::ForceRain, cmd.kind);
    EXPECT_EQ(7u, cmd.cell);
    EXPECT_FLOAT_EQ(0.5f, cmd.amount);
    EXPECT_EQ(1u, cmd.weeks);   // always 1 week
}

TEST_F(WeatherCommandParseTest, ForceUnknownActionReturnsFalse)
{
    auto ctx = MakeContext();
    WeatherCommand cmd;
    CommandError err;

    Json::Value args = Obj();
    args["action"] = "unknown";

    EXPECT_FALSE(ParseWeatherCommand(WeatherVerb::Force, args, ctx, cmd, err));
    EXPECT_STREQ("action", err.field.AsCStr());
}

TEST_F(WeatherCommandParseTest, WindSetValidReturnsTrue)
{
    auto ctx = MakeContext();
    WeatherCommand cmd;
    CommandError err;

    Json::Value args = Obj();
    args["action"] = "set";
    args["cell"] = 8;
    args["degrees"] = 180.0;
    args["speed"] = 0.7;

    EXPECT_TRUE(ParseWeatherCommand(WeatherVerb::Wind, args, ctx, cmd, err));
    EXPECT_EQ(WeatherCommandKind::WindSet, cmd.kind);
    EXPECT_EQ(8u, cmd.cell);
    EXPECT_FLOAT_EQ(180.0f, cmd.degrees);
    EXPECT_FLOAT_EQ(0.7f, cmd.speed);
    EXPECT_GT(cmd.radians, 0.0f);   // degrees converted to radians
}

TEST_F(WeatherCommandParseTest, WindSetDegreesOutOfRangeReturnsFalse)
{
    auto ctx = MakeContext();
    WeatherCommand cmd;
    CommandError err;

    Json::Value args = Obj();
    args["action"] = "set";
    args["cell"] = 8;
    args["degrees"] = 400.0;   // > 360
    args["speed"] = 0.7;

    EXPECT_FALSE(ParseWeatherCommand(WeatherVerb::Wind, args, ctx, cmd, err));
    EXPECT_STREQ("degrees", err.field.AsCStr());
}

TEST_F(WeatherCommandParseTest, WindSetRegionValidReturnsTrue)
{
    auto ctx = MakeContext();
    WeatherCommand cmd;
    CommandError err;

    Json::Value args = Obj();
    args["action"] = "set_region";
    args["region"] = "valid_region";
    args["degrees"] = 90.0;
    args["speed"] = 0.5;

    EXPECT_TRUE(ParseWeatherCommand(WeatherVerb::Wind, args, ctx, cmd, err));
    EXPECT_EQ(WeatherCommandKind::WindSetRegion, cmd.kind);
    EXPECT_STREQ("valid_region", cmd.selectorName.AsCStr());
    EXPECT_EQ(3u, cmd.resolvedCells.Size());
    EXPECT_EQ(10u, cmd.resolvedCells[0]);
    EXPECT_EQ(11u, cmd.resolvedCells[1]);
    EXPECT_EQ(12u, cmd.resolvedCells[2]);
}

TEST_F(WeatherCommandParseTest, WindSetRegionAcceptsSelectorFieldAlias)
{
    auto ctx = MakeContext();
    WeatherCommand cmd;
    CommandError err;

    Json::Value args = Obj();
    args["action"] = "set_region";
    args["selector"] = "valid_region";
    args["degrees"] = 90.0;
    args["speed"] = 0.5;

    EXPECT_TRUE(ParseWeatherCommand(WeatherVerb::Wind, args, ctx, cmd, err));
    EXPECT_EQ(WeatherCommandKind::WindSetRegion, cmd.kind);
    EXPECT_STREQ("valid_region", cmd.selectorName.AsCStr());
}

TEST_F(WeatherCommandParseTest, WindSetRegionUnknownSelectorReturnsFalse)
{
    auto ctx = MakeContext();
    WeatherCommand cmd;
    CommandError err;

    Json::Value args = Obj();
    args["action"] = "set_region";
    args["region"] = "unknown_region";
    args["degrees"] = 90.0;
    args["speed"] = 0.5;

    EXPECT_FALSE(ParseWeatherCommand(WeatherVerb::Wind, args, ctx, cmd, err));
    EXPECT_STREQ("selector", err.field.AsCStr());
}

TEST_F(WeatherCommandParseTest, WindClearValidReturnsTrue)
{
    auto ctx = MakeContext();
    WeatherCommand cmd;
    CommandError err;

    Json::Value args = Obj();
    args["action"] = "clear";

    EXPECT_TRUE(ParseWeatherCommand(WeatherVerb::Wind, args, ctx, cmd, err));
    EXPECT_EQ(WeatherCommandKind::WindClear, cmd.kind);
}

TEST_F(WeatherCommandParseTest, StateExportValidReturnsTrue)
{
    auto ctx = MakeContext();
    WeatherCommand cmd;
    CommandError err;

    Json::Value args = Obj();
    args["action"] = "export";
    args["file"] = "export.json";

    EXPECT_TRUE(ParseWeatherCommand(WeatherVerb::State, args, ctx, cmd, err));
    EXPECT_EQ(WeatherCommandKind::StateExport, cmd.kind);
    EXPECT_STREQ("export.json", cmd.fileName.AsCStr());
}

TEST_F(WeatherCommandParseTest, StateExportFileWithPathSeparatorReturnsFalse)
{
    auto ctx = MakeContext();
    WeatherCommand cmd;
    CommandError err;

    Json::Value args = Obj();
    args["action"] = "export";
    args["file"] = "../etc/passwd";

    EXPECT_FALSE(ParseWeatherCommand(WeatherVerb::State, args, ctx, cmd, err));
    EXPECT_STREQ("file", err.field.AsCStr());
}

TEST_F(WeatherCommandParseTest, LoadPresetKnownNameReturnsTrue)
{
    auto ctx = MakeContext();
    WeatherCommand cmd;
    CommandError err;

    Json::Value args = Obj();
    args["name"] = "known_preset";

    EXPECT_TRUE(ParseWeatherCommand(WeatherVerb::LoadPreset, args, ctx, cmd, err));
    EXPECT_EQ(WeatherCommandKind::LoadPreset, cmd.kind);
    EXPECT_STREQ("known_preset", cmd.presetName.AsCStr());
}

TEST_F(WeatherCommandParseTest, LoadPresetUnknownNameReturnsErrorListingAvailable)
{
    auto ctx = MakeContext();
    WeatherCommand cmd;
    CommandError err;

    Json::Value args = Obj();
    args["name"] = "unknown_preset";

    EXPECT_FALSE(ParseWeatherCommand(WeatherVerb::LoadPreset, args, ctx, cmd, err));
    EXPECT_STREQ("name", err.field.AsCStr());
    // Error message should list available names
    EXPECT_NE(std::string::npos, std::string(err.message.AsCStr()).find("preset_a"));
    EXPECT_NE(std::string::npos, std::string(err.message.AsCStr()).find("preset_b"));
}

TEST_F(WeatherCommandParseTest, ParamsCycleEnabledReturnsTrue)
{
    auto ctx = MakeContext();
    WeatherCommand cmd;
    CommandError err;

    Json::Value args = Obj();
    args["id"] = "solar.cloud_base";
    args["enabled"] = true;

    EXPECT_TRUE(ParseWeatherCommand(WeatherVerb::ParamsCycle, args, ctx, cmd, err));
    EXPECT_EQ(WeatherCommandKind::ParamsCycle, cmd.kind);
    EXPECT_STREQ("solar.cloud_base", cmd.cycleId.AsCStr());
    EXPECT_TRUE(cmd.cycleEnabled);
}

TEST_F(WeatherCommandParseTest, ParamsCycleUnknownIdReturnsFalse)
{
    auto ctx = MakeContext();
    WeatherCommand cmd;
    CommandError err;

    Json::Value args = Obj();
    args["id"] = "unknown.cycle";
    args["enabled"] = true;

    EXPECT_FALSE(ParseWeatherCommand(WeatherVerb::ParamsCycle, args, ctx, cmd, err));
    EXPECT_STREQ("id", err.field.AsCStr());
}

TEST_F(WeatherCommandParseTest, FindDroughtsValidReturnsTrue)
{
    auto ctx = MakeContext();
    WeatherCommand cmd;
    CommandError err;

    Json::Value args = Obj();
    args["what"] = "droughts";
    args["weeks"] = 8;

    EXPECT_TRUE(ParseWeatherCommand(WeatherVerb::Find, args, ctx, cmd, err));
    EXPECT_EQ(WeatherCommandKind::FindDroughts, cmd.kind);
    EXPECT_EQ(8u, cmd.findWeeks);
}

TEST_F(WeatherCommandParseTest, NonNumericFieldReturnsFalse)
{
    auto ctx = MakeContext();
    WeatherCommand cmd;
    CommandError err;

    Json::Value args = Obj();
    args["action"] = "storm";
    args["cell"] = "not_a_number";
    args["intensity"] = 0.8;
    args["weeks"] = 10;

    EXPECT_FALSE(ParseWeatherCommand(WeatherVerb::Force, args, ctx, cmd, err));
    EXPECT_STREQ("cell", err.field.AsCStr());
}

// ---- AC 15: Forcing builders ---------------------------------------------------------------------------------------

TEST_F(WeatherCommandParseTest, BuildForcingsFromStormCreatesTwo)
{
    WeatherCommand cmd;
    cmd.kind = WeatherCommandKind::ForceStorm;
    cmd.cell = 5;
    cmd.intensity = 0.8f;
    cmd.weeks = 10;

    WeatherForcing forcings[4];
    uint32_t count = BuildForcingsFromCommand(cmd, forcings, 4);

    EXPECT_EQ(2u, count);
    EXPECT_EQ(ForcingKind::PressureHold, forcings[0].kind);
    EXPECT_EQ(5u, forcings[0].cell);
    EXPECT_FLOAT_EQ(0.3f * (1.0f - 0.8f), forcings[0].value);
    EXPECT_EQ(10u, forcings[0].weeksRemaining);
    EXPECT_EQ(ForcingKind::MoistureHold, forcings[1].kind);
    EXPECT_EQ(5u, forcings[1].cell);
    EXPECT_FLOAT_EQ(0.6f + 0.4f * 0.8f, forcings[1].value);
    EXPECT_EQ(10u, forcings[1].weeksRemaining);
}

TEST_F(WeatherCommandParseTest, BuildForcingsFromHighPressureCreatesTwo)
{
    WeatherCommand cmd;
    cmd.kind = WeatherCommandKind::ForceHighPressure;
    cmd.cell = 10;
    cmd.intensity = 0.6f;
    cmd.weeks = 20;

    WeatherForcing forcings[4];
    uint32_t count = BuildForcingsFromCommand(cmd, forcings, 4);

    EXPECT_EQ(2u, count);
    EXPECT_EQ(ForcingKind::PressureHold, forcings[0].kind);
    EXPECT_FLOAT_EQ(0.7f + 0.3f * 0.6f, forcings[0].value);
    EXPECT_EQ(ForcingKind::MoistureHold, forcings[1].kind);
    EXPECT_FLOAT_EQ(0.3f * (1.0f - 0.6f), forcings[1].value);
}

TEST_F(WeatherCommandParseTest, BuildForcingsFromRainCreatesOne)
{
    WeatherCommand cmd;
    cmd.kind = WeatherCommandKind::ForceRain;
    cmd.cell = 7;
    cmd.amount = 0.5f;

    WeatherForcing forcings[4];
    uint32_t count = BuildForcingsFromCommand(cmd, forcings, 4);

    EXPECT_EQ(1u, count);
    EXPECT_EQ(ForcingKind::Rain, forcings[0].kind);
    EXPECT_EQ(7u, forcings[0].cell);
    EXPECT_FLOAT_EQ(0.5f, forcings[0].value);
    EXPECT_EQ(1u, forcings[0].weeksRemaining);
}

TEST_F(WeatherCommandParseTest, BuildForcingsFromWindSetCreatesOne)
{
    WeatherCommand cmd;
    cmd.kind = WeatherCommandKind::WindSet;
    cmd.cell = 8;
    cmd.radians = 3.14159f;
    cmd.speed = 0.7f;

    WeatherForcing forcings[4];
    uint32_t count = BuildForcingsFromCommand(cmd, forcings, 4);

    EXPECT_EQ(1u, count);
    EXPECT_EQ(ForcingKind::WindOverride, forcings[0].kind);
    EXPECT_EQ(8u, forcings[0].cell);
    EXPECT_FLOAT_EQ(3.14159f, forcings[0].value);
    EXPECT_FLOAT_EQ(0.7f, forcings[0].value2);
    EXPECT_EQ(0u, forcings[0].weeksRemaining);   // until cleared
}

TEST_F(WeatherCommandParseTest, BuildForcingsFromWindSetRegionCreatesOnePerCell)
{
    WeatherCommand cmd;
    cmd.kind = WeatherCommandKind::WindSetRegion;
    cmd.radians = 1.57f;
    cmd.speed = 0.5f;
    cmd.resolvedCells.Add(10);
    cmd.resolvedCells.Add(11);
    cmd.resolvedCells.Add(12);

    WeatherForcing forcings[8];
    uint32_t count = BuildForcingsFromCommand(cmd, forcings, 8);

    EXPECT_EQ(3u, count);
    for (uint32_t i = 0; i < count; ++i)
    {
        EXPECT_EQ(ForcingKind::WindOverride, forcings[i].kind);
        EXPECT_EQ(10u + i, forcings[i].cell);
        EXPECT_FLOAT_EQ(1.57f, forcings[i].value);
        EXPECT_FLOAT_EQ(0.5f, forcings[i].value2);
        EXPECT_EQ(0u, forcings[i].weeksRemaining);
    }
}

// ---- AC 13, 19: Queued sink ----------------------------------------------------------------------------------------

TEST_F(WeatherCommandSinkTest, QueuedSinkStormQueuesAtNextCapture)
{
    QueuedSink sink(stage);
    WeatherCommand cmd;
    cmd.kind = WeatherCommandKind::ForceStorm;
    cmd.cell = 5;
    cmd.intensity = 0.8f;
    cmd.weeks = 10;

    const uint32_t beforeCount = stage.QueueCount();
    auto result = sink.Apply(cmd);
    EXPECT_TRUE(result.success) << result.message.AsCStr();
    EXPECT_EQ(beforeCount + 2, stage.QueueCount());   // storm = 2 forcings

    // Not applied yet
    const auto* sim = stage.ReadableSim();
    ASSERT_NE(nullptr, sim);
    EXPECT_EQ(0u, sim->ForcingCount());

    // After step, applied
    Step(0);
    EXPECT_EQ(2u, sim->ForcingCount());
}

TEST_F(WeatherCommandSinkTest, QueuedSinkWindSetRegionQueuesOneForcing)
{
    QueuedSink sink(stage);
    WeatherCommand cmd;
    cmd.kind = WeatherCommandKind::WindSetRegion;
    cmd.radians = 1.57f;
    cmd.speed = 0.5f;
    cmd.resolvedCells.Add(10);
    cmd.resolvedCells.Add(11);

    auto result = sink.Apply(cmd);
    EXPECT_TRUE(result.success) << result.message.AsCStr();
    EXPECT_EQ(1u, stage.QueueCount());   // ONE region forcing

    Step(0);
    const auto* sim = stage.ReadableSim();
    ASSERT_NE(nullptr, sim);
    EXPECT_EQ(1u, sim->ForcingCount());   // but it covers multiple cells
}

TEST_F(WeatherCommandSinkTest, QueuedSinkWindClearQueues)
{
    QueuedSink sink(stage);
    WeatherCommand cmd;
    cmd.kind = WeatherCommandKind::WindClear;

    auto result = sink.Apply(cmd);
    EXPECT_TRUE(result.success) << result.message.AsCStr();
    EXPECT_EQ(1u, stage.QueueCount());
}

TEST_F(WeatherCommandSinkTest, QueuedSinkFullQueueReturnsError)
{
    QueuedSink sink(stage);
    // Fill the queue with 128 entries
    for (uint32_t i = 0; i < 128; ++i)
    {
        ASSERT_TRUE(stage.QueueClearWindOverrides()) << i;
    }
    EXPECT_EQ(128u, stage.QueueCount());

    // Next command should fail
    WeatherCommand cmd;
    cmd.kind = WeatherCommandKind::ForceRain;
    cmd.cell = 5;
    cmd.amount = 0.5f;

    auto result = sink.Apply(cmd);
    EXPECT_FALSE(result.success);
    EXPECT_NE(std::string::npos, std::string(result.message.AsCStr()).find("full"));
}

// ---- AC 17: Direct sink equivalence -------------------------------------------------------------------------------

TEST_F(WeatherCommandSinkTest, DirectAndQueuedSinksGiveIdenticalResults)
{
    // Build a reference sim (direct sink)
    WeatherSimulation directSim;
    Draoi::HexWorld::Weather::WeatherTerrain terrain = Draoi::HexWorld::Weather::Testing::MakeHexTerrain(4, 4);
    const Draoi::HexWorld::BiomeRegistry& reg = Draoi::HexWorld::Weather::Testing::TestRegistry();
    Draoi::HexWorld::Weather::WeatherParameters params = Draoi::HexWorld::Weather::Testing::MakeTestParams();
    ASSERT_TRUE(directSim.Initialise(terrain, params, reg, nullptr));

    DirectSink directSink(directSim);

    // Apply commands to direct sink
    WeatherCommand cmd1;
    cmd1.kind = WeatherCommandKind::ForceStorm;
    cmd1.cell = 5;
    cmd1.intensity = 0.8f;
    cmd1.weeks = 10;
    EXPECT_TRUE(directSink.Apply(cmd1).success);

    WeatherCommand cmd2;
    cmd2.kind = WeatherCommandKind::WindSet;
    cmd2.cell = 3;
    cmd2.radians = 1.57f;
    cmd2.speed = 0.6f;
    EXPECT_TRUE(directSink.Apply(cmd2).success);

    // Step the direct sim
    Dia::ParallelExecutor::SerialExecutor executor;
    directSim.Step(params, Draoi::HexWorld::Weather::Season::Spring, 0, reg, nullptr,
                   Draoi::HexWorld::Weather::HydrologyInputs(), Draoi::HexWorld::Weather::InfluenceSnapshot(), executor);

    // Apply same commands to queued sink and step
    QueuedSink queuedSink(stage);
    EXPECT_TRUE(queuedSink.Apply(cmd1).success);
    EXPECT_TRUE(queuedSink.Apply(cmd2).success);
    Step(0);

    // Compare fields byte-for-byte
    const auto& directFields = directSim.Fields();
    const auto* queuedSim = stage.ReadableSim();
    ASSERT_NE(nullptr, queuedSim);
    const auto& queuedFields = queuedSim->Fields();

    EXPECT_EQ(directFields.moisture.Size(), queuedFields.moisture.Size());
    for (uint32_t i = 0; i < directFields.moisture.Size(); ++i)
    {
        EXPECT_FLOAT_EQ(directFields.moisture[i], queuedFields.moisture[i]) << "cell " << i;
        EXPECT_FLOAT_EQ(directFields.temperature[i], queuedFields.temperature[i]) << "cell " << i;
        EXPECT_FLOAT_EQ(directFields.pressure[i], queuedFields.pressure[i]) << "cell " << i;
        EXPECT_FLOAT_EQ(directFields.windDirection[i], queuedFields.windDirection[i]) << "cell " << i;
        EXPECT_FLOAT_EQ(directFields.windSpeed[i], queuedFields.windSpeed[i]) << "cell " << i;
    }
}

}  // namespace
