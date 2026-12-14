// Storm markers (stage-and-world plan row 41): one marker per live low, none for a shallow dip.
#include <gtest/gtest.h>

#include <DiaGeometry2D/Grid/HexTopology.h>
#include <Testbeds/WeatherTestbed/WeatherStormMarkerOverlay.h>

#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace
{
using namespace CoW::WeatherTestbed;

constexpr uint32_t kW = 12;
constexpr uint32_t kH = 8;
uint32_t Cell(uint32_t col, uint32_t row) { return row * kW + col; }
}

namespace
{
Json::Value Parse(const char* text)
{
    Json::Value v;
    Json::CharReaderBuilder b;
    std::string errs;
    std::istringstream in(text);
    EXPECT_TRUE(Json::parseFromStream(b, in, &v, &errs)) << errs;
    return v;
}
}

TEST(WeatherStormMarkerConfig, MissingBlockKeepsDefaults)
{
    std::vector<std::string> problems;
    const StormMarkerConfig c = ParseStormMarkerConfig(Parse("{}"), &problems);
    const StormMarkerConfig d;
    EXPECT_TRUE(problems.empty());
    EXPECT_FLOAT_EQ(d.minDepth, c.minDepth);
    EXPECT_FLOAT_EQ(d.ringScale, c.ringScale);
    EXPECT_EQ(d.red, c.red);
}

TEST(WeatherStormMarkerConfig, ReadsValuesAndColour)
{
    std::vector<std::string> problems;
    const StormMarkerConfig c = ParseStormMarkerConfig(Parse(
        R"({"storm_markers":{"min_depth":{"value":0.25,"min":0.02,"max":0.45},"ring_scale":{"value":2.0},
            "ring_min_scale":{"value":1.0},"colour":[10,20,30,40]}})"), &problems);
    EXPECT_TRUE(problems.empty());
    EXPECT_FLOAT_EQ(0.25f, c.minDepth);
    EXPECT_FLOAT_EQ(2.0f, c.ringScale);
    EXPECT_FLOAT_EQ(1.0f, c.ringMinScale);
    EXPECT_EQ(10, c.red); EXPECT_EQ(20, c.green); EXPECT_EQ(30, c.blue); EXPECT_EQ(40, c.alpha);
}

TEST(WeatherStormMarkerConfig, ValueClampsToItsOwnRangeThenTheHardRange)
{
    // Own range narrows: 0.40 > its max 0.30. Hard range: 9.0 > kStormMarkerScaleMax even with no own range.
    const StormMarkerConfig c = ParseStormMarkerConfig(Parse(
        R"({"storm_markers":{"min_depth":{"value":0.40,"min":0.1,"max":0.30},"ring_scale":{"value":9.0}}})"), nullptr);
    EXPECT_FLOAT_EQ(0.30f, c.minDepth);
    EXPECT_FLOAT_EQ(kStormMarkerScaleMax, c.ringScale);
}

TEST(WeatherStormMarkerConfig, MalformedFieldsKeepDefaultsAndReport)
{
    std::vector<std::string> problems;
    const StormMarkerConfig c = ParseStormMarkerConfig(Parse(
        R"({"storm_markers":{"min_depth":"deep","ring_scale":{"value":2.0,"min":3.0,"max":1.0},"colour":[1,2,3]}})"), &problems);
    const StormMarkerConfig d;
    EXPECT_EQ(3u, problems.size());
    EXPECT_FLOAT_EQ(d.minDepth, c.minDepth);
    EXPECT_FLOAT_EQ(d.ringScale, c.ringScale);
    EXPECT_EQ(d.red, c.red);
}

TEST(WeatherStormMarkerConfig, NonObjectBlockIsReported)
{
    std::vector<std::string> problems;
    ParseStormMarkerConfig(Parse(R"({"storm_markers":5})"), &problems);
    EXPECT_EQ(1u, problems.size());
}

TEST(WeatherStormMarkerConfig, ShippedViewConfigMatchesTheDefaults)
{
    // Guards the shipped weather_view.json against drifting from the code defaults without anyone noticing.
    namespace fs = std::filesystem;
    std::error_code ec;
    fs::path dir = fs::absolute(fs::path(__FILE__), ec).parent_path();
    while (!dir.empty() && !fs::exists(dir / "Cluiche/Assets/CoW/Global/Weather/weather_view.json", ec) && dir != dir.parent_path())
        dir = dir.parent_path();
    std::ifstream in(dir / "Cluiche/Assets/CoW/Global/Weather/weather_view.json");
    ASSERT_TRUE(in.good());
    Json::Value root; Json::CharReaderBuilder b; std::string errs;
    ASSERT_TRUE(Json::parseFromStream(b, in, &root, &errs)) << errs;
    std::vector<std::string> problems;
    const StormMarkerConfig c = ParseStormMarkerConfig(root, &problems);
    const StormMarkerConfig d;
    EXPECT_TRUE(problems.empty());
    EXPECT_FLOAT_EQ(d.minDepth, c.minDepth);
    EXPECT_FLOAT_EQ(d.ringScale, c.ringScale);
    EXPECT_FLOAT_EQ(d.ringMinScale, c.ringMinScale);
    EXPECT_EQ(d.red, c.red); EXPECT_EQ(d.green, c.green); EXPECT_EQ(d.blue, c.blue); EXPECT_EQ(d.alpha, c.alpha);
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
