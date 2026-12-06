// Weather testbed layer ids, terrain view and the weather-trace guard (Feature 2, plan task 2).
#include <gtest/gtest.h>

#include <Shared/Weather/WeatherTestbed/WeatherLayerIds.h>
#include <Shared/Weather/WeatherTestbed/WeatherTestbedTrace.h>

#include <DraoiHexWorld/Testing/BiomeTestRegistry.h>
#include <DraoiHexWorldSimRunner/CheckGuards.h>
#include <DraoiHexWorldSimRunner/Testing/ScriptedTrace.h>

#include <set>
#include <string>

using namespace CoW::WeatherTestbed;
namespace SR = Draoi::HexWorld::SimRunner;

namespace
{
const char* const kExpected[kWeatherLayerCount] = {
    "weather.moisture", "weather.temperature", "weather.pressure", "weather.wind_direction", "weather.wind_speed",
    "weather.precipitation", "weather.cloud_cover", "weather.water_to_ground", "weather.snow_pack",
    "weather.pressure_anomaly"};

// Stub weather check: records that it was reached.
class ProbeCheck final : public WeatherCheck
{
public:
    Dia::Core::StringCRC Id() const override { return Dia::Core::StringCRC("probe.weather"); }
    uint8_t              Test() const override { return 1; }
    SR::CheckKind        Kind() const override { return SR::CheckKind::Hard; }
    SR::CheckRequirements Requirements() const override { return {}; }
protected:
    SR::CheckResult EvaluateWeather(const IWeatherTrace&, const IWeatherTrace*, const SR::CheckInputs&) const override
    {
        mReached = true;
        SR::CheckResult r;
        r.id = Id();
        r.state = SR::CheckState::Pass;
        r.detail.SetText("reached");
        return r;
    }
public:
    mutable bool mReached = false;
};
}  // namespace

TEST(WeatherTestbedLayers, IdTableCoversAllTenLayersWithNoDuplicates)
{
    EXPECT_EQ(kWeatherLayerCount, 10u);
    std::set<uint32_t> ids;
    for (uint32_t i = 0; i < kWeatherLayerCount; ++i)
    {
        const WeatherLayer layer = static_cast<WeatherLayer>(i);
        EXPECT_STREQ(NameOf(layer), kExpected[i]) << "layer " << i;
        EXPECT_EQ(IdOf(layer), SR::LayerId(kExpected[i])) << "layer " << i;
        ids.insert(IdOf(layer).Value());
    }
    EXPECT_EQ(ids.size(), size_t(kWeatherLayerCount));
}

TEST(WeatherTestbedLayers, EveryLayerNameIsAKeyInTheShippedLayerSchema)
{
    namespace T = Draoi::HexWorld::Testing;
    const std::string schema = T::Detail::ReadFileText(
        T::Detail::FindUpwards("Cluiche/Assets/CoW/Global/Weather/weather_layers.schema.json", false));
    ASSERT_FALSE(schema.empty());
    const std::string prefix = "weather.";
    for (uint32_t i = 0; i < kWeatherLayerCount; ++i)
    {
        const std::string name = NameOf(static_cast<WeatherLayer>(i));
        ASSERT_EQ(name.compare(0, prefix.size(), prefix), 0) << name;
        const std::string key = "\"key\": \"" + name.substr(prefix.size()) + "\"";
        EXPECT_NE(schema.find(key), std::string::npos) << name << " has no schema entry";
    }
}

namespace
{
class FakeTrace final : public IWeatherTrace
{
public:
    explicit FakeTrace(uint32_t w, uint32_t h) : mView(mTerrain)
    {
        mTerrain.width = w;
        mTerrain.height = h;
    }
    uint32_t WeekCount() const override { return 0; }
    bool  Has(SR::LayerId, uint32_t) const override { return false; }
    float Cell(SR::LayerId, uint32_t, uint32_t) const override { return 0.0f; }
    const char* LayerName(SR::LayerId) const override { return "?"; }
    const SR::IWorldView& World() const override { return mView; }
    const SR::IRegionMap& Regions() const override { return mRegions; }
    const Draoi::HexWorld::Weather::WeatherTerrain&    Terrain() const override { return mTerrain; }
    const Draoi::HexWorld::Weather::WeatherParameters& Parameters() const override { return mParams; }
    const WeatherSetupInfo& Setup() const override { return mSetup; }
private:
    struct OneRegion final : SR::IRegionMap
    {
        uint32_t RegionCount() const override { return 1; }
        uint32_t RegionOf(uint32_t) const override { return 0; }
    };
    Draoi::HexWorld::Weather::WeatherTerrain    mTerrain;
    Draoi::HexWorld::Weather::WeatherParameters mParams;
    WeatherSetupInfo                            mSetup;
    WeatherTerrainView                          mView;
    OneRegion                                   mRegions;
};
}  // namespace

TEST(WeatherTestbedLayers, TerrainViewCellCountIsWidthTimesHeight)
{
    Draoi::HexWorld::Weather::WeatherTerrain t;
    t.width = 7;
    t.height = 3;
    EXPECT_EQ(WeatherTerrainView(t).CellCount(), 21u);
    t.width = 0;
    EXPECT_EQ(WeatherTerrainView(t).CellCount(), 0u);
}

TEST(WeatherTestbedLayers, WeatherTraceReportsWeatherKindAndItsWorldHasTheTerrainCells)
{
    FakeTrace trace(5, 4);
    EXPECT_EQ(trace.SimKind(), WeatherSimKind());
    EXPECT_EQ(trace.World().CellCount(), 20u);
}

TEST(WeatherTestbedLayers, WeatherCheckBaseEvaluatesAWeatherTrace)
{
    FakeTrace trace(2, 2);
    const SR::WorldInfo world;
    ProbeCheck check;
    const SR::CheckResult r = SR::EvaluateWithGuards(check, SR::CheckInputs{trace, nullptr, world});
    EXPECT_TRUE(check.mReached);
    EXPECT_EQ(r.state, SR::CheckState::Pass);
}

TEST(WeatherTestbedLayers, WeatherCheckBaseRejectsANonWeatherPrimary)
{
    SR::Testing::ScriptedTrace other(2, 2);
    const SR::WorldInfo world;
    ProbeCheck check;
    const SR::CheckResult r = SR::EvaluateWithGuards(check, SR::CheckInputs{other, nullptr, world});
    EXPECT_FALSE(check.mReached);
    EXPECT_EQ(r.state, SR::CheckState::InvalidWorld);
    EXPECT_NE(std::string(r.detail.AsCStr()).find("not a weather trace"), std::string::npos);
    EXPECT_EQ(r.id, check.Id());
}

TEST(WeatherTestbedLayers, WeatherCheckBaseRejectsANonWeatherComparison)
{
    FakeTrace primary(2, 2);
    SR::Testing::ScriptedTrace other(2, 2);
    const SR::WorldInfo world;
    ProbeCheck check;
    const SR::CheckResult r = SR::EvaluateWithGuards(check, SR::CheckInputs{primary, &other, world});
    EXPECT_FALSE(check.mReached);
    EXPECT_EQ(r.state, SR::CheckState::InvalidWorld);
    EXPECT_NE(std::string(r.detail.AsCStr()).find("comparison"), std::string::npos);
}
