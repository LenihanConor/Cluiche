// A4 weather-debug Task 13: the wind overlay (arrow geometry, draw callback) and the per-cell detail rows.
// Spec ACs: 8 (draw half: 3 primitives per arrow, colour from the schema ramp by speed), 11 (rows within the cap, none for
// an out-of-range cell), 26 (half: the overlay draw is DIA_DEBUG only; the Release compile check is a later plan row).
// The draw-callback tests are wrapped in #ifdef DIA_DEBUG like the class they test; geometry and detail rows compile always.
#include <gtest/gtest.h>

#include <cmath>
#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include <Modules/Weather/WeatherModule.h>   // first: pulls WorldGenerationModule.h before windows.h
#include <Modules/Weather/WeatherMessages.h>
#include <Modules/WeatherDebug/WeatherCellDetails.h>
#include <Modules/WeatherDebug/WeatherCellFields.h>
#include <Modules/WeatherDebug/WeatherWindOverlay.h>
#include <Modules/WorldGen/WorldGenerationMessages.h>
#include <Shared/World/WorldSimNames.h>

#include <DiaCellLayers/Testing/FakeDebugDraw.h>
#include <DiaDeferredStep/Testing/LogCapture.h>
#include <DiaGeometry2D/Grid/HexTopology.h>
#include <DiaMessageBus/Bus.h>
#include <DiaValueSchema/ValueSchemaLoader.h>
#include <DiaValueSchema/ValueSchemaRegistry.h>
#include <DiaValueSchema/ValueSchemaService.h>
#include <DraoiHexWorldWeather/Testing/WeatherTestFixtures.h>

#include "../WorldStep/WorldStepTestRig.h"
#include "WeatherTestWorld.h"

namespace
{
using Dia::CellLayers::CellDetailBuilder;
using Dia::CellLayers::CellDetailResult;
using Dia::CellLayers::CellLayerRegistry;
using Dia::CellLayers::Testing::FakeDebugDraw;
using Dia::Core::StringCRC;
using Dia::DeferredStep::Testing::LogCapture;
using Dia::Maths::Vector2D;
using Dia::Observation::Log::LogLevel;
using CoW::WeatherDebug::BuildWindArrow;
using CoW::WeatherDebug::IWeatherLayerSource;
using CoW::WeatherDebug::WeatherCellDetails;
using CoW::WeatherDebug::WeatherField;
using CoW::WeatherDebug::WindArrowGeometry;
using CoW::Weather::WeatherStage;
namespace WT = Draoi::HexWorld::Weather::Testing;
namespace FN = CoW::Weather::FieldName;

constexpr float kPi = 3.14159265358979f;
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

// The shipped weather layer sidecar published into a registry + service (the ramp and label source).
struct SchemaFixture
{
    SchemaFixture()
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

// A hand-built layer source: arrays and counts are whatever the test says.
class FakeSource : public IWeatherLayerSource
{
public:
    explicit FakeSource(uint32_t cells = 0) { SetCells(cells); }
    void SetCells(uint32_t cells)
    {
        n = cells;
        for (std::vector<float>& v : data) { v.assign(cells, 0.0f); }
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

// A w x h grid with hand-made centres (10 units apart, y-down rows) the registry can hold.
struct TestGrid
{
    TestGrid(uint16_t w, uint16_t h)
    {
        centres.resize(2u * w * h);
        for (uint32_t r = 0; r < h; ++r)
            for (uint32_t c = 0; c < w; ++c)
            {
                centres[2 * (r * w + c)] = 10.0f * static_cast<float>(c);
                centres[2 * (r * w + c) + 1] = 10.0f * static_cast<float>(r);
            }
        desc.width = w;
        desc.height = h;
        desc.cellSize = 6.0f;
        desc.centresXY = centres.data();
    }
    std::vector<float> centres;
    Dia::Graphics::CellGridDesc desc;
};

float Length(const CoW::WeatherDebug::ArrowSegment& s)
{
    const float dx = s.b.x - s.a.x, dy = s.b.y - s.a.y;
    return std::sqrt(dx * dx + dy * dy);
}
}

// ---- Arrow geometry (pure) ------------------------------------------------------------------------------------------

TEST(WeatherOverlayGeometry, NinetyDegreeWindPointsUpOnAYDownScreen)
{
    const WindArrowGeometry g = BuildWindArrow(Vector2D(100.0f, 200.0f), 24.0f, kPi * 0.5f, 0.5f);
    EXPECT_LT(g.shaft.b.y, g.shaft.a.y);                 // the tip is above the tail: negative y is up
    EXPECT_NEAR(g.shaft.a.x, g.shaft.b.x, 1e-3f);        // no horizontal component
}

TEST(WeatherOverlayGeometry, EastWestAndSouthWinds)
{
    const Vector2D c(0.0f, 0.0f);
    const WindArrowGeometry east = BuildWindArrow(c, 24.0f, 0.0f, 1.0f);
    EXPECT_GT(east.shaft.b.x, east.shaft.a.x);
    EXPECT_NEAR(east.shaft.a.y, east.shaft.b.y, 1e-3f);
    const WindArrowGeometry west = BuildWindArrow(c, 24.0f, kPi, 1.0f);
    EXPECT_LT(west.shaft.b.x, west.shaft.a.x);
    const WindArrowGeometry south = BuildWindArrow(c, 24.0f, 1.5f * kPi, 1.0f);
    EXPECT_GT(south.shaft.b.y, south.shaft.a.y);         // 270 degrees: down on screen = positive y
}

TEST(WeatherOverlayGeometry, ShaftIsCentredOnTheCellAndLengthIsMonotoneInSpeed)
{
    const Vector2D c(50.0f, 70.0f);
    float previous = 0.0f;
    for (float speed : { 0.0f, 0.25f, 0.5f, 0.75f, 1.0f })
    {
        const WindArrowGeometry g = BuildWindArrow(c, 24.0f, 0.7f, speed);
        EXPECT_NEAR(c.x, 0.5f * (g.shaft.a.x + g.shaft.b.x), 1e-3f);
        EXPECT_NEAR(c.y, 0.5f * (g.shaft.a.y + g.shaft.b.y), 1e-3f);
        const float len = Length(g.shaft);
        EXPECT_GT(len, previous) << "speed " << speed;
        previous = len;
    }
    EXPECT_NEAR(CoW::WeatherDebug::kArrowCellFraction * 24.0f, previous, 1e-3f);                       // speed 1
    const WindArrowGeometry calm = BuildWindArrow(c, 24.0f, 0.7f, 0.0f);
    EXPECT_NEAR(CoW::WeatherDebug::kArrowCellFraction * 24.0f * CoW::WeatherDebug::kArrowMinSpeedScale,
                Length(calm.shaft), 1e-3f);
}

TEST(WeatherOverlayGeometry, SpeedOutsideZeroToOneIsClamped)
{
    const Vector2D c(0.0f, 0.0f);
    EXPECT_NEAR(Length(BuildWindArrow(c, 24.0f, 0.0f, 5.0f).shaft), Length(BuildWindArrow(c, 24.0f, 0.0f, 1.0f).shaft), 1e-4f);
    EXPECT_NEAR(Length(BuildWindArrow(c, 24.0f, 0.0f, -2.0f).shaft), Length(BuildWindArrow(c, 24.0f, 0.0f, 0.0f).shaft), 1e-4f);
}

TEST(WeatherOverlayGeometry, HeadIsTwoBarbsFromTheTipAtPlusMinus150DegreesAndThirtyPercentOfTheShaft)
{
    for (float angle : { 0.0f, 0.9f, 1.5707963f, 3.5f, 5.2f })
    {
        const WindArrowGeometry g = BuildWindArrow(Vector2D(10.0f, 10.0f), 24.0f, angle, 0.8f);
        const float shaft = Length(g.shaft);
        // Both barbs start at the tip.
        EXPECT_FLOAT_EQ(g.shaft.b.x, g.headA.a.x);
        EXPECT_FLOAT_EQ(g.shaft.b.y, g.headA.a.y);
        EXPECT_FLOAT_EQ(g.shaft.b.x, g.headB.a.x);
        EXPECT_FLOAT_EQ(g.shaft.b.y, g.headB.a.y);
        EXPECT_NEAR(CoW::WeatherDebug::kArrowHeadFraction * shaft, Length(g.headA), 1e-3f);
        EXPECT_NEAR(CoW::WeatherDebug::kArrowHeadFraction * shaft, Length(g.headB), 1e-3f);
        // The angle between the shaft direction and each barb is 150 degrees (cos = -sqrt(3)/2).
        const float sx = (g.shaft.b.x - g.shaft.a.x) / shaft, sy = (g.shaft.b.y - g.shaft.a.y) / shaft;
        for (const CoW::WeatherDebug::ArrowSegment* barb : { &g.headA, &g.headB })
        {
            const float bl = Length(*barb);
            const float cosA = (sx * (barb->b.x - barb->a.x) + sy * (barb->b.y - barb->a.y)) / bl;
            EXPECT_NEAR(-0.8660254f, cosA, 1e-3f) << "angle " << angle;
        }
        // The two barbs mirror each other about the shaft axis (their cross products with the shaft have opposite signs).
        const float crossA = sx * (g.headA.b.y - g.headA.a.y) - sy * (g.headA.b.x - g.headA.a.x);
        const float crossB = sx * (g.headB.b.y - g.headB.a.y) - sy * (g.headB.b.x - g.headB.a.x);
        EXPECT_LT(crossA * crossB, 0.0f);
        EXPECT_NEAR(std::abs(crossA), std::abs(crossB), 1e-3f);
    }
}

// ---- The draw callback (DIA_DEBUG only, like the class) -------------------------------------------------------------

#ifdef DIA_DEBUG
namespace
{
CoW::Weather::WindOverlayConfig StrideOne()
{
    CoW::Weather::WindOverlayConfig c;
    c.baseStride = 1;
    return c;
}
}

TEST(WeatherOverlayDraw, EveryPlanArrowIsExactlyThreeLinePrimitives)   // AC 8 (draw half)
{
    TestGrid grid(12, 8);
    FakeSource source(96);
    for (uint32_t i = 0; i < 96; ++i)
    {
        source.Array(WeatherField::WindDirection)[i] = 0.3f * static_cast<float>(i % 7);
        source.Array(WeatherField::WindSpeed)[i] = 0.1f + 0.01f * static_cast<float>(i % 80);
    }
    CellLayerRegistry registry;
    CoW::WeatherDebug::WeatherWindOverlay overlay(source);
    ASSERT_TRUE(overlay.Register(registry, &grid.desc, CoW::Weather::WindOverlayConfig()));
    FakeDebugDraw draw;
    overlay.Draw(draw, nullptr);
    ASSERT_NE(nullptr, overlay.Plan());
    const uint32_t arrows = overlay.Plan()->ArrowCount();
    ASSERT_GT(arrows, 0u);
    EXPECT_EQ(3u * arrows, draw.lines.size());
    overlay.Unregister();
}

TEST(WeatherOverlayDraw, NinetyDegreeWindDrawsUpwardAndEachArrowIsOneColour)
{
    TestGrid grid(4, 4);
    FakeSource source(16);
    source.Array(WeatherField::WindDirection)[5] = kPi * 0.5f;
    source.Array(WeatherField::WindSpeed)[5] = 0.6f;
    CellLayerRegistry registry;
    CoW::WeatherDebug::WeatherWindOverlay overlay(source);
    ASSERT_TRUE(overlay.Register(registry, &grid.desc, StrideOne()));
    FakeDebugDraw draw;
    overlay.Draw(draw, nullptr);
    ASSERT_EQ(3u, draw.lines.size());   // the one cell above the minimum speed
    const FakeDebugDraw::Line& shaft = draw.lines[0];
    EXPECT_LT(shaft.b.y, shaft.a.y);                                  // y-down: the tip is up
    EXPECT_NEAR(shaft.a.x, shaft.b.x, 1e-3f);
    EXPECT_NEAR(grid.centres[2 * 5], 0.5f * (shaft.a.x + shaft.b.x), 1e-3f);   // centred on cell 5
    EXPECT_NEAR(grid.centres[2 * 5 + 1], 0.5f * (shaft.a.y + shaft.b.y), 1e-3f);
    EXPECT_TRUE(draw.lines[1].colour == shaft.colour);
    EXPECT_TRUE(draw.lines[2].colour == shaft.colour);
    EXPECT_TRUE(draw.lines[1].a.x == shaft.b.x && draw.lines[1].a.y == shaft.b.y);   // barbs start at the tip
    overlay.Unregister();
}

TEST(WeatherOverlayDraw, ColourComesFromTheSchemaRampBySpeed)
{
    SchemaFixture schema;
    TestGrid grid(4, 4);
    FakeSource source(16);
    source.Array(WeatherField::WindSpeed)[0] = 0.1f;
    source.Array(WeatherField::WindSpeed)[1] = 0.9f;
    CellLayerRegistry registry;
    CoW::WeatherDebug::WeatherWindOverlay overlay(source);
    overlay.SetSchema(schema.service.get());
    ASSERT_TRUE(overlay.Register(registry, &grid.desc, StrideOne()));
    FakeDebugDraw draw;
    LogCapture log("WTH");
    overlay.Draw(draw, nullptr);
    EXPECT_TRUE(overlay.RampResolved());
    EXPECT_EQ(0u, log.Warnings());   // no fallback warning when the schema resolves
    ASSERT_EQ(6u, draw.lines.size());
    EXPECT_TRUE(draw.lines[0].colour == draw.lines[1].colour && draw.lines[1].colour == draw.lines[2].colour);
    EXPECT_TRUE(draw.lines[3].colour == draw.lines[4].colour && draw.lines[4].colour == draw.lines[5].colour);
    EXPECT_TRUE(draw.lines[0].colour != draw.lines[3].colour);
    EXPECT_TRUE(overlay.ColourFor(0.1f) != CoW::WeatherDebug::WeatherWindOverlay::FallbackColour());
    EXPECT_TRUE(overlay.ColourFor(0.0f) != overlay.ColourFor(1.0f));
    overlay.Unregister();
}

TEST(WeatherOverlayDraw, UnresolvableRampFallsBackToOneFixedColourAndLogsOnce)
{
    TestGrid grid(4, 4);
    FakeSource source(16);
    source.Array(WeatherField::WindSpeed)[0] = 0.1f;
    source.Array(WeatherField::WindSpeed)[1] = 0.9f;
    CellLayerRegistry registry;
    CoW::WeatherDebug::WeatherWindOverlay overlay(source);   // no schema service
    ASSERT_TRUE(overlay.Register(registry, &grid.desc, StrideOne()));
    FakeDebugDraw draw;
    LogCapture log("WTH");
    overlay.Draw(draw, nullptr);
    overlay.Draw(draw, nullptr);
    EXPECT_FALSE(overlay.RampResolved());
    ASSERT_EQ(12u, draw.lines.size());
    for (const FakeDebugDraw::Line& l : draw.lines)
    {
        EXPECT_TRUE(l.colour == CoW::WeatherDebug::WeatherWindOverlay::FallbackColour());
    }
    EXPECT_EQ(1u, log.Warnings("wind overlay cannot resolve"));
    overlay.Unregister();
}

TEST(WeatherOverlayDraw, PlanRecomputesOnlyWhenTheVersionChanges)
{
    TestGrid grid(4, 4);
    FakeSource source(16);
    source.Array(WeatherField::WindSpeed)[3] = 0.5f;
    CellLayerRegistry registry;
    CoW::WeatherDebug::WeatherWindOverlay overlay(source);
    ASSERT_TRUE(overlay.Register(registry, &grid.desc, StrideOne()));
    FakeDebugDraw draw;
    overlay.Draw(draw, nullptr);
    overlay.Draw(draw, nullptr);
    overlay.Draw(draw, nullptr);
    EXPECT_EQ(1u, overlay.PlanRecomputes());
    source.version = 2;
    overlay.Draw(draw, nullptr);
    EXPECT_EQ(2u, overlay.PlanRecomputes());
    EXPECT_EQ(12u, draw.lines.size());   // four draws of one arrow, 3 lines each
    overlay.Unregister();
}

TEST(WeatherOverlayDraw, DrawsNothingWithoutCentresOrWithAMismatchedCellCount)
{
    TestGrid grid(4, 4);
    FakeSource source(16);
    source.Array(WeatherField::WindSpeed)[3] = 0.5f;
    CellLayerRegistry registry;
    CoW::WeatherDebug::WeatherWindOverlay overlay(source);
    FakeDebugDraw draw;

    Dia::Graphics::CellGridDesc bare = grid.desc;
    bare.centresXY = nullptr;
    ASSERT_TRUE(overlay.Register(registry, &bare, StrideOne()));
    overlay.Draw(draw, nullptr);
    EXPECT_TRUE(draw.lines.empty());

    ASSERT_TRUE(overlay.Register(registry, &grid.desc, StrideOne()));
    source.SetCells(10);   // the committed arrays no longer match the grid
    overlay.Draw(draw, nullptr);
    EXPECT_TRUE(draw.lines.empty());
    source.SetCells(0);    // before the first world is ready
    overlay.Draw(draw, nullptr);
    EXPECT_TRUE(draw.lines.empty());
    overlay.Unregister();
}

TEST(WeatherOverlayDraw, TruncationWarnsOncePerWorld)
{
    TestGrid grid(12, 8);
    FakeSource source(96);
    for (uint32_t i = 0; i < 96; ++i) { source.Array(WeatherField::WindSpeed)[i] = 0.5f; }
    CoW::Weather::WindOverlayConfig config;
    config.baseStride = 1;   // 96 base arrows
    config.maxArrows = 10;   // the base arrows alone exceed the cap: all kept, truncated stays true
    CellLayerRegistry registry;
    CoW::WeatherDebug::WeatherWindOverlay overlay(source);
    LogCapture log("WTH");
    ASSERT_TRUE(overlay.Register(registry, &grid.desc, config));
    FakeDebugDraw draw;
    overlay.Draw(draw, nullptr);
    source.version = 2;
    overlay.Draw(draw, nullptr);   // a second recompute in the same world: no second warning
    ASSERT_NE(nullptr, overlay.Plan());
    EXPECT_TRUE(overlay.Plan()->Truncated());
    EXPECT_EQ(1u, log.Warnings("plan truncated"));
    ASSERT_TRUE(overlay.Register(registry, &grid.desc, config));   // a new world arms it again
    overlay.Draw(draw, nullptr);
    EXPECT_EQ(2u, log.Warnings("plan truncated"));
    overlay.Unregister();
}

TEST(WeatherOverlayDraw, RegistersUnderTheWeatherWindIdAndUnregisters)
{
    TestGrid grid(4, 4);
    FakeSource source(16);
    CellLayerRegistry registry;
    CoW::WeatherDebug::WeatherWindOverlay overlay(source);
    ASSERT_TRUE(overlay.Register(registry, &grid.desc, CoW::Weather::WindOverlayConfig()));
    ASSERT_TRUE(overlay.Register(registry, &grid.desc, CoW::Weather::WindOverlayConfig()));   // re-entry: no duplicate
    EXPECT_EQ(1u, registry.OverlayCount());
    const Dia::CellLayers::CellOverlayDesc* d =
        registry.FindOverlay(StringCRC(CoW::World::LayerId(CoW::World::kWeather, "wind").c_str()));
    ASSERT_NE(nullptr, d);
    EXPECT_STREQ("Wind", d->label.AsCStr());
    overlay.Unregister();
    EXPECT_EQ(0u, registry.OverlayCount());
    EXPECT_FALSE(overlay.IsRegistered());
}

TEST(WeatherOverlayDraw, ADisabledOverlayDrawsNothingAndEnablingRestoresIt)   // Task 22: the card's wind toggle
{
    TestGrid grid(4, 4);
    FakeSource source(16);
    source.Array(WeatherField::WindSpeed)[3] = 0.5f;
    CellLayerRegistry registry;
    CoW::WeatherDebug::WeatherWindOverlay overlay(source);
    EXPECT_TRUE(overlay.IsEnabled());   // default on
    ASSERT_TRUE(overlay.Register(registry, &grid.desc, StrideOne()));
    FakeDebugDraw draw;
    overlay.SetEnabled(false);
    overlay.Draw(draw, nullptr);
    EXPECT_TRUE(draw.lines.empty());
    EXPECT_EQ(0u, overlay.PlanRecomputes());   // returned before touching the plan
    overlay.SetEnabled(true);
    overlay.Draw(draw, nullptr);
    EXPECT_EQ(3u, draw.lines.size());
    overlay.SetEnabled(false);
    overlay.Unregister();
    ASSERT_TRUE(overlay.Register(registry, &grid.desc, StrideOne()));
    EXPECT_FALSE(overlay.IsEnabled());   // a new world keeps the user's choice
    overlay.Unregister();
}

TEST(WeatherOverlayDraw, ADuplicateIdLogsOneErrorAndReportsFailure)
{
    TestGrid grid(4, 4);
    FakeSource source(16);
    CellLayerRegistry registry;
    CoW::WeatherDebug::WeatherWindOverlay first(source), second(source);
    ASSERT_TRUE(first.Register(registry, &grid.desc, CoW::Weather::WindOverlayConfig()));
    LogCapture log("WTH");
    EXPECT_FALSE(second.Register(registry, &grid.desc, CoW::Weather::WindOverlayConfig()));
    EXPECT_EQ(1u, log.Count(LogLevel::kError, "weather.wind"));
    EXPECT_FALSE(second.IsRegistered());
    first.Unregister();
}
#endif // DIA_DEBUG

// ---- Detail rows -----------------------------------------------------------------------------------------------------

namespace
{
// A hand-built explain source plus the WorldCellFields it reads committed values from.
class DetailsFixture : public ::testing::Test, public CoW::WeatherDebug::IWeatherExplainSource
{
protected:
    static constexpr uint32_t kWidth = 8;
    static constexpr uint32_t kHeight = 6;
    static constexpr uint32_t kCells = kWidth * kHeight;

    DetailsFixture() : layerSource(kCells), binder(layerSource), grid(kWidth, kHeight), details(*this, cellFields) {}

    void SetUp() override
    {
        terrain.width = kWidth;
        terrain.height = kHeight;
        terrain.elevation.Reserve(kCells);
        terrain.latitude.Reserve(kCells);
        terrain.waterSource.Reserve(kCells);
        terrain.biome.Reserve(kCells);
        baseline.Reserve(kCells);
        for (uint32_t i = 0; i < kCells; ++i)
        {
            terrain.elevation.Add(0.5f);
            terrain.latitude.Add(0.4f);
            terrain.waterSource.Add(Draoi::HexWorld::WaterSource::None);
            terrain.biome.Add(0);
            baseline.Add(0.5f);
        }
        neighbours.Reserve(kCells * 6);
        Dia::Geometry2D::HexTopology topo(static_cast<int>(kWidth), static_cast<int>(kHeight));
        for (uint32_t c = 0; c < kCells; ++c)
            for (uint32_t d = 0; d < 6; ++d) neighbours.Add(topo.NeighbourAt(c, d));
        committed.Resize(kCells);
        binder.Register(cellFields);
    }

    bool Inputs(CoW::WeatherDebug::ExplainInputs& out) const override
    {
        if (!hasSim) { return false; }
        out.terrain = &terrain;
        out.committed = &committed;
        out.neighbours = &neighbours[0u];
        out.seasonBaseline = &baseline[0u];
        out.orographicFactor = nullptr;
        out.cellCount = kCells;
        return true;
    }
    uint64_t Version() const override { return version; }
    bool StepRunning() const override { return running; }

    // Builds the provider's output for `cell` through the registry, as the inspector does.
    uint32_t BuildThroughRegistry(uint32_t cell, CellDetailResult& out)
    {
        return registry.Details().Build(&grid.desc, cell, schema.service.get(), out);
    }
    // The text of the Text row labelled `label`, or "" when absent.
    static std::string TextOf(const CellDetailResult& r, const char* label)
    {
        for (uint32_t i = 0; i < r.Count(); ++i)
            if (r.At(i).kind == Dia::CellLayers::CellDetailRowKind::Text && std::string(r.At(i).label.AsCStr()) == label)
                return r.At(i).text.AsCStr();
        return std::string();
    }

    SchemaFixture schema;
    CellLayerRegistry registry{schema.service.get()};
    FakeSource layerSource;
    CoW::WeatherDebug::WeatherCellFields binder;
    Draoi::HexWorld::WorldCellFields cellFields;
    TestGrid grid;
    CoW::WeatherDebug::WeatherCellDetails details;

    Draoi::HexWorld::Weather::WeatherTerrain terrain;
    Draoi::HexWorld::Weather::WeatherFields committed;
    Dia::Core::Containers::DynamicArray<uint32_t> neighbours;
    Dia::Core::Containers::DynamicArray<float> baseline;
    bool hasSim = true;
    bool running = false;
    uint64_t version = 1;
};
}

TEST_F(DetailsFixture, ARegisteredProviderEmitsTheCommittedAndDerivedRowsWithinTheCap)   // AC 11
{
    ASSERT_TRUE(details.Register(registry, &grid.desc));
    EXPECT_EQ(1u, registry.Details().ProviderCountForGrid(&grid.desc));
    layerSource.Array(WeatherField::Moisture)[10] = 0.25f;
    layerSource.Array(WeatherField::WindSpeed)[10] = 0.5f;
    CellDetailResult result;
    EXPECT_EQ(1u, BuildThroughRegistry(10, result));
    // Registry section + "Committed" + 10 values + "Derived" + 8 text rows.
    EXPECT_EQ(1u + 1u + 10u + 1u + 8u, result.Count());
    EXPECT_LE(result.Count() - 1u, CellDetailBuilder::kMaxRowsPerProvider);
    EXPECT_FALSE(result.Truncated());

    uint32_t values = 0;
    for (uint32_t i = 0; i < result.Count(); ++i)
    {
        const Dia::CellLayers::CellDetailRow& row = result.At(i);
        if (row.kind != Dia::CellLayers::CellDetailRowKind::Value) { continue; }
        ++values;
        EXPECT_TRUE(row.resolved) << i;                       // every committed field has a schema entry
        EXPECT_GT(row.label.Length(), 0u) << i;
    }
    EXPECT_EQ(10u, values);
    EXPECT_EQ("0.500", TextOf(result, "Baseline temperature"));
    EXPECT_EQ("none", TextOf(result, "Distance to water"));   // no water anywhere
    EXPECT_EQ("no", TextOf(result, "Orographic lift"));
    EXPECT_FALSE(TextOf(result, "Biome").empty());
    EXPECT_FALSE(TextOf(result, "Prevailing wind").empty());
    EXPECT_FALSE(TextOf(result, "Wind direction index").empty());
    EXPECT_FALSE(TextOf(result, "Pressure perturbation").empty());
    EXPECT_FALSE(TextOf(result, "Upwind elevation diff").empty());
}

TEST_F(DetailsFixture, RowsCarryTheCommittedValuesAndTheDerivedWaterDistance)
{
    ASSERT_TRUE(details.Register(registry, &grid.desc));
    layerSource.Array(WeatherField::Temperature)[19] = 0.375f;
    terrain.waterSource[20] = Draoi::HexWorld::WaterSource::Ocean;   // a neighbour of cell 19: water distance 1
    CellDetailResult result;
    BuildThroughRegistry(19, result);
    bool found = false;
    for (uint32_t i = 0; i < result.Count(); ++i)
    {
        const Dia::CellLayers::CellDetailRow& row = result.At(i);
        if (row.kind == Dia::CellLayers::CellDetailRowKind::Value &&
            row.schemaKey == StringCRC(CoW::World::LayerSchemaKey(CoW::World::kWeather, FN::kTemperature).c_str()))
        {
            EXPECT_FLOAT_EQ(0.375f, row.value);
            found = true;
        }
    }
    EXPECT_TRUE(found);
    EXPECT_EQ("1", TextOf(result, "Distance to water"));
    CellDetailResult onWater;
    BuildThroughRegistry(20, onWater);
    EXPECT_EQ("0", TextOf(onWater, "Distance to water"));
}

TEST_F(DetailsFixture, NoRowsForACellPastTheCellCountOrBeforeASimExists)
{
    ASSERT_TRUE(details.Register(registry, &grid.desc));
    CellDetailResult past;
    BuildThroughRegistry(kCells, past);
    EXPECT_EQ(1u, past.Count());   // only the registry's own section row
    CellDetailResult wayPast;
    BuildThroughRegistry(0xFFFFFFFFu, wayPast);
    EXPECT_EQ(1u, wayPast.Count());
    hasSim = false;
    CellDetailResult none;
    BuildThroughRegistry(3, none);
    EXPECT_EQ(1u, none.Count());
}

TEST_F(DetailsFixture, WhileTheStepRunsOneTextRowReplacesTheValues)
{
    ASSERT_TRUE(details.Register(registry, &grid.desc));
    running = true;
    CellDetailResult result;
    BuildThroughRegistry(10, result);
    ASSERT_EQ(2u, result.Count());
    EXPECT_NE(std::string::npos, TextOf(result, "Weather").find("step running"));
    running = false;
    CellDetailResult after;
    BuildThroughRegistry(10, after);
    EXPECT_GT(after.Count(), 2u);
}

TEST_F(DetailsFixture, TheExplainerFollowsTheSimVersion)
{
    ASSERT_TRUE(details.Register(registry, &grid.desc));
    CellDetailResult first;
    BuildThroughRegistry(19, first);
    EXPECT_EQ("none", TextOf(first, "Distance to water"));
    terrain.waterSource[20] = Draoi::HexWorld::WaterSource::Ocean;
    ++version;   // a commit: the cached explainer is rebuilt on the next call
    CellDetailResult second;
    BuildThroughRegistry(19, second);
    EXPECT_EQ("1", TextOf(second, "Distance to water"));
}

TEST_F(DetailsFixture, RegisterTwiceNeverDuplicatesAndUnregisterRemoves)
{
    ASSERT_TRUE(details.Register(registry, &grid.desc));
    ASSERT_TRUE(details.Register(registry, &grid.desc));
    EXPECT_EQ(1u, registry.Details().ProviderCount());
    details.Unregister();
    EXPECT_EQ(0u, registry.Details().ProviderCount());
    EXPECT_FALSE(details.IsRegistered());
}

TEST_F(DetailsFixture, ADuplicateProviderLogsOneErrorAndReportsFailure)
{
    ASSERT_TRUE(details.Register(registry, &grid.desc));
    CoW::WeatherDebug::WeatherCellDetails other(*this, cellFields);
    LogCapture log("WTH");
    EXPECT_FALSE(other.Register(registry, &grid.desc));
    EXPECT_EQ(1u, log.Count(LogLevel::kError, "cell detail provider"));
    EXPECT_EQ(1u, registry.Details().ProviderCount());
}

TEST(WeatherCellDetailsRows, UnknownBiomeNamePrintsTheIndex)
{
    CoW::Weather::CellExplanation e;
    e.biome = 7;
    e.distanceToWater = CoW::Weather::kDistanceUnknown;
    CellDetailResult result;
    CellDetailBuilder builder(result, nullptr);
    WeatherCellDetails::BuildRows(e, nullptr, builder);
    EXPECT_FALSE(builder.Truncated());
    bool found = false;
    for (uint32_t i = 0; i < result.Count(); ++i)
        if (std::string(result.At(i).label.AsCStr()) == "Biome") { EXPECT_STREQ("#7", result.At(i).text.AsCStr()); found = true; }
    EXPECT_TRUE(found);
}

// ---- StageExplainSource over the real stage, and the module wiring --------------------------------------------------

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
}

TEST(WeatherCellDetailsStage, SourceIsEmptyBeforeAWorldAndExposesTheLatchedBaselineAfter)
{
    FakeWorldSource world;
    FakeHold hold;
    WeatherStage stage;
    stage.SetWorldSource(&world);
    stage.SetRegistry(&WT::TestRegistry());
    stage.SetParameters(WT::MakeTestParams());
    stage.SetSpinupWeeks(4);
    stage.SetGenerationHold(&hold);
    stage.SetLaunchMode(WeatherStage::LaunchMode::kManual);
    stage.Start();
    CoW::WeatherDebug::StageExplainSource source(stage);
    CoW::WeatherDebug::ExplainInputs in;
    EXPECT_FALSE(source.Inputs(in));

    stage.OnWorldComplete(1);
    while (stage.RunNextJob()) {}
    stage.Update();
    ASSERT_TRUE(source.Inputs(in));
    EXPECT_EQ(48u, in.cellCount);
    ASSERT_NE(nullptr, in.seasonBaseline);
    ASSERT_NE(nullptr, in.neighbours);
    ASSERT_NE(nullptr, in.terrain);
    ASSERT_NE(nullptr, in.biomes);
    // The spin-up captured every week, so the baseline is the latched one: in [0, 1] and not all zero.
    float sum = 0.0f;
    for (uint32_t i = 0; i < in.cellCount; ++i)
    {
        EXPECT_GE(in.seasonBaseline[i], 0.0f);
        EXPECT_LE(in.seasonBaseline[i], 1.0f);
        sum += in.seasonBaseline[i];
    }
    EXPECT_GT(sum, 0.0f);
    EXPECT_EQ(stage.CommitCount(), source.Version());
    EXPECT_FALSE(source.StepRunning());
    stage.Stop();
}

namespace
{
class WeatherOverlayProbe : public CoW::WeatherModule
{
public:
    explicit WeatherOverlayProbe(const StringCRC& id) : CoW::WeatherModule(id) {}
    Dia::ApplicationFlow::StartResult CallStart() { return DoStart(); }
    Dia::ApplicationFlow::StopResult CallStop() { return DoStop(); }
    void CallConfigure(const char* json) { OnConfigure(json); }
};

struct ModuleOverlayRig
{
    ModuleOverlayRig()
        : harness(WsTest::Config("weather", 7, true))
        , module(StringCRC("WeatherModule"))
        , grid(8, 6)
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
        hosts.layerGrid = &grid.desc;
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
    WeatherOverlayProbe module;
    TestGrid grid;
    CellLayerRegistry registry;
    Dia::MessageBus::Bus bus;
    FakeWorldSource world;
    FakeHold hold;
};
}

TEST(WeatherOverlayModule, DetailsAndOverlayRegisterAfterTheWorldAndUnregisterInDoStop)
{
    ModuleOverlayRig rig;
    ASSERT_EQ(Dia::ApplicationFlow::StartResult::kReady, rig.module.CallStart());
    EXPECT_EQ(0u, rig.registry.Details().ProviderCount());
    EXPECT_EQ(0u, rig.registry.OverlayCount());
    rig.Announce(5);
    EXPECT_EQ(1u, rig.registry.Details().ProviderCountForGrid(&rig.grid.desc));
#ifdef DIA_DEBUG
    EXPECT_EQ(1u, rig.registry.OverlayCount());
    EXPECT_NE(nullptr, rig.registry.FindOverlay(StringCRC(CoW::World::LayerId(CoW::World::kWeather, "wind").c_str())));
#else
    EXPECT_EQ(0u, rig.registry.OverlayCount());   // AC 26: the overlay is compiled out of non-debug builds
#endif
    EXPECT_EQ(Dia::Observation::Health::HealthStatus::kOK, rig.module.GetStage().GetHealth().status);
    rig.Announce(6);   // a second world: replaced, never duplicated
    EXPECT_EQ(1u, rig.registry.Details().ProviderCount());
    EXPECT_EQ(10u, rig.registry.LayerCount());
    rig.module.CallStop();
    EXPECT_EQ(0u, rig.registry.Details().ProviderCount());
    EXPECT_EQ(0u, rig.registry.OverlayCount());
    EXPECT_EQ(0u, rig.registry.LayerCount());
}

namespace
{
struct NullProvider { void Build(uint32_t, CellDetailBuilder&) {} };
}

TEST(WeatherOverlayModule, ADetailProviderClashLogsAnErrorAndSetsDegradedNamingIt)
{
    ModuleOverlayRig rig;
    NullProvider squatter;
    ASSERT_EQ(Dia::CellLayers::CellDetailRegisterResult::Ok,
              rig.registry.Details().Register(&rig.grid.desc, WeatherCellDetails::kProviderName,
                                              fastdelegate::MakeDelegate(&squatter, &NullProvider::Build)));
    ASSERT_EQ(Dia::ApplicationFlow::StartResult::kReady, rig.module.CallStart());
    LogCapture log("WTH");
    rig.Announce(5);
    EXPECT_GE(log.Count(LogLevel::kError, "cell detail provider"), 1u);
    const Dia::Observation::Health::Health h = rig.module.GetStage().GetHealth();
    EXPECT_EQ(Dia::Observation::Health::HealthStatus::kDegraded, h.status);
    EXPECT_EQ(StringCRC(WeatherCellDetails::kProviderName), h.reason);
    rig.module.CallStop();
    rig.registry.Details().Unregister(&rig.grid.desc, WeatherCellDetails::kProviderName);
}

#ifdef DIA_DEBUG
TEST(WeatherOverlayModule, ADuplicateOverlayIdLogsAnErrorAndSetsDegradedNamingIt)
{
    ModuleOverlayRig rig;
    FakeSource source(48);
    CoW::WeatherDebug::WeatherWindOverlay squatter(source);
    ASSERT_TRUE(squatter.Register(rig.registry, &rig.grid.desc, CoW::Weather::WindOverlayConfig()));
    ASSERT_EQ(Dia::ApplicationFlow::StartResult::kReady, rig.module.CallStart());
    LogCapture log("WTH");
    rig.Announce(5);
    EXPECT_GE(log.Count(LogLevel::kError, "weather.wind"), 1u);
    const Dia::Observation::Health::Health h = rig.module.GetStage().GetHealth();
    EXPECT_EQ(Dia::Observation::Health::HealthStatus::kDegraded, h.status);
    EXPECT_EQ(StringCRC("weather.wind"), h.reason);
    rig.module.CallStop();
    squatter.Unregister();
}
#endif

TEST(WeatherOverlayModule, WindOverlayConfigIsReadFromTheConfigBlock)
{
    ModuleOverlayRig rig;
    rig.module.CallConfigure(R"({"wind_overlay":{"base_stride":2,"refine_low":0.1,"refine_high":0.6,"storm_pressure":0.4,"max_arrows":500}})");
    EXPECT_TRUE(rig.module.ConfigOk());
    EXPECT_TRUE(rig.module.WindOverlayConfigValid());
    const CoW::Weather::WindOverlayConfig& c = rig.module.GetWindOverlayConfig();
    EXPECT_EQ(2u, c.baseStride);
    EXPECT_FLOAT_EQ(0.1f, c.refineLow);
    EXPECT_FLOAT_EQ(0.6f, c.refineHigh);
    EXPECT_FLOAT_EQ(0.4f, c.stormPressure);
    EXPECT_EQ(500u, c.maxArrows);
}

TEST(WeatherOverlayModule, AnInvalidOverlayBlockWarnsNamingTheKeyUsesDefaultsAndDoesNotStopTheModule)
{
    ModuleOverlayRig rig;
    LogCapture log("WTH");
    rig.module.CallConfigure(R"({"wind_overlay":{"base_stride":0}})");
    EXPECT_TRUE(rig.module.ConfigOk());   // the module still starts
    EXPECT_FALSE(rig.module.WindOverlayConfigValid());
    EXPECT_EQ(CoW::Weather::WindOverlayConfig().baseStride, rig.module.GetWindOverlayConfig().baseStride);
    EXPECT_EQ(1u, log.Warnings("base_stride"));
    ASSERT_EQ(Dia::ApplicationFlow::StartResult::kReady, rig.module.CallStart());
    rig.module.CallStop();
}

TEST(WeatherOverlayModule, AbsentBlockMeansDefaults)
{
    ModuleOverlayRig rig;
    rig.module.CallConfigure(R"({"spinup_weeks":4})");
    EXPECT_TRUE(rig.module.WindOverlayConfigValid());
    EXPECT_EQ(CoW::Weather::WindOverlayConfig().maxArrows, rig.module.GetWindOverlayConfig().maxArrows);
}
