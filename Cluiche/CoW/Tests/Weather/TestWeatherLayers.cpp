// A4 weather-debug Task 11: the ten weather cell layers (eight scalar sim fields + two wind components) and the
// WorldCellFields slot 'weather'. Spec ACs 1, 1a, 2, 3, 32, 33, 34 plus the WorldCellFields clauses.
// The registration/cell-field classes are tested over a fake source; the wind derivation, the commit-driven version and
// the module lifecycle over the real stage. The registry runs on the test thread (its default owner-PU check passes).
#include <gtest/gtest.h>

#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include <Modules/Weather/WeatherModule.h>   // first: pulls WorldGenerationModule.h before windows.h
#include <Modules/Weather/WeatherMessages.h>
#include <Modules/WeatherDebug/WeatherCellFields.h>
#include <Modules/WeatherDebug/WeatherLayerRegistration.h>
#include <Modules/WeatherDebug/WeatherLayerSource.h>
#include <Modules/WorldGen/WorldGenerationMessages.h>
#include <Shared/World/WorldSimNames.h>

#include <DiaCellLayers/HotkeyTable.h>
#include <DiaCondition/ConditionExpr.h>
#include <DiaDeferredStep/Testing/LogCapture.h>
#include <DiaMessageBus/Bus.h>
#include <DiaParallelExecutor/SerialExecutor.h>
#include <DiaValueSchema/ValueSchemaLoader.h>
#include <DiaValueSchema/ValueSchemaRegistry.h>
#include <DiaValueSchema/ValueSchemaService.h>
#include <DraoiHexWorldWeather/Testing/WeatherTestFixtures.h>

#include "../WorldStep/WorldStepTestRig.h"
#include "WeatherTestWorld.h"

namespace
{
using Dia::CellLayers::CellLayerRegistry;
using Dia::CellLayers::CellRegisterResult;
using Dia::Core::StringCRC;
using Dia::DeferredStep::Testing::LogCapture;
using Dia::Observation::Log::LogLevel;
using CoW::WeatherDebug::IWeatherLayerSource;
using CoW::WeatherDebug::StageLayerSource;
using CoW::WeatherDebug::WeatherCellFields;
using CoW::WeatherDebug::WeatherField;
using CoW::WeatherDebug::WeatherLayerRegistration;
using CoW::Weather::WeatherStage;
namespace WT = Draoi::HexWorld::Weather::Testing;
namespace FN = CoW::Weather::FieldName;

constexpr double kTwoPi = 6.283185307179586;
const char* kLayersSidecarPath = "Cluiche/Assets/CoW/Global/Weather/weather_layers.schema.json";

std::string ReadShippedSidecar()
{
    std::error_code ec;
    std::filesystem::path dir = std::filesystem::absolute(std::filesystem::path(__FILE__), ec).parent_path();
    while (!dir.empty())
    {
        const std::filesystem::path candidate = dir / kLayersSidecarPath;
        if (std::filesystem::is_regular_file(candidate, ec))
        {
            std::ifstream in(candidate, std::ios::binary);
            std::stringstream ss;
            ss << in.rdbuf();
            return ss.str();
        }
        const std::filesystem::path parent = dir.parent_path();
        if (parent == dir) break;
        dir = parent;
    }
    ADD_FAILURE() << "sidecar not found: " << kLayersSidecarPath;
    return std::string();
}

// The shipped sidecar published into a registry + service (the range, label and hotkey source for the layers).
struct SchemaFixture
{
    SchemaFixture()
        : service(nullptr)
    {
        const std::string text = ReadShippedSidecar();
        Dia::ValueSchema::LoadResult r = Dia::ValueSchema::ValueSchemaLoader::LoadFromText(text.c_str(), "fixture.json");
        EXPECT_TRUE(r.mOk);
        for (unsigned i = 0; i < r.mEntries.Size(); ++i)
        {
            EXPECT_EQ(Dia::ValueSchema::RegisterResult::Ok, registry.Register(r.mEntries[i]));
        }
        registry.Publish();
        service = std::make_unique<Dia::ValueSchema::ValueSchemaService>(registry);
    }
    Dia::ValueSchema::ValueSchemaRegistry registry;
    std::unique_ptr<Dia::ValueSchema::ValueSchemaService> service;
};

// A hand-built source: arrays and counts are whatever the test says.
class FakeSource : public IWeatherLayerSource
{
public:
    explicit FakeSource(uint32_t cells = 0) { SetCells(cells); }
    void SetCells(uint32_t cells)
    {
        n = cells;
        for (std::vector<float>& v : data)
        {
            v.assign(cells, 0.0f);
        }
    }
    float* Array(WeatherField f) { return data[static_cast<uint32_t>(f)].data(); }
    uint32_t CellCount() const override { return n; }
    const float* Field(WeatherField f) const override
    {
        const std::vector<float>& v = data[static_cast<uint32_t>(f)];
        return v.empty() ? nullptr : v.data();
    }
    uint64_t Version() const override { return version; }

    uint32_t n = 0;
    uint64_t version = 1;
    std::vector<float> data[CoW::WeatherDebug::kWeatherFieldCount];
};

struct Expected { const char* name; double mn; double mx; };
const Expected kLayers[10] = {
    { "moisture", 0, 1 }, { "precipitation", 0, 1 }, { "temperature", 0, 1 }, { "pressure", 0, 1 },
    { "cloud_cover", 0, 1 }, { "snow_pack", 0, 1 }, { "water_to_ground", 0, 2 }, { "climate_offset", -0.3, 0.3 },
    { "wind_east", -1, 1 }, { "wind_north", -1, 1 },
};

StringCRC LayerCrc(const char* field) { return StringCRC(CoW::World::LayerId(CoW::World::kWeather, field).c_str()); }
StringCRC SchemaCrc(const char* field) { return StringCRC(CoW::World::LayerSchemaKey(CoW::World::kWeather, field).c_str()); }

std::vector<float> ReadLayer(CellLayerRegistry& reg, const char* field, uint32_t count)
{
    std::vector<float> out(count, -777.0f);
    const Dia::CellLayers::CellLayerDesc* d = reg.Find(LayerCrc(field));
    EXPECT_NE(nullptr, d);
    if (d != nullptr) { d->read(out.data(), count); }
    return out;
}
}

// ---- Registration (AC 1, 1a, 34) ----------------------------------------------------------------------------------

TEST(WeatherLayers, AllTenLayersRegisterOkWithSchemaRangeAndLabel)
{
    SchemaFixture schema;
    CellLayerRegistry reg(schema.service.get());
    Dia::Graphics::CellGridDesc grid;
    FakeSource src(6);
    WeatherLayerRegistration layers;
    ASSERT_TRUE(layers.Register(reg, &grid, src));
    EXPECT_STREQ("", layers.FailedLayerId());
    EXPECT_EQ(10u, reg.LayerCount());
    for (const Expected& e : kLayers)
    {
        const Dia::CellLayers::CellLayerDesc* d = reg.Find(LayerCrc(e.name));
        ASSERT_NE(nullptr, d) << e.name;
        EXPECT_EQ(&grid, d->grid) << e.name;
        EXPECT_EQ(SchemaCrc(e.name), d->schemaKey) << e.name;
        const Dia::ValueSchema::ValueInfo* info = schema.service->Find(d->schemaKey);
        ASSERT_NE(nullptr, info) << e.name;
        EXPECT_TRUE(info->mHasMin) << e.name;
        EXPECT_TRUE(info->mHasMax) << e.name;
        EXPECT_DOUBLE_EQ(e.mn, info->mMin) << e.name;
        EXPECT_DOUBLE_EQ(e.mx, info->mMax) << e.name;
        EXPECT_GT(info->mLabel.Length(), 0u) << e.name;
    }
    layers.Unregister();
}

TEST(WeatherLayers, PressureAnomalyHasNoLayerAndWindSpeedDirectionStayOutOfTheRegistry)
{
    SchemaFixture schema;
    CellLayerRegistry reg(schema.service.get());
    Dia::Graphics::CellGridDesc grid;
    FakeSource src(4);
    WeatherLayerRegistration layers;
    ASSERT_TRUE(layers.Register(reg, &grid, src));
    EXPECT_EQ(nullptr, reg.Find(LayerCrc("pressure_anomaly")));
    EXPECT_EQ(nullptr, reg.Find(LayerCrc("wind_speed")));
    EXPECT_EQ(nullptr, reg.Find(LayerCrc("wind_direction")));
    // The save sidecar entries stay (the save codec validates ranges from them).
    EXPECT_NE(nullptr, schema.service->Find(SchemaCrc("wind_speed")));
    EXPECT_NE(nullptr, schema.service->Find(SchemaCrc("wind_direction")));
    EXPECT_NE(nullptr, schema.service->Find(SchemaCrc("pressure_anomaly")));
    layers.Unregister();
}

TEST(WeatherLayers, DuplicateLogsErrorRollsBackAndReportsTheLayer)
{
    SchemaFixture schema;
    CellLayerRegistry reg(schema.service.get());
    Dia::Graphics::CellGridDesc grid;
    FakeSource src(4);
    // Someone else already owns weather.pressure.
    Dia::CellLayers::CellLayerDesc other;
    other.id = LayerCrc("pressure");
    other.grid = &grid;
    ASSERT_EQ(CellRegisterResult::Ok, reg.Register(other));

    LogCapture log("WTH");
    WeatherLayerRegistration layers;
    EXPECT_FALSE(layers.Register(reg, &grid, src));
    EXPECT_STREQ("weather.pressure", layers.FailedLayerId());
    EXPECT_EQ(CellRegisterResult::Duplicate, layers.FailedResult());
    EXPECT_GE(log.Count(LogLevel::kError, "weather.pressure"), 1u);
    EXPECT_FALSE(layers.IsRegistered());
    EXPECT_EQ(1u, reg.LayerCount());   // only the foreign layer is left: the partial registration was rolled back
    EXPECT_NE(nullptr, reg.Find(LayerCrc("pressure")));
}

TEST(WeatherLayers, CapacityReachedLogsErrorAndNamesTheLayer)
{
    SchemaFixture schema;
    CellLayerRegistry reg(schema.service.get());
    Dia::Graphics::CellGridDesc grid;
    FakeSource src(4);
    // Leave room for exactly four of the ten.
    for (uint32_t i = 0; i < CellLayerRegistry::kMaxLayers - 4; ++i)
    {
        Dia::CellLayers::CellLayerDesc filler;
        char id[32];
        snprintf(id, sizeof(id), "filler.%u", i);
        filler.id = StringCRC(id);
        filler.grid = &grid;
        ASSERT_EQ(CellRegisterResult::Ok, reg.Register(filler));
    }
    LogCapture log("WTH");
    WeatherLayerRegistration layers;
    EXPECT_FALSE(layers.Register(reg, &grid, src));
    EXPECT_EQ(CellRegisterResult::CapacityReached, layers.FailedResult());
    EXPECT_STREQ("weather.cloud_cover", layers.FailedLayerId());   // the fifth in registration order
    EXPECT_GE(log.Count(LogLevel::kError, "weather.cloud_cover"), 1u);
    EXPECT_EQ(CellLayerRegistry::kMaxLayers - 4, reg.LayerCount());
}

TEST(WeatherLayers, NullGridIsRefusedWithoutRegistering)
{
    SchemaFixture schema;
    CellLayerRegistry reg(schema.service.get());
    FakeSource src(4);
    WeatherLayerRegistration layers;
    LogCapture log("WTH");
    EXPECT_FALSE(layers.Register(reg, nullptr, src));
    EXPECT_EQ(0u, reg.LayerCount());
    EXPECT_GE(log.Count(LogLevel::kError), 1u);
}

// ---- Reads and versions (AC 2, 3) ----------------------------------------------------------------------------------

TEST(WeatherLayers, ReadReturnsExactlyTheCommittedArrayForEveryLayer)
{
    SchemaFixture schema;
    CellLayerRegistry reg(schema.service.get());
    Dia::Graphics::CellGridDesc grid;
    FakeSource src(9);
    for (uint32_t f = 0; f < CoW::WeatherDebug::kWeatherFieldCount; ++f)
    {
        float* a = src.Array(static_cast<WeatherField>(f));
        for (uint32_t c = 0; c < 9; ++c) { a[c] = static_cast<float>(f) * 0.1f + static_cast<float>(c) * 0.01f; }
    }
    WeatherLayerRegistration layers;
    ASSERT_TRUE(layers.Register(reg, &grid, src));
    for (uint32_t i = 0; i < WeatherLayerRegistration::kLayerCount; ++i)
    {
        const char* name = WeatherLayerRegistration::LayerName(i);
        const std::vector<float> got = ReadLayer(reg, name, 9);
        const float* want = src.Field(WeatherLayerRegistration::LayerField(i));
        for (uint32_t c = 0; c < 9; ++c) { EXPECT_EQ(want[c], got[c]) << name << " cell " << c; }
    }
    layers.Unregister();
}

TEST(WeatherLayers, VersionIsTheSourceVersionForEveryLayer)
{
    SchemaFixture schema;
    CellLayerRegistry reg(schema.service.get());
    Dia::Graphics::CellGridDesc grid;
    FakeSource src(3);
    WeatherLayerRegistration layers;
    ASSERT_TRUE(layers.Register(reg, &grid, src));
    for (const Expected& e : kLayers)
    {
        const Dia::CellLayers::CellLayerDesc* d = reg.Find(LayerCrc(e.name));
        ASSERT_NE(nullptr, d);
        EXPECT_EQ(1u, d->version());
        EXPECT_EQ(1u, d->version());
    }
    src.version = 42;
    for (const Expected& e : kLayers) { EXPECT_EQ(42u, reg.Find(LayerCrc(e.name))->version()) << e.name; }
    layers.Unregister();
}

TEST(WeatherLayers, CountMismatchWritesZerosAndLogsOnce)
{
    SchemaFixture schema;
    CellLayerRegistry reg(schema.service.get());
    Dia::Graphics::CellGridDesc grid;
    FakeSource src(5);
    for (uint32_t c = 0; c < 5; ++c) { src.Array(WeatherField::Moisture)[c] = 0.5f; src.Array(WeatherField::Pressure)[c] = 0.7f; }
    WeatherLayerRegistration layers;
    ASSERT_TRUE(layers.Register(reg, &grid, src));
    LogCapture log("WTH");
    const std::vector<float> a = ReadLayer(reg, "moisture", 8);   // 8 != 5
    const std::vector<float> b = ReadLayer(reg, "moisture", 8);
    const std::vector<float> c = ReadLayer(reg, "pressure", 3);   // another layer, another wrong count
    for (float v : a) { EXPECT_EQ(0.0f, v); }
    for (float v : b) { EXPECT_EQ(0.0f, v); }
    for (float v : c) { EXPECT_EQ(0.0f, v); }
    EXPECT_EQ(1u, log.Count(LogLevel::kWarning));   // once, not per read and not per layer
    // A matching read afterwards still works and logs nothing more.
    const std::vector<float> ok = ReadLayer(reg, "moisture", 5);
    for (float v : ok) { EXPECT_EQ(0.5f, v); }
    EXPECT_EQ(1u, log.Count(LogLevel::kWarning));
    layers.Unregister();
}

TEST(WeatherLayers, ZeroCellsBeforeReadyReadsZerosSilently)
{
    SchemaFixture schema;
    CellLayerRegistry reg(schema.service.get());
    Dia::Graphics::CellGridDesc grid;
    FakeSource src(0);
    WeatherLayerRegistration layers;
    ASSERT_TRUE(layers.Register(reg, &grid, src));
    LogCapture log("WTH");
    EXPECT_EQ(0u, layers.ActiveCellCount());
    const std::vector<float> got = ReadLayer(reg, "temperature", 6);
    for (float v : got) { EXPECT_EQ(0.0f, v); }
    EXPECT_EQ(0u, log.Total());
    layers.Unregister();
}

TEST(WeatherLayers, ReRegisteringNeverDuplicates)
{
    SchemaFixture schema;
    CellLayerRegistry reg(schema.service.get());
    Dia::Graphics::CellGridDesc grid;
    FakeSource src(2);
    WeatherLayerRegistration layers;
    ASSERT_TRUE(layers.Register(reg, &grid, src));
    ASSERT_TRUE(layers.Register(reg, &grid, src));   // re-entry without an Unregister
    EXPECT_EQ(10u, reg.LayerCount());
    layers.Unregister();
    EXPECT_EQ(0u, reg.LayerCount());
    EXPECT_FALSE(layers.IsRegistered());
    layers.Unregister();   // idempotent
    ASSERT_TRUE(layers.Register(reg, &grid, src));
    EXPECT_EQ(10u, reg.LayerCount());
    EXPECT_EQ(0u, reg.RejectedRegistrations());
    layers.Unregister();
}

TEST(WeatherLayers, HotkeysAreMRKCPTAndNothingElseAndNoClash)
{
    SchemaFixture schema;
    CellLayerRegistry reg(schema.service.get());
    Dia::Graphics::CellGridDesc grid;
    FakeSource src(2);
    WeatherLayerRegistration layers;
    ASSERT_TRUE(layers.Register(reg, &grid, src));
    LogCapture log("CEL");
    Dia::CellLayers::HotkeyTable table(reg, schema.service.get());
    EXPECT_EQ(6u, table.Rebuild(&grid));
    EXPECT_EQ(0u, table.ClashCount());
    EXPECT_EQ(0u, log.Total());
    struct Key { char key; const char* field; };
    const Key keys[6] = { { 'm', "moisture" }, { 'r', "precipitation" }, { 'k', "snow_pack" },
                          { 'c', "cloud_cover" }, { 'p', "pressure" }, { 't', "temperature" } };
    for (const Key& k : keys)
    {
        const Dia::CellLayers::CellLayerDesc* d = table.Lookup(k.key);
        ASSERT_NE(nullptr, d) << k.key;
        EXPECT_EQ(LayerCrc(k.field), d->id) << k.key;
    }
    EXPECT_EQ(0, table.HotkeyOf(LayerCrc("water_to_ground")));
    EXPECT_EQ(0, table.HotkeyOf(LayerCrc("climate_offset")));
    EXPECT_EQ(0, table.HotkeyOf(LayerCrc("wind_east")));
    EXPECT_EQ(0, table.HotkeyOf(LayerCrc("wind_north")));
    EXPECT_EQ(nullptr, table.Lookup('g'));
    layers.Unregister();
}

// ---- Over the real stage: wind components (AC 32, 33), version, climate_offset (AC 1a) -----------------------------

namespace
{
class FakeWorldSource : public CoW::Weather::IWeatherWorldSource
{
public:
    bool GetWorld(CoW::WorldStep::WorldView& view, Draoi::HexWorld::Weather::WeatherTerrain& terrain) override
    {
        WT::HexTerrainOptions o;
        o.waterColumns = 2;
        o.latitudeRamp = true;
        WeatherTestWorld::CopyTerrain(WT::MakeHexTerrain(8, 6, o), terrain);
        view.present = true;
        view.width = 8;
        view.height = 6;
        return true;
    }
};

struct FakeHold : public CoW::WorldStep::IGenerationHold
{
    void Hold() override {}
    void Release() override {}
};

class WeatherLayersStageTest : public ::testing::Test
{
protected:
    WeatherLayersStageTest() : source(stage) {}
    void SetUp() override
    {
        stage.SetWorldSource(&world);
        stage.SetRegistry(&WT::TestRegistry());
        stage.SetParameters(WT::MakeTestParams());
        stage.SetSpinupWeeks(4);
        stage.SetGenerationHold(&hold);
        stage.SetLaunchMode(WeatherStage::LaunchMode::kManual);
        stage.Start();
    }
    void TearDown() override { stage.Stop(); }
    void SpinUp(uint32_t revision)
    {
        stage.OnWorldComplete(revision);
        while (stage.RunNextJob()) {}
        stage.Update();
    }
    void Step(uint64_t day)
    {
        stage.Capture(static_cast<Dia::DeferredStep::StepKey>(day));
        stage.Run(exec);
        stage.Commit();
    }

    FakeWorldSource world;
    FakeHold hold;
    WeatherStage stage;
    StageLayerSource source;
    Dia::ParallelExecutor::SerialExecutor exec;
};
}

TEST_F(WeatherLayersStageTest, ZeroCellsBeforeTheFirstWorldIsReady)
{
    EXPECT_EQ(0u, source.CellCount());
    EXPECT_EQ(nullptr, source.Field(WeatherField::Moisture));
    EXPECT_EQ(nullptr, source.Field(WeatherField::WindEast));
    SpinUp(1);
    EXPECT_EQ(48u, source.CellCount());
}

TEST_F(WeatherLayersStageTest, FieldsAreTheCommittedArrays)
{
    SpinUp(1);
    Step(0);
    Step(7);
    const CoW::Weather::WeatherSnapshot snap = stage.GetSnapshot();
    ASSERT_NE(nullptr, snap.fields);
    ASSERT_EQ(48u, source.CellCount());
    const Draoi::HexWorld::Weather::WeatherFields& f = *snap.fields;
    for (uint32_t c = 0; c < 48; ++c)
    {
        EXPECT_EQ(f.moisture[c], source.Field(WeatherField::Moisture)[c]);
        EXPECT_EQ(f.pressure[c], source.Field(WeatherField::Pressure)[c]);
        EXPECT_EQ(f.temperature[c], source.Field(WeatherField::Temperature)[c]);
        EXPECT_EQ(f.precipitation[c], source.Field(WeatherField::Precipitation)[c]);
        EXPECT_EQ(f.snowPack[c], source.Field(WeatherField::SnowPack)[c]);
        EXPECT_EQ(f.cloudCover[c], source.Field(WeatherField::CloudCover)[c]);
        EXPECT_EQ(f.waterToGround[c], source.Field(WeatherField::WaterToGround)[c]);
        EXPECT_EQ(f.windDirection[c], source.Field(WeatherField::WindDirection)[c]);
        EXPECT_EQ(f.windSpeed[c], source.Field(WeatherField::WindSpeed)[c]);
        EXPECT_EQ(f.pressureAnomaly[c], source.Field(WeatherField::PressureAnomaly)[c]);
    }
}

TEST_F(WeatherLayersStageTest, ClimateOffsetIsAllZeroWithNoCycle)
{
    SpinUp(1);
    Step(0);
    ASSERT_EQ(48u, source.CellCount());
    for (uint32_t c = 0; c < 48; ++c) { EXPECT_EQ(0.0f, source.Field(WeatherField::ClimateOffset)[c]); }
}

TEST_F(WeatherLayersStageTest, VersionChangesOnCommitAndNotOtherwise)
{
    SpinUp(1);
    const uint64_t v0 = source.Version();
    EXPECT_EQ(v0, source.Version());
    stage.Capture(static_cast<Dia::DeferredStep::StepKey>(0));
    EXPECT_EQ(v0, source.Version());   // Capture does not change it
    stage.Run(exec);
    EXPECT_EQ(v0, source.Version());   // nor does Run
    stage.Commit();
    const uint64_t v1 = source.Version();
    EXPECT_NE(v0, v1);                  // Commit does
    EXPECT_EQ(v1, source.Version());
    Step(7);
    EXPECT_NE(v1, source.Version());
}

TEST_F(WeatherLayersStageTest, WindComponentsMatchSpeedAndDirectionForEveryCell)   // AC 32
{
    SpinUp(1);
    for (uint64_t d = 0; d < 5; ++d) { Step(d * 7); }
    const CoW::Weather::WeatherSnapshot snap = stage.GetSnapshot();
    ASSERT_NE(nullptr, snap.fields);
    ASSERT_EQ(48u, source.CellCount());
    for (uint32_t c = 0; c < 48; ++c)
    {
        const float east = source.Field(WeatherField::WindEast)[c];
        const float north = source.Field(WeatherField::WindNorth)[c];
        const float speed = snap.fields->windSpeed[c];
        const float dir = snap.fields->windDirection[c];
        EXPECT_NEAR(speed, std::hypot(east, north), 1e-5f) << c;
        if (speed > 1e-4f)
        {
            double a = std::atan2(static_cast<double>(north), static_cast<double>(east));
            if (a < 0.0) { a += kTwoPi; }
            double diff = std::fabs(a - static_cast<double>(dir));
            diff = (std::min)(diff, kTwoPi - diff);   // modulo 2 pi
            EXPECT_LT(diff, 1e-4) << c;
        }
    }
}

TEST_F(WeatherLayersStageTest, WindOverrideOfNinetyDegreesReadsNorthOnly)   // AC 33
{
    SpinUp(1);
    Step(0);
    const uint32_t cell = 20;
    Draoi::HexWorld::Weather::WeatherForcing f;
    f.kind = Draoi::HexWorld::Weather::ForcingKind::WindOverride;
    f.cell = cell;
    f.value = 1.5707963f;   // pi/2: counter-clockwise on screen, so north
    f.value2 = 0.5f;
    f.weeksRemaining = 0;   // until cleared
    ASSERT_TRUE(stage.QueueForcing(f));
    Step(7);
    const CoW::Weather::WeatherSnapshot snap = stage.GetSnapshot();
    ASSERT_NE(nullptr, snap.fields);
    EXPECT_NEAR(1.5707963f, snap.fields->windDirection[cell], 1e-5f);
    EXPECT_NEAR(0.5f, snap.fields->windSpeed[cell], 1e-5f);
    EXPECT_NEAR(0.0f, source.Field(WeatherField::WindEast)[cell], 1e-5f);
    EXPECT_NEAR(0.5f, source.Field(WeatherField::WindNorth)[cell], 1e-5f);
}

TEST_F(WeatherLayersStageTest, ReadsForbiddenFlagIsTrueOnlyWhileTheStepRuns)
{
    SpinUp(1);
    const bool* flag = stage.StepRunningFlag();
    ASSERT_NE(nullptr, flag);
    EXPECT_FALSE(*flag);
    Step(0);
    EXPECT_FALSE(*flag);
}

TEST_F(WeatherLayersStageTest, LayersOverTheRealStageReadTheCommittedArraysAndFollowCommits)
{
    SchemaFixture schema;
    CellLayerRegistry reg(schema.service.get());
    Dia::Graphics::CellGridDesc grid;
    WeatherLayerRegistration layers;
    ASSERT_TRUE(layers.Register(reg, &grid, source));
    EXPECT_EQ(0u, layers.ActiveCellCount());   // before the first world is ready
    SpinUp(1);
    Step(0);
    EXPECT_EQ(48u, layers.ActiveCellCount());
    const uint64_t v = reg.Find(LayerCrc("moisture"))->version();
    const std::vector<float> m = ReadLayer(reg, "moisture", 48);
    const CoW::Weather::WeatherSnapshot snap = stage.GetSnapshot();
    for (uint32_t c = 0; c < 48; ++c) { EXPECT_EQ(snap.fields->moisture[c], m[c]); }
    Step(7);
    EXPECT_NE(v, reg.Find(LayerCrc("moisture"))->version());
    layers.Unregister();
}

// ---- WorldCellFields slot 'weather' ---------------------------------------------------------------------------------

TEST(WeatherCellFieldsTest, EachFieldReadsTheCommittedValueByCellIndex)
{
    FakeSource src(7);
    for (uint32_t f = 0; f < CoW::WeatherDebug::kWeatherFieldCount; ++f)
    {
        float* a = src.Array(static_cast<WeatherField>(f));
        for (uint32_t c = 0; c < 7; ++c) { a[c] = static_cast<float>(f) + static_cast<float>(c) * 0.125f; }
    }
    WeatherCellFields binder(src);
    Draoi::HexWorld::WorldCellFields fields;
    binder.Register(fields);
    const StringCRC slot = WeatherCellFields::Slot();
    EXPECT_EQ(StringCRC("weather"), slot);
    const struct { const char* name; WeatherField field; } all[11] = {
        { FN::kMoisture, WeatherField::Moisture }, { FN::kPressure, WeatherField::Pressure },
        { FN::kTemperature, WeatherField::Temperature }, { FN::kPrecipitation, WeatherField::Precipitation },
        { FN::kSnowPack, WeatherField::SnowPack }, { FN::kCloudCover, WeatherField::CloudCover },
        { FN::kWaterToGround, WeatherField::WaterToGround }, { FN::kWindDirection, WeatherField::WindDirection },
        { FN::kWindSpeed, WeatherField::WindSpeed }, { FN::kPressureAnomaly, WeatherField::PressureAnomaly },
        { FN::kClimateOffset, WeatherField::ClimateOffset } };
    for (const auto& e : all)
    {
        EXPECT_TRUE(fields.Has(slot, StringCRC(e.name))) << e.name;
        for (uint32_t c = 0; c < 7; ++c)
        {
            fields.SetCell(c);
            EXPECT_EQ(src.Field(e.field)[c], fields.GetFloat(slot, StringCRC(e.name))) << e.name << " cell " << c;
        }
    }
    // The wind components are layers, not WorldCellFields fields.
    EXPECT_FALSE(fields.Has(slot, StringCRC(FN::kWindEast)));
    EXPECT_FALSE(fields.Has(slot, StringCRC(FN::kWindNorth)));
    // A cell past the active count reads 0.
    fields.SetCell(99);
    EXPECT_EQ(0.0f, fields.GetFloat(slot, StringCRC(FN::kMoisture)));
}

TEST(WeatherCellFieldsTest, ConditionExprOnTemperatureMatchesAHandCount)
{
    FakeSource src(10);
    const float temps[10] = { 0.1f, 0.5f, 0.29f, 0.3f, 0.9f, 0.0f, 0.31f, 0.2f, 0.7f, 0.299f };
    for (uint32_t c = 0; c < 10; ++c) { src.Array(WeatherField::Temperature)[c] = temps[c]; }
    WeatherCellFields binder(src);
    Draoi::HexWorld::WorldCellFields fields;
    binder.Register(fields);

    Json::Value root;
    Json::Reader reader;
    ASSERT_TRUE(reader.parse(R"({"op":"<","slot":"weather","field":"temperature","value":0.3})", root));
    Dia::Core::Containers::DynamicArrayC<const char*, 32> errors;
    Dia::Condition::ConditionExpr expr = Dia::Condition::ConditionExpr::LoadFromJson(root, errors);
    ASSERT_TRUE(expr.IsValid());
    EXPECT_TRUE(expr.Validate(fields, errors));
    std::vector<uint32_t> hits;
    for (uint32_t c = 0; c < 10; ++c)
    {
        fields.SetCell(c);
        if (expr.Evaluate(fields)) { hits.push_back(c); }
    }
    // Hand count: 0.1, 0.29, 0.0, 0.2, 0.299 are below 0.3 (0.3 itself is not).
    const std::vector<uint32_t> want = { 0, 2, 5, 7, 9 };
    EXPECT_EQ(want, hits);
}

TEST(WeatherCellFieldsTest, ValidateAcceptsWeatherNamesAndRejectsUnknownOnes)
{
    FakeSource src(2);
    WeatherCellFields binder(src);
    Draoi::HexWorld::WorldCellFields fields;
    binder.Register(fields);
    auto load = [](const char* json) {
        Json::Value root;
        Json::Reader reader;
        EXPECT_TRUE(reader.parse(json, root));
        Dia::Core::Containers::DynamicArrayC<const char*, 32> errors;
        return Dia::Condition::ConditionExpr::LoadFromJson(root, errors);
    };
    for (uint32_t i = 0; i < WeatherCellFields::kFieldCount; ++i)
    {
        const std::string json = std::string(R"({"op":">=","slot":"weather","field":")") + WeatherCellFields::FieldNameAt(i) + R"(","value":0})";
        Dia::Condition::ConditionExpr ok = load(json.c_str());
        Dia::Core::Containers::DynamicArrayC<const char*, 32> errors;
        EXPECT_TRUE(ok.Validate(fields, errors)) << WeatherCellFields::FieldNameAt(i);
    }
    Dia::Condition::ConditionExpr bad = load(R"({"op":"<","slot":"weather","field":"nonexistent","value":0.3})");
    Dia::Core::Containers::DynamicArrayC<const char*, 32> errors;
    EXPECT_FALSE(bad.Validate(fields, errors));
    ASSERT_EQ(1u, errors.Size());
    EXPECT_NE(nullptr, std::strstr(errors[0u], "weather.nonexistent"));
}

TEST(WeatherCellFieldsTest, ReadsForbiddenFlagFalseAllowsReads)
{
    FakeSource src(3);
    src.Array(WeatherField::Moisture)[1] = 0.4f;
    WeatherCellFields binder(src);
    Draoi::HexWorld::WorldCellFields fields;
    binder.Register(fields);
    bool forbidden = false;
    fields.SetReadsForbiddenFlag(&forbidden);
    fields.SetCell(1);
    EXPECT_EQ(0.4f, fields.GetFloat(WeatherCellFields::Slot(), StringCRC(FN::kMoisture)));
    // Has is registration metadata: allowed even while reads are forbidden.
    forbidden = true;
    EXPECT_TRUE(fields.Has(WeatherCellFields::Slot(), StringCRC(FN::kMoisture)));
}

#ifdef _DEBUG
// The assert fires in Debug builds only (WorldCellFields::CheckReadsAllowed), so this death test is Debug-only.
TEST(WeatherCellFieldsTest, ReadingWhileTheStepRunsAssertsInDebug)
{
    FakeSource src(3);
    WeatherCellFields binder(src);
    Draoi::HexWorld::WorldCellFields fields;
    binder.Register(fields);
    bool forbidden = true;
    fields.SetReadsForbiddenFlag(&forbidden);
    EXPECT_DEATH(fields.GetFloat(WeatherCellFields::Slot(), StringCRC(FN::kMoisture)), "");
}
#endif

// ---- Module wiring: register after WorldGenerationComplete, unregister in DoStop, re-entry --------------------------

namespace
{
class WeatherLayersProbe : public CoW::WeatherModule
{
public:
    explicit WeatherLayersProbe(const StringCRC& id) : CoW::WeatherModule(id) {}
    Dia::ApplicationFlow::StartResult CallStart() { return DoStart(); }
    Dia::ApplicationFlow::StopResult CallStop() { return DoStop(); }
    void CallUpdate() { Dia::SimTime::SimTimeContext ctx{ Dia::Core::TimeAbsolute::Zero(), Dia::Core::TimeRelative::Zero(), 0, 1.0f, false }; DoUpdate(ctx); }
};

struct ModuleLayersRig
{
    ModuleLayersRig()
        : harness(WsTest::Config("weather", 7, true))
        , module(StringCRC("WeatherModule"))
        , registry(schema.service.get())
    {
        bus.Initialize();
        bus.RegisterType<CoW::WorldGenerationComplete, 4>();
        bus.RegisterType<CoW::WorldGenerationFailed, 4>();
        bus.RegisterType<CoW::WeatherUpdated, 4>();
        CoW::WeatherModule::TestHosts hosts;
        hosts.worldStep = &harness.module;
        hosts.bus = &bus;
        hosts.worldSource = &world;
        hosts.generationHold = &hold;
        hosts.layerRegistry = &registry;
        hosts.layerGrid = &grid;
        module.UseTestHosts(hosts);
        module.GetStage().SetRegistry(&WT::TestRegistry());
        module.GetStage().SetParameters(WT::MakeTestParams());
        module.GetStage().SetSpinupWeeks(4);
        module.GetStage().SetLaunchMode(WeatherStage::LaunchMode::kSynchronous);
    }
    void Announce(uint32_t revision)
    {
        CoW::WorldGenerationComplete msg;
        msg.worldRevision = revision;
        ASSERT_TRUE(bus.Broadcast(msg));
        bus.Update();
        module.GetStage().Update();
    }
    SchemaFixture schema;
    WsTest::Harness harness;
    WeatherLayersProbe module;
    CellLayerRegistry registry;
    Dia::Graphics::CellGridDesc grid;
    Dia::MessageBus::Bus bus;
    FakeWorldSource world;
    FakeHold hold;
};
}

TEST(WeatherLayersModule, RegistersAfterTheFirstWorldAndUnregistersInDoStop)   // AC 3, AC 34
{
    ModuleLayersRig rig;
    ASSERT_EQ(Dia::ApplicationFlow::StartResult::kReady, rig.module.CallStart());
    // Before the first world: nothing registered, the slot is empty.
    EXPECT_EQ(0u, rig.registry.LayerCount());
    EXPECT_FALSE(rig.module.GetCellFields().Has(WeatherCellFields::Slot(), StringCRC(FN::kMoisture)));

    rig.Announce(5);
    EXPECT_EQ(10u, rig.registry.LayerCount());
    EXPECT_TRUE(rig.module.GetCellFields().Has(WeatherCellFields::Slot(), StringCRC(FN::kMoisture)));
    EXPECT_NE(nullptr, rig.registry.Find(LayerCrc("wind_east")));
    EXPECT_NE(nullptr, rig.registry.Find(LayerCrc("wind_north")));
    EXPECT_EQ(Dia::Observation::Health::HealthStatus::kOK, rig.module.GetStage().GetHealth().status);

    rig.module.CallStop();
    EXPECT_EQ(0u, rig.registry.LayerCount());
    EXPECT_FALSE(rig.module.GetCellFields().Has(WeatherCellFields::Slot(), StringCRC(FN::kMoisture)));
}

TEST(WeatherLayersModule, ReEntryRegistersAgainWithoutDuplicates)
{
    ModuleLayersRig rig;
    ASSERT_EQ(Dia::ApplicationFlow::StartResult::kReady, rig.module.CallStart());
    rig.Announce(5);
    rig.Announce(6);   // a second world while still started: unregister + register, never 20
    EXPECT_EQ(10u, rig.registry.LayerCount());
    rig.module.CallStop();
    EXPECT_EQ(0u, rig.registry.LayerCount());
    ASSERT_EQ(Dia::ApplicationFlow::StartResult::kReady, rig.module.CallStart());
    rig.Announce(7);
    EXPECT_EQ(10u, rig.registry.LayerCount());
    EXPECT_EQ(0u, rig.registry.RejectedRegistrations());
    rig.module.CallStop();
}

TEST(WeatherLayersModule, ADuplicateLayerLogsErrorAndSetsDegradedNamingTheLayer)
{
    ModuleLayersRig rig;
    Dia::CellLayers::CellLayerDesc other;
    other.id = LayerCrc("snow_pack");
    other.grid = &rig.grid;
    ASSERT_EQ(CellRegisterResult::Ok, rig.registry.Register(other));
    ASSERT_EQ(Dia::ApplicationFlow::StartResult::kReady, rig.module.CallStart());
    LogCapture log("WTH");
    rig.Announce(5);
    EXPECT_GE(log.Count(LogLevel::kError, "weather.snow_pack"), 1u);
    const Dia::Observation::Health::Health h = rig.module.GetStage().GetHealth();
    EXPECT_EQ(Dia::Observation::Health::HealthStatus::kDegraded, h.status);
    EXPECT_EQ(StringCRC("weather.snow_pack"), h.reason);
    rig.module.CallStop();
}
