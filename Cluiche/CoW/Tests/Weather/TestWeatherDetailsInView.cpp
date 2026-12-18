// The hex world view is DIA_DEBUG only.
#ifdef DIA_DEBUG
// Roadmap W1 part 3 (plan row 27c, AC 30): weather's per-cell detail rows appear in the selection block of the shared
// Draoi HexWorldView (HexWorld Viewer), not in the Weather card. The provider is handed to the view through
// WeatherCellDetails::AddTo.
#include <gtest/gtest.h>

#include <memory>
#include <string>
#include <vector>

#include <World/Weather/WeatherModule.h>   // first: pulls WorldGenerationModule.h before windows.h
#include <World/Weather/Debug/WeatherCellDetails.h>
#include <World/Weather/Debug/WeatherCellFields.h>
#include <World/Weather/Debug/WeatherDebugDomain.h>
#include <World/Weather/Debug/WeatherFieldOffer.h>

#include <DraoiHexWorldView/HexWorldView.h>
#include <DiaCellLayers/Testing/CellLayerTestSupport.h>
#include <DiaCellLayers/Testing/FakeMirrorRegistrar.h>
#include <DiaGeometry2D/Grid/HexTopology.h>

namespace
{
using Dia::CellLayers::CellDetailBuilder;
using Dia::CellLayers::CellDetailResult;
using CoW::WeatherDebug::IWeatherLayerSource;
using CoW::WeatherDebug::WeatherCellDetails;
using CoW::WeatherDebug::WeatherField;
using CoW::WeatherDebug::WeatherFieldOffer;
using namespace Draoi::HexWorld;

constexpr uint32_t kWidth = 4;
constexpr uint32_t kHeight = 3;
constexpr uint32_t kCells = kWidth * kHeight;

class FakeSource : public IWeatherLayerSource
{
public:
    FakeSource()
    {
        for (std::vector<float>& v : data) { v.assign(kCells, 0.25f); }
    }
    uint32_t CellCount() const override { return kCells; }
    const float* Field(WeatherField f) const override { return data[static_cast<uint32_t>(f)].data(); }
    uint64_t Version() const override { return 1; }
    std::vector<float> data[CoW::WeatherDebug::kWeatherFieldCount];
};

// A hand-built explain source over a 4x3 world.
class FakeExplain : public CoW::WeatherDebug::IWeatherExplainSource
{
public:
    FakeExplain()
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
            terrain.waterSource.Add(WaterSource::None);
            terrain.biome.Add(0);
            baseline.Add(0.5f);
        }
        neighbours.Reserve(kCells * 6);
        Dia::Geometry2D::HexTopology topo(static_cast<int>(kWidth), static_cast<int>(kHeight));
        for (uint32_t c = 0; c < kCells; ++c)
            for (uint32_t d = 0; d < 6; ++d) neighbours.Add(topo.NeighbourAt(c, d));
        committed.Resize(kCells);
    }
    bool Inputs(CoW::WeatherDebug::ExplainInputs& out) const override
    {
        out.terrain = &terrain;
        out.committed = &committed;
        out.neighbours = &neighbours[0u];
        out.seasonBaseline = &baseline[0u];
        out.orographicFactor = nullptr;
        out.cellCount = kCells;
        return true;
    }
    uint64_t Version() const override { return 1; }
    bool StepRunning() const override { return false; }

    Draoi::HexWorld::Weather::WeatherTerrain terrain;
    Draoi::HexWorld::Weather::WeatherFields committed;
    Dia::Core::Containers::DynamicArray<uint32_t> neighbours;
    Dia::Core::Containers::DynamicArray<float> baseline;
};

Dia::SimTime::SimTimeContext Ctx()
{
    return Dia::SimTime::SimTimeContext{ Dia::Core::TimeAbsolute::Zero(), Dia::Core::TimeRelative::CreateFromSeconds(1.0f / 60.0f), 0, 1.0f, false };
}

// A shared view over the weather offer, with the weather detail provider handed to it.
struct Rig
{
    FakeSource source;
    WeatherFieldOffer offer{ source };
    FakeExplain explain;
    CoW::WeatherDebug::WeatherCellFields binder{ source };
    WorldCellFields cellFields;
    WeatherCellDetails details{ explain, cellFields };
    Dia::Graphics::CellFieldRegistry cellField;
    Dia::CellLayers::CellLayerRegistry registry{ nullptr, &Dia::CellLayers::Testing::FakePuIdFn };
    Dia::CellLayers::Testing::FakeMirrorRegistrar registrar;
    std::unique_ptr<HexWorldView> view;

    explicit Rig(bool addProvider = true)
    {
        Dia::CellLayers::Testing::FakePuId() = 1;
        binder.Register(cellFields);
        offer.SetDimensions({ kWidth, kHeight });
        HexWorldView::Deps d;
        d.registry = &registry;
        d.cellField = &cellField;
        d.registrar = &registrar;
        d.sources.push_back({ &offer, "Weather" });
        Json::Value cfg, field(Json::objectValue), fields(Json::arrayValue);
        field["id"] = "weather.moisture";
        fields.append(field);
        cfg["fields"] = fields;
        d.config = HexWorldViewConfig::LoadFromJson(cfg, "weather_view.json", d.sources.data(),
            static_cast<uint32_t>(d.sources.size()), nullptr, HexWorldViewConfig::DefaultReservedKeys());
        d.defaultLayerId = "weather.moisture";
        d.windowSize = []() { return Dia::Maths::Vector2D(1280.0f, 720.0f); };
        d.getCamera = [](float& x, float& y, float& z) { x = 0; y = 0; z = 1; };
        d.setCamera = [](float, float, float) {};
        d.readInput = [](HexWorldView::InputSnapshot&) { return false; };
        view = std::make_unique<HexWorldView>(d);
        EXPECT_TRUE(view->Build());
        if (addProvider) { EXPECT_TRUE(details.AddTo(*view)); }
    }
    ~Rig() { view->Teardown(); }

    // The selection block as the viewer builds it: gated by ShouldRunProviders, then the registry's providers.
    // Returns false (and leaves `out` empty) when the gate says no.
    bool BuildSelection(CellDetailResult& out)
    {
        uint32_t cell = 0;
        if (!Dia::CellLayers::ShouldRunProviders(registry.SelectionView(&view->Grid().Desc()), true, cell)) { return false; }
        registry.Details().Build(&view->Grid().Desc(), cell, nullptr, out);
        return true;
    }
    // Rows in `r` that came from the weather provider (the "Committed" and "Derived" sections and what follows them).
    static uint32_t WeatherRows(const CellDetailResult& r)
    {
        uint32_t n = 0;
        bool inWeather = false;
        for (uint32_t i = 0; i < r.Count(); ++i)
        {
            const Dia::CellLayers::CellDetailRow& row = r.At(i);
            if (row.kind == Dia::CellLayers::CellDetailRowKind::Section)
            {
                const std::string title = row.label.AsCStr();
                inWeather = title == "Committed" || title == "Derived";
            }
            if (inWeather) { ++n; }
        }
        return n;
    }
};
}

TEST(WeatherDetailsInView, SelectingOneCellYieldsWeatherRowsWithinTheCap)   // AC 30, AC 11
{
    Rig rig;
    ASSERT_TRUE(rig.view->SelectCell(2, 1));
    CellDetailResult result;
    ASSERT_TRUE(rig.BuildSelection(result));
    const uint32_t rows = Rig::WeatherRows(result);
    EXPECT_EQ(2u + 10u + 8u, rows);                 // Committed section + 10 values, Derived section + 8 text rows
    EXPECT_LE(rows, CellDetailBuilder::kMaxRowsPerProvider);
    EXPECT_FALSE(result.Truncated());
}

TEST(WeatherDetailsInView, NoSelectionMeansTheGateRunsNoProvidersAndNoWeatherRows)
{
    Rig rig;
    CellDetailResult result;
    EXPECT_FALSE(rig.BuildSelection(result));
    EXPECT_EQ(0u, Rig::WeatherRows(result));
    rig.view->SelectCell(1, 1);
    rig.view->ClearSelection();
    EXPECT_FALSE(rig.BuildSelection(result));
    EXPECT_EQ(0u, Rig::WeatherRows(result));
}

TEST(WeatherDetailsInView, ACellIndexPastTheCellCountYieldsNoWeatherRows)
{
    Rig rig;
    CellDetailResult result;
    rig.registry.Details().Build(&rig.view->Grid().Desc(), kCells, nullptr, result);
    EXPECT_EQ(0u, Rig::WeatherRows(result));
    rig.registry.Details().Build(&rig.view->Grid().Desc(), kCells - 1, nullptr, result);
    EXPECT_GT(Rig::WeatherRows(result), 0u);        // the last real cell still has rows
}

TEST(WeatherDetailsInView, WithoutAddToTheViewShowsNoWeatherDetailRows)
{
    Rig rig(false);
    ASSERT_TRUE(rig.view->SelectCell(0, 0));
    CellDetailResult result;
    ASSERT_TRUE(rig.BuildSelection(result));
    EXPECT_EQ(0u, Rig::WeatherRows(result));
}

TEST(WeatherDetailsInView, ViewHostingRetiresTheCellLayerRegistryPathSoRowsAreNeverDoubled)
{
    Rig rig;
    EXPECT_TRUE(rig.details.IsViewHosted());
    // A later Register (the module's own wiring) must not add a second provider to the same selection block.
    EXPECT_TRUE(rig.details.Register(rig.registry, &rig.view->Grid().Desc()));
    EXPECT_FALSE(rig.details.IsRegistered());
    ASSERT_TRUE(rig.view->SelectCell(3, 2));
    CellDetailResult result;
    ASSERT_TRUE(rig.BuildSelection(result));
    EXPECT_EQ(2u + 10u + 8u, Rig::WeatherRows(result));

    // The other order: a registry registration made first (on any grid; the view's own "Weather" offer provider would already
    // refuse the same name on the view's grid) is retired by AddTo.
    Rig other(false);
    std::vector<float> centres(2u * kCells, 0.0f);
    Dia::Graphics::CellGridDesc legacyGrid;
    legacyGrid.width = kWidth;
    legacyGrid.height = kHeight;
    legacyGrid.cellSize = 6.0f;
    legacyGrid.centresXY = centres.data();
    ASSERT_TRUE(other.details.Register(other.registry, &legacyGrid));
    EXPECT_EQ(1u, other.registry.Details().ProviderCountForGrid(&legacyGrid));
    ASSERT_TRUE(other.details.AddTo(*other.view));
    EXPECT_FALSE(other.details.IsRegistered());
    EXPECT_EQ(0u, other.registry.Details().ProviderCountForGrid(&legacyGrid));
    ASSERT_TRUE(other.view->SelectCell(3, 2));
    CellDetailResult result2;
    ASSERT_TRUE(other.BuildSelection(result2));
    EXPECT_EQ(2u + 10u + 8u, Rig::WeatherRows(result2));
}

TEST(WeatherDetailsInView, TheWeatherCardCarriesNoDetailRows)
{
    CoW::WeatherDebug::WeatherDebugDomain domain;
    CoW::WeatherDebug::WeatherDebugStats stats;
    stats.cellCount = kCells;
    domain.SetStats(stats);
    Json::Value json;
    domain.GetJSONState(json);
    const std::string text = json.toStyledString();
    for (const char* absent : { "rows", "details", "Committed", "Derived", "Orographic", "Distance to water", "Baseline temperature" })
    {
        EXPECT_EQ(std::string::npos, text.find(absent)) << absent;
    }
}

#endif // DIA_DEBUG
