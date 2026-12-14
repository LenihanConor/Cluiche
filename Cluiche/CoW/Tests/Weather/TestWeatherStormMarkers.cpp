// Storm markers (stage-and-world plan row 41): one marker per live low, none for a shallow dip.
#include <gtest/gtest.h>

#include <DiaGeometry2D/Grid/HexTopology.h>
#include <Testbeds/WeatherTestbed/WeatherStormMarkerOverlay.h>

#include <vector>

namespace
{
using namespace CoW::WeatherTestbed;

constexpr uint32_t kW = 12;
constexpr uint32_t kH = 8;
uint32_t Cell(uint32_t col, uint32_t row) { return row * kW + col; }
}

TEST(WeatherStormMarkers, OneMarkerPerLowAndNoneForAShallowDip)
{
    std::vector<float> anomaly(kW * kH, 0.0f);
    Dia::Geometry2D::HexTopology topo(static_cast<int>(kW), static_cast<int>(kH));
    const uint32_t a = Cell(2, 2);
    anomaly[a] = -0.30f;                           // low A: two connected cells, the deeper one dominates the centre
    anomaly[topo.NeighbourAt(a, 0)] = -0.20f;
    const uint32_t b = Cell(9, 5);
    anomaly[b] = -0.40f;                           // low B: one cell, far from A
    const uint32_t shallow = Cell(6, 7);
    anomaly[shallow] = -0.10f;                     // shallower than the default minimum depth: not a storm

    StormMarkerFinder finder(kW, kH);
    std::vector<StormMarker> markers;
    finder.Find(anomaly.data(), StormMarkerConfig().minDepth, markers);

    ASSERT_EQ(markers.size(), 2u);
    EXPECT_EQ(markers[0].cell, a);                 // largest low first
    EXPECT_EQ(markers[0].cellCount, 2u);
    EXPECT_NEAR(markers[0].depth, 0.30f, 1e-6f);
    EXPECT_EQ(markers[1].cell, b);
    EXPECT_EQ(markers[1].cellCount, 1u);
    EXPECT_NEAR(markers[1].depth, 0.40f, 1e-6f);
}
