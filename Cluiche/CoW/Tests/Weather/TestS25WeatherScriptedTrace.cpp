// Weather testbed WeatherScriptedTrace tests (Feature 2): the scripted weather trace used by the check tests.
#include <gtest/gtest.h>

#include <Shared/Weather/WeatherTestbed/Testing/WeatherScriptedTrace.h>

#include <cstring>

using namespace CoW::WeatherTestbed;
using namespace CoW::WeatherTestbed::Testing;
using Draoi::HexWorld::WaterSource;

namespace
{
class ProbeCheck final : public WeatherCheck
{
public:
    Dia::Core::StringCRC Id() const override { return Dia::Core::StringCRC("probe"); }
    uint8_t Test() const override { return 1; }
    Draoi::HexWorld::SimRunner::CheckKind Kind() const override { return Draoi::HexWorld::SimRunner::CheckKind::Hard; }
    Draoi::HexWorld::SimRunner::CheckRequirements Requirements() const override { return {}; }
protected:
    Draoi::HexWorld::SimRunner::CheckResult EvaluateWeather(
        const IWeatherTrace&, const IWeatherTrace*, const Draoi::HexWorld::SimRunner::CheckInputs&) const override
    {
        Draoi::HexWorld::SimRunner::CheckResult r;
        r.state = Draoi::HexWorld::SimRunner::CheckState::Pass;
        return r;
    }
};
}  // namespace

TEST(WeatherScriptedTrace, ValuesSetAreReadBack)
{
    WeatherScriptedTrace t(MakeFlatTerrain(4, 3), 5);
    t.Script().DefineCells("a", {1, 2});
    t.Script().Set(IdOf(WeatherLayer::Temperature), "a", 2, 0.75f);
    EXPECT_EQ(t.Cell(IdOf(WeatherLayer::Temperature), 2, 1), 0.75f);
    EXPECT_EQ(t.Cell(IdOf(WeatherLayer::Temperature), 2, 2), 0.75f);
    EXPECT_EQ(t.Cell(IdOf(WeatherLayer::Temperature), 2, 0), 0.0f);
    EXPECT_EQ(t.Cell(IdOf(WeatherLayer::Temperature), 3, 1), 0.0f);
    EXPECT_EQ(t.WeekCount(), 5u);
}

TEST(WeatherScriptedTrace, TerrainEditsVisible)
{
    WeatherScriptedTrace t(MakeFlatTerrain(4, 3), 2);
    EXPECT_EQ(t.World().CellCount(), 12u);
    EXPECT_TRUE(t.Terrain().IsConsistent());
    SetOcean(t.MutableTerrain(), 1, 1);
    SetLake(t.MutableTerrain(), 2, 1);
    SetRiver(t.MutableTerrain(), 3, 1);
    SetElevation(t.MutableTerrain(), 0, 0, 0.9f);
    EXPECT_EQ(t.Terrain().waterSource[1 * 4 + 1], WaterSource::Ocean);
    EXPECT_EQ(t.Terrain().waterSource[1 * 4 + 2], WaterSource::Lake);
    EXPECT_EQ(t.Terrain().waterSource[1 * 4 + 3], WaterSource::River);
    EXPECT_EQ(t.Terrain().elevation[0], 0.9f);
    SetLand(t.MutableTerrain(), 1, 1);
    EXPECT_EQ(t.Terrain().waterSource[1 * 4 + 1], WaterSource::None);
}

TEST(WeatherScriptedTrace, RegionsAreScriptable)
{
    WeatherScriptedTrace t(MakeFlatTerrain(4, 3), 2);
    t.Script().SetRegion(5, 2);
    EXPECT_EQ(t.Regions().RegionOf(5), 2u);
    EXPECT_EQ(t.Regions().RegionCount(), 3u);
}

TEST(WeatherScriptedTrace, SimKindIsWeatherAndCheckAccepts)
{
    WeatherScriptedTrace t(MakeFlatTerrain(4, 3), 2);
    EXPECT_EQ(t.SimKind(), WeatherSimKind());
    Draoi::HexWorld::SimRunner::WorldInfo info;
    ProbeCheck check;
    const Draoi::HexWorld::SimRunner::CheckInputs in{t, nullptr, info};
    EXPECT_EQ(check.Evaluate(in).state, Draoi::HexWorld::SimRunner::CheckState::Pass);
}

TEST(WeatherScriptedTrace, LayerNamesAreWeatherNames)
{
    WeatherScriptedTrace t(MakeFlatTerrain(4, 3), 2);
    for (uint32_t i = 0; i < kWeatherLayerCount; ++i)
        EXPECT_STREQ(t.LayerName(IdOf(static_cast<WeatherLayer>(i))), kWeatherLayerNames[i]);
    EXPECT_STREQ(t.LayerName(IdOf(WeatherLayer::SnowPack)), "weather.snow_pack");
}

TEST(WeatherScriptedTrace, RemovedLayerIsNotPresent)
{
    WeatherScriptedTrace t(MakeFlatTerrain(4, 3), 3);
    EXPECT_TRUE(t.Has(IdOf(WeatherLayer::Moisture), 1));
    t.Script().RemoveLayer(IdOf(WeatherLayer::Moisture));
    EXPECT_FALSE(t.Has(IdOf(WeatherLayer::Moisture), 1));
    EXPECT_TRUE(t.Has(IdOf(WeatherLayer::Pressure), 1));
}

TEST(WeatherScriptedTrace, ParametersAndSetupDefaults)
{
    WeatherScriptedTrace t(MakeFlatTerrain(4, 3), 2);
    EXPECT_GT(t.Parameters().cloudAlbedo, 0.0f);
    EXPECT_EQ(t.Setup().stormReleaseWeek, 0u);
    t.MutableSetup().holdWeeks = 4;
    EXPECT_EQ(t.Setup().holdWeeks, 4u);
}
