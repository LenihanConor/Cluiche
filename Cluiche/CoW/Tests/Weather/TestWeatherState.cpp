// A4 weather-debug Feature 5, task 18: the StateReplace apply branch and the logic behind `cow.weather.state`
// export / import (AC 16). Export writes a draoi.weather_state file; import validates it fully and only then queues a
// replacement that the next Capture applies (reseed, then restore the saved committed state).
#include <TestPaths.h>
#include "WeatherParamTestKit.h"

#include <cstdio>
#include <string>
#include <chrono>

#include <DiaValueSchema/ValueSchemaLoader.h>
#include <DiaValueSchema/ValueSchemaRegistry.h>
#include <World/Weather/Debug/WeatherStateCommands.h>
#include <World/Weather/WeatherSaveFields.h>

namespace
{
using namespace WeatherParamKit;
using Dia::Observation::Log::LogLevel;
using Draoi::HexWorld::SavedField;
namespace fs = std::filesystem;

std::string ReadLayersSidecar()
{
    std::error_code ec;
    fs::path dir = fs::absolute(fs::path(__FILE__), ec).parent_path();
    while (!dir.empty())
    {
        const fs::path candidate = dir / "Cluiche/Assets/CoW/Global/Weather/weather_layers.schema.json";
        if (fs::is_regular_file(candidate, ec))
        {
            std::ifstream in(candidate, std::ios::binary);
            std::stringstream ss;
            ss << in.rdbuf();
            return ss.str();
        }
        const fs::path parent = dir.parent_path();
        if (parent == dir) { break; }
        dir = parent;
    }
    ADD_FAILURE() << "layers sidecar not found";
    return std::string();
}

std::string ReadAll(const fs::path& p)
{
    std::ifstream in(p, std::ios::binary);
    std::stringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

void WriteAll(const fs::path& p, const std::string& text)
{
    std::ofstream out(p, std::ios::binary | std::ios::trunc);
    out << text;
}

class WeatherStateTest : public ParamStageTest
{
protected:
    void SetUp() override
    {
        ParamStageTest::SetUp();
        ASSERT_TRUE(Load()) << err.key << ": " << err.reason;
        Dia::ValueSchema::LoadResult r = Dia::ValueSchema::ValueSchemaLoader::LoadFromText(ReadLayersSidecar().c_str(), "layers.json");
        ASSERT_TRUE(r.mOk);
        for (unsigned i = 0; i < r.mEntries.Size(); ++i)
        {
            ASSERT_EQ(Dia::ValueSchema::RegisterResult::Ok, layers.Register(r.mEntries[i]));
        }
        layers.Publish();
        Draoi::HexWorld::SaveError serr;
        ASSERT_TRUE(CoW::Weather::ResolveWeatherSaveFields(layers, fields, serr)) << serr.field.AsCStr();
        spec = CoW::Weather::WeatherSaveRecordSpec(fields);
        static int counter = 0;
        dir = Dia::Testing::TempDir() / ("cow_weather_state_test_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + "_" + std::to_string(counter++));
        fs::remove_all(dir);
        SpinUp(1);
        ASSERT_TRUE(stage.IsReadyForRevision(1));
    }
    void TearDown() override
    {
        std::error_code ec;
        fs::remove_all(dir, ec);
        ParamStageTest::TearDown();
    }

    // Steps weeks [from, to) (committed week = index).
    void StepWeeks(uint32_t from, uint32_t to) { for (uint32_t w = from; w < to; ++w) { Step(static_cast<uint64_t>(w) * 7u); } }

    CoW::Weather::WeatherStateResult Export(const std::string& file) { return CoW::Weather::ExportWeatherState(stage, dir.string(), file); }
    CoW::Weather::WeatherStateResult Import(const std::string& file) { return CoW::Weather::ImportWeatherState(stage, spec, dir.string(), file); }
    fs::path PathOf(const std::string& file) const { return dir / (file + ".json"); }

    // A copy of the committed fields (WeatherFields has a capacity-bound copy, so copy element-wise).
    static void CopyFields(const Draoi::HexWorld::Weather::WeatherFields& src, Draoi::HexWorld::Weather::WeatherFields& dst)
    {
        dst.Resize(src.CellCount());
        const float* s[CoW::Weather::kWeatherSaveFieldCount];
        float* d[CoW::Weather::kWeatherSaveFieldCount];
        CoW::Weather::WeatherFieldPointers(src, s);
        CoW::Weather::WeatherFieldPointers(dst, d);
        for (uint32_t f = 0; f < CoW::Weather::kWeatherSaveFieldCount; ++f)
        {
            for (uint32_t c = 0; c < src.CellCount(); ++c) { d[f][c] = s[f][c]; }
        }
    }

    void ExpectRejectedWithoutQueuing(const std::string& file, const char* needle)
    {
        const uint32_t before = stage.QueueCount();
        const uint32_t replaces = stage.StateReplaceCount();
        const CoW::Weather::WeatherStateResult r = Import(file);
        EXPECT_FALSE(r.ok) << file;
        if (needle != nullptr) { EXPECT_NE(std::string::npos, r.message.find(needle)) << r.message; }
        EXPECT_EQ(before, stage.QueueCount()) << file;
        EXPECT_EQ(replaces, stage.StateReplaceCount());
    }

    Dia::ValueSchema::ValueSchemaRegistry layers;
    SavedField fields[CoW::Weather::kWeatherSaveFieldCount];
    CoW::WorldStep::RecordSpec spec;
    fs::path dir;
};
}

TEST_F(WeatherStateTest, ExportThenImportReproducesTheCommittedStateBitIdenticallyAtTheNextCapture)
{
    StepWeeks(0, 3);
    const CoW::Weather::WeatherSnapshot before = stage.GetSnapshot();
    ASSERT_NE(nullptr, before.fields);
    Draoi::HexWorld::Weather::WeatherFields exported;
    CopyFields(*before.fields, exported);
    const uint64_t exportedWeek = before.week;
    Dia::Core::Containers::DynamicArray<Draoi::HexWorld::BiomeIndex> exportedBiomes;
    const uint32_t cells = stage.CommittedSim()->Terrain().biome.Size();
    exportedBiomes.Reserve(cells);
    for (uint32_t i = 0; i < cells; ++i) { exportedBiomes.Add(stage.CommittedSim()->Terrain().biome[i]); }

    const CoW::Weather::WeatherStateResult ex = Export("round");
    ASSERT_TRUE(ex.ok) << ex.message;
    EXPECT_TRUE(fs::is_regular_file(PathOf("round")));

    StepWeeks(3, 7);   // the state moves on
    ASSERT_FALSE(WT::SameFields(exported, *stage.GetSnapshot().fields));

    const CoW::Weather::WeatherStateResult im = Import("round");
    ASSERT_TRUE(im.ok) << im.message;
    EXPECT_NE(std::string::npos, im.message.find("applies at the next weekly step (Capture)")) << im.message;
    EXPECT_EQ(1u, stage.QueueCount());
    EXPECT_FALSE(WT::SameFields(exported, *stage.GetSnapshot().fields));   // not before Capture
    EXPECT_EQ(0u, stage.StateReplaceCount());

    stage.Capture(static_cast<Dia::DeferredStep::StepKey>(7u * 7u));
    EXPECT_EQ(0u, stage.QueueCount());
    const CoW::Weather::WeatherSnapshot after = stage.GetSnapshot();
    ASSERT_NE(nullptr, after.fields);
    EXPECT_TRUE(WT::SameFields(exported, *after.fields));
    EXPECT_EQ(exportedWeek, after.week);
    for (uint32_t i = 0; i < cells; ++i) { EXPECT_EQ(exportedBiomes[i], stage.CommittedSim()->Terrain().biome[i]) << i; }
    EXPECT_EQ(1u, stage.StateReplaceCount());
    stage.Run(exec);
    stage.Commit();
    EXPECT_TRUE(stage.IsReady());

    EXPECT_EQ(0u, Log().Count(LogLevel::kWarning, "state replace"));
    EXPECT_EQ(-1, Log().IndexOf("state replace drained"));
    EXPECT_GE(Log().IndexOf("state replace applied"), 0);
    EXPECT_GE(Log().IndexOf("state exported"), 0);
    EXPECT_GE(Log().IndexOf("state import queued"), 0);
}

TEST_F(WeatherStateTest, ImportOfAnotherCellCountIsRejectedBeforeQueuing)
{
    WeatherSimulation other;
    WeatherTerrain t;
    WT::HexTerrainOptions o;
    o.waterColumns = 2;
    o.latitudeRamp = true;
    WeatherTestWorld::CopyTerrain(WT::MakeHexTerrain(6, 4, o), t);
    ASSERT_TRUE(other.Initialise(t, Snapshot(), WT::TestRegistry(), nullptr));
    Json::Value out(Json::objectValue);
    ASSERT_TRUE(CoW::Weather::EncodeState(other, 1, WT::TestRegistry(), out));
    fs::create_directories(dir);
    WriteAll(PathOf("small"), Draoi::HexWorld::Serialize(out));
    ExpectRejectedWithoutQueuing("small", "dimensions");
    EXPECT_GE(Log().Count(LogLevel::kWarning, "state import rejected"), 1u);
}

TEST_F(WeatherStateTest, ImportOfSameCellCountButOtherWidthAndHeightIsRejected)
{
    ASSERT_TRUE(Export("swap").ok);
    Json::Value doc = ParseJson(ReadAll(PathOf("swap")));
    const uint32_t w = doc["width"].asUInt();
    doc["width"] = doc["height"].asUInt();
    doc["height"] = w;
    WriteAll(PathOf("swap"), Draoi::HexWorld::Serialize(doc));
    ExpectRejectedWithoutQueuing("swap", "dimensions");
}

TEST_F(WeatherStateTest, ImportOfAWrongFormatIsRejectedBeforeQueuing)
{
    ASSERT_TRUE(Export("fmt").ok);
    Json::Value doc = ParseJson(ReadAll(PathOf("fmt")));
    doc["format"] = "cow.terrain_state";
    WriteAll(PathOf("fmt"), Draoi::HexWorld::Serialize(doc));
    ExpectRejectedWithoutQueuing("fmt", "format");
}

TEST_F(WeatherStateTest, ImportOfANonFiniteValueIsRejectedBeforeQueuing)
{
    ASSERT_TRUE(Export("nan").ok);
    std::string text = ReadAll(PathOf("nan"));
    const size_t key = text.find("\"moisture\"");
    ASSERT_NE(std::string::npos, key);
    const size_t open = text.find('[', key);
    const size_t end = text.find_first_of(",]", open);
    ASSERT_NE(std::string::npos, end);
    text.replace(open + 1, end - open - 1, "1e999");
    WriteAll(PathOf("nan"), text);
    ExpectRejectedWithoutQueuing("nan", nullptr);

    text.replace(open + 1, 5, "NaN");   // a NaN literal is no better
    WriteAll(PathOf("nan"), text);
    ExpectRejectedWithoutQueuing("nan", nullptr);
}

TEST_F(WeatherStateTest, ImportOfGarbageOrAMissingFileIsRejectedBeforeQueuing)
{
    fs::create_directories(dir);
    WriteAll(PathOf("junk"), "{ this is not json");
    ExpectRejectedWithoutQueuing("junk", nullptr);
    ExpectRejectedWithoutQueuing("absent", "absent");
}

TEST_F(WeatherStateTest, FileNamesWithSeparatorsOrDotDotAreRejectedByBothDirections)
{
    for (const char* bad : { "a/b", "a\\b", "..", "../x", "x..y", "", "C:evil" })
    {
        SCOPED_TRACE(bad);
        ExpectRejectedWithoutQueuing(bad, nullptr);
        EXPECT_FALSE(Export(bad).ok);
        EXPECT_FALSE(CoW::Weather::IsValidStateFileName(bad));
    }
    EXPECT_TRUE(CoW::Weather::IsValidStateFileName("good_name-1"));
    EXPECT_FALSE(fs::exists(dir.parent_path() / "x.json"));
}

TEST_F(WeatherStateTest, ImportIntoAFullQueueIsAnErrorReplyAndQueuesNothing)
{
    ASSERT_TRUE(Export("full").ok);
    for (uint32_t i = 0; i < 128; ++i) { ASSERT_TRUE(stage.QueueClearWindOverrides()) << i; }
    const CoW::Weather::WeatherStateResult r = Import("full");
    EXPECT_FALSE(r.ok);
    EXPECT_NE(std::string::npos, r.message.find("queue is full")) << r.message;
    EXPECT_EQ(128u, stage.QueueCount());
}

TEST_F(WeatherStateTest, ExportOverwritesAnExistingFileAndSaysSo)
{
    StepWeeks(0, 2);
    const CoW::Weather::WeatherStateResult first = Export("over");
    ASSERT_TRUE(first.ok) << first.message;
    EXPECT_EQ(std::string::npos, first.message.find("overwrote"));
    const std::string a = ReadAll(PathOf("over"));
    StepWeeks(2, 4);
    const CoW::Weather::WeatherStateResult second = Export("over");
    ASSERT_TRUE(second.ok) << second.message;
    EXPECT_NE(std::string::npos, second.message.find("overwrote")) << second.message;
    const std::string b = ReadAll(PathOf("over"));
    EXPECT_NE(a, b);
    const Json::Value doc = ParseJson(b);
    EXPECT_EQ("draoi.weather_state", doc["format"].asString());
}

TEST_F(WeatherStateTest, StateReplaceCountCountsEachAppliedReplaceOnceAndNotRejectedImports)
{
    ASSERT_TRUE(Export("cnt").ok);
    ExpectRejectedWithoutQueuing("nothere", nullptr);
    EXPECT_EQ(0u, stage.StateReplaceCount());
    ASSERT_TRUE(Import("cnt").ok);
    ASSERT_TRUE(Import("cnt").ok);
    EXPECT_EQ(0u, stage.StateReplaceCount());   // queued, not applied
    Step(7u * 7u);
    EXPECT_EQ(2u, stage.StateReplaceCount());
    Step(8u * 7u);
    EXPECT_EQ(2u, stage.StateReplaceCount());   // nothing queued: unchanged
}

TEST_F(WeatherStateTest, QueuedStateReplaceThatDoesNotFitTheSimIsRefusedWithAWarningAndChangesNothing)
{
    StepWeeks(0, 2);
    CoW::Weather::WeatherStateRecord record;
    record.cellCount = 5;
    record.fields.Resize(5);
    ASSERT_TRUE(stage.QueueStateReplace(record));
    Draoi::HexWorld::Weather::WeatherFields keep;
    CopyFields(*stage.GetSnapshot().fields, keep);
    stage.Capture(static_cast<Dia::DeferredStep::StepKey>(2u * 7u));
    EXPECT_TRUE(WT::SameFields(keep, *stage.GetSnapshot().fields));
    EXPECT_EQ(0u, stage.StateReplaceCount());
    EXPECT_GE(Log().Count(LogLevel::kWarning, "state replace refused"), 1u);
    stage.Run(exec);
    stage.Commit();
}
