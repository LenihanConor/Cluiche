// Roadmap W1 part 2 (plan row 27b, AC 29): the wind overlay hosted by the shared Draoi HexWorldView through
// IHexWorldOverlay. DIA_DEBUG only, like the adapter.
#include <gtest/gtest.h>

#ifdef DIA_DEBUG

#include <cstring>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#include <World/Weather/WeatherModule.h>   // first: pulls WorldGenerationModule.h before windows.h
#include <World/Weather/Debug/WeatherWindHexOverlay.h>
#include <World/Weather/Debug/WeatherWindOverlay.h>
#include <Shared/WorldSimNames.h>

#include <DraoiHexWorld/Testing/FakeHexWorldFieldOffer.h>
#include <DraoiHexWorldView/HexWorldView.h>
#include <DiaCellLayers/Testing/CellLayerTestSupport.h>
#include <DiaCellLayers/Testing/FakeDebugDraw.h>
#include <DiaCellLayers/Testing/FakeMirrorRegistrar.h>

namespace
{
using CoW::WeatherDebug::IWeatherLayerSource;
using CoW::WeatherDebug::WeatherField;
using CoW::WeatherDebug::WeatherWindHexOverlay;
using CoW::WeatherDebug::WeatherWindOverlay;
using Dia::CellLayers::Testing::FakeDebugDraw;
using namespace Draoi::HexWorld;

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
    uint64_t Version() const override { return 1; }
    uint32_t n = 0;
    std::vector<float> data[CoW::WeatherDebug::kWeatherFieldCount];
};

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

struct DroppingDraw : public FakeDebugDraw
{
    uint32_t dropped = 0;
    uint32_t DroppedCount() const override { return dropped; }
};

Dia::SimTime::SimTimeContext Ctx()
{
    return Dia::SimTime::SimTimeContext{ Dia::Core::TimeAbsolute::Zero(), Dia::Core::TimeRelative::CreateFromSeconds(1.0f / 60.0f), 0, 1.0f, false };
}

CoW::Weather::WindOverlayConfig StrideOne()
{
    CoW::Weather::WindOverlayConfig c;
    c.baseStride = 1;
    return c;
}

// A view over one fake offer, hosting the adapter under test.
struct ViewRig
{
    FakeHexWorldFieldOffer sim{ { 4, 4 } };
    Dia::Graphics::CellFieldRegistry cellField;
    Dia::CellLayers::CellLayerRegistry registry{ nullptr, &Dia::CellLayers::Testing::FakePuIdFn };
    Dia::CellLayers::Testing::FakeMirrorRegistrar registrar;
    std::unique_ptr<HexWorldView> view;

    ViewRig()
    {
        Dia::CellLayers::Testing::FakePuId() = 1;
        HexWorldView::Deps d;
        d.registry = &registry;
        d.cellField = &cellField;
        d.registrar = &registrar;
        d.sources.push_back({ &sim, "Fake" });
        Json::Value cfg, field(Json::objectValue), fields(Json::arrayValue);
        field["id"] = "fake.height";
        fields.append(field);
        cfg["fields"] = fields;
        d.config = HexWorldViewConfig::LoadFromJson(cfg, "test_view.json", d.sources.data(),
            static_cast<uint32_t>(d.sources.size()), nullptr, HexWorldViewConfig::DefaultReservedKeys());
        d.defaultLayerId = "fake.height";
        d.windowSize = []() { return Dia::Maths::Vector2D(1280.0f, 720.0f); };
        d.getCamera = [](float& x, float& y, float& z) { x = 0; y = 0; z = 1; };
        d.setCamera = [](float, float, float) {};
        d.readInput = [](HexWorldView::InputSnapshot&) { return false; };
        view = std::make_unique<HexWorldView>(d);
        EXPECT_TRUE(view->Build());
    }
    void Frame(Dia::Core::IDebugDraw& draw) { view->Update(Ctx()); view->DebugLayer().Draw(draw); }
};

void PlantWind(FakeSource& source)
{
    source.Array(WeatherField::WindDirection)[5] = 1.0f;
    source.Array(WeatherField::WindSpeed)[5] = 0.6f;
    source.Array(WeatherField::WindDirection)[10] = 2.0f;
    source.Array(WeatherField::WindSpeed)[10] = 0.8f;
}
}

TEST(WeatherWindHexOverlay, IdLabelAndDefaultEnabled)
{
    FakeSource source(16);
    WeatherWindOverlay wind(source);
    WeatherWindHexOverlay hex(wind);
    EXPECT_STREQ(CoW::World::LayerId(CoW::World::kWeather, "wind").c_str(), hex.Id());
    EXPECT_STREQ("weather.wind", hex.Id());
    EXPECT_STREQ("Wind", hex.Label());
    EXPECT_TRUE(hex.DefaultEnabled());
}

TEST(WeatherWindHexOverlay, AvailableOnlyOnceBoundWithAMatchingWorld)
{
    TestGrid grid(4, 4);
    FakeSource source(0);
    WeatherWindOverlay wind(source);
    WeatherWindHexOverlay hex(wind);
    EXPECT_FALSE(hex.Available());                       // unbound
    wind.Bind(&grid.desc, StrideOne());
    EXPECT_FALSE(hex.Available());                       // bound, no cells
    source.SetCells(16);
    EXPECT_TRUE(hex.Available());
    source.SetCells(9);
    EXPECT_FALSE(hex.Available());                       // source no longer matches the grid
    source.SetCells(16);
    wind.SetEnabled(false);
    EXPECT_FALSE(hex.Available());                       // card toggle off is reported, not silent
}

TEST(WeatherWindHexOverlay, BindDoesNotNeedARegistryAndRegisterStillWorks)
{
    TestGrid grid(4, 4);
    FakeSource source(16);
    PlantWind(source);
    WeatherWindOverlay wind(source);
    wind.Bind(&grid.desc, StrideOne());
    EXPECT_FALSE(wind.IsRegistered());
    FakeDebugDraw draw;
    wind.Draw(draw, nullptr);
    EXPECT_EQ(6u, draw.lines.size());
}

TEST(WeatherWindHexOverlay, ViewDrawsThreeLinesPerPlanArrowOnlyWhenEnabledAndAvailable)
{
    TestGrid grid(4, 4);
    FakeSource source(16);
    PlantWind(source);
    WeatherWindOverlay wind(source);
    WeatherWindHexOverlay hex(wind);
    wind.Bind(&grid.desc, StrideOne());
    ViewRig r;
    ASSERT_TRUE(r.view->AddOverlay(&hex));
    EXPECT_EQ(1u, r.view->OverlayCount());

    FakeDebugDraw on;
    r.Frame(on);
    ASSERT_NE(nullptr, wind.Plan());
    ASSERT_EQ(2u, wind.Plan()->ArrowCount());
    EXPECT_EQ(3u * wind.Plan()->ArrowCount(), on.lines.size());

    ASSERT_TRUE(r.view->SetOverlayEnabled("weather.wind", false));
    FakeDebugDraw off;
    r.Frame(off);
    EXPECT_EQ(0u, off.lines.size());

    ASSERT_TRUE(r.view->SetOverlayEnabled("weather.wind", true));
    source.SetCells(0);   // weather loses its world: unavailable
    FakeDebugDraw gone;
    r.Frame(gone);
    EXPECT_EQ(0u, gone.lines.size());
}

TEST(WeatherWindHexOverlay, ViewSurfacesTheDrawDropCount)
{
    TestGrid grid(4, 4);
    FakeSource source(16);
    PlantWind(source);
    WeatherWindOverlay wind(source);
    WeatherWindHexOverlay hex(wind);
    wind.Bind(&grid.desc, StrideOne());
    ViewRig r;
    ASSERT_TRUE(r.view->AddOverlay(&hex));
    DroppingDraw capped;
    capped.dropped = 5;
    r.Frame(capped);
    EXPECT_EQ(5u, r.view->DroppedLineCount());
}

#endif // DIA_DEBUG
