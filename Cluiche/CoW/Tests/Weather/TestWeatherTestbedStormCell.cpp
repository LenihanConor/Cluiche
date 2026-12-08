// WeatherTestbed Feature 3: the storm-cell chooser (AC 8).
#include <gtest/gtest.h>

#include <Shared/Weather/WeatherTestbed/WeatherTestbedStormCell.h>

#include <DiaGeometry2D/Grid/HexTopology.h>
#include <DraoiHexWorldWeather/Testing/WeatherTestFixtures.h>
#include <DraoiHexWorldWeather/Testing/WeatherTestTerrains.h>

using namespace CoW::WeatherTestbed;
namespace HWW = Draoi::HexWorld::Weather;
namespace WT = Draoi::HexWorld::Weather::Testing;

namespace
{
HWW::WeatherTerrain LandOnly(uint32_t w, uint32_t h)
{
    WT::HexTerrainOptions o;
    o.waterColumns = 0;
    return WT::MakeHexTerrain(w, h, o);
}

uint32_t StepsToEdge(uint32_t w, uint32_t h, uint32_t cell)
{
    const Dia::Geometry2D::HexTopology topo(static_cast<int>(w), static_cast<int>(h));
    const auto c = topo.ToCoord(cell);
    uint32_t best = 0xFFFFFFFFu;
    for (uint32_t i = 0; i < w * h; ++i)
    {
        const auto e = topo.ToCoord(i);
        if (e.x == 0 || e.y == 0 || e.x == static_cast<int>(w) - 1 || e.y == static_cast<int>(h) - 1)
        {
            const uint32_t d = Dia::Geometry2D::HexTopology::Distance(c, e);
            if (d < best) best = d;
        }
    }
    return best;
}
}  // namespace

TEST(WeatherTestbedStormCell, CoastWorldGivesAnOceanCellAwayFromTheEdge)
{
    const WT::CoastRange coast = WT::MakeCoastRange(40, 24);
    uint32_t cell = 0xFFFFFFFFu;
    ASSERT_TRUE(ChooseStormCell(coast.terrain, cell));
    ASSERT_LT(cell, 40u * 24u);
    EXPECT_EQ(coast.terrain.waterSource[cell], Draoi::HexWorld::WaterSource::Ocean);
    EXPECT_GE(StepsToEdge(40, 24, cell), kStormMinEdgeSteps);
}

TEST(WeatherTestbedStormCell, ChoiceIsTheNearestQualifyingCellToTheCentre)
{
    const WT::CoastRange coast = WT::MakeCoastRange(40, 24);
    uint32_t cell = 0;
    ASSERT_TRUE(ChooseStormCell(coast.terrain, cell));
    const Dia::Geometry2D::HexTopology topo(40, 24);
    const auto centre = topo.ToCoord((24u / 2u) * 40u + 40u / 2u);
    const uint32_t chosen = Dia::Geometry2D::HexTopology::Distance(centre, topo.ToCoord(cell));
    for (uint32_t i = 0; i < 40u * 24u; ++i)
    {
        if (coast.terrain.waterSource[i] != Draoi::HexWorld::WaterSource::Ocean || StepsToEdge(40, 24, i) < kStormMinEdgeSteps) continue;
        const uint32_t d = Dia::Geometry2D::HexTopology::Distance(centre, topo.ToCoord(i));
        EXPECT_GE(d, chosen) << "cell " << i;
        if (d == chosen) EXPECT_GE(i, cell) << "tie must go to the lowest index";
    }
}

TEST(WeatherTestbedStormCell, ExactTieGoesToTheLowestIndex)
{
    HWW::WeatherTerrain t = LandOnly(20, 20);
    // The two cells either side of the centre cell (10,10) are the same number of steps from it.
    t.waterSource[10 * 20 + 11] = Draoi::HexWorld::WaterSource::Ocean;
    t.waterSource[10 * 20 + 9] = Draoi::HexWorld::WaterSource::Ocean;
    uint32_t cell = 0;
    ASSERT_TRUE(ChooseStormCell(t, cell));
    EXPECT_EQ(cell, 10u * 20u + 9u);
}

TEST(WeatherTestbedStormCell, SameTerrainSameCell)
{
    const WT::CoastRange coast = WT::MakeCoastRange(40, 24);
    uint32_t a = 0, b = 1;
    ASSERT_TRUE(ChooseStormCell(coast.terrain, a));
    ASSERT_TRUE(ChooseStormCell(coast.terrain, b));
    EXPECT_EQ(a, b);
}

TEST(WeatherTestbedStormCell, NoOceanReturnsFalseAndLeavesTheCellAlone)
{
    const HWW::WeatherTerrain t = LandOnly(20, 20);
    uint32_t cell = 77;
    EXPECT_FALSE(ChooseStormCell(t, cell));
    EXPECT_EQ(cell, 77u);
}

TEST(WeatherTestbedStormCell, OceanOnlyNearTheEdgeReturnsFalse)
{
    HWW::WeatherTerrain t = LandOnly(20, 20);
    t.waterSource[3 * 20 + 3] = Draoi::HexWorld::WaterSource::Ocean;   // 3 steps from the west edge
    uint32_t cell = 5;
    EXPECT_FALSE(ChooseStormCell(t, cell));
    EXPECT_EQ(cell, 5u);
}

TEST(WeatherTestbedStormCell, SmallMapWhereNothingIsSixStepsFromTheEdgeReturnsFalse)
{
    HWW::WeatherTerrain t = LandOnly(10, 10);
    for (uint32_t i = 0; i < 100; ++i) t.waterSource[i] = Draoi::HexWorld::WaterSource::Ocean;
    uint32_t cell = 9;
    EXPECT_FALSE(ChooseStormCell(t, cell));
}

TEST(WeatherTestbedStormCell, EmptyTerrainReturnsFalse)
{
    const HWW::WeatherTerrain t;
    uint32_t cell = 4;
    EXPECT_FALSE(ChooseStormCell(t, cell));
    EXPECT_EQ(cell, 4u);
}

TEST(WeatherTestbedStormCell, LakesAndRiversAreNotOcean)
{
    HWW::WeatherTerrain t = LandOnly(20, 20);
    t.waterSource[10 * 20 + 10] = Draoi::HexWorld::WaterSource::Lake;
    uint32_t cell = 0;
    EXPECT_FALSE(ChooseStormCell(t, cell));
}
