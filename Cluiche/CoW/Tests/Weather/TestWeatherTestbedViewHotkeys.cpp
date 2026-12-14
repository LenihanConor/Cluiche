// The hex world view is DIA_DEBUG only.
#ifdef DIA_DEBUG
// Roadmap W3 (stage-and-world plan row 14, AC 17): the WeatherTestbed layer picker over the shipped weather_view.json and the
// shipped cow.weather.layers sidecar. Hotkeys come from the sidecar (ui.hotkey), the view config adds none; Snow = K is the anchor.
// Click selection, off-map clear and the weather detail rows are covered by DraoiTests HexWorldViewSelection.* and
// WeatherDetailsInView.*; the boundary switch by WeatherTestbedCardSection.BoundarySwitchPostsModelCommandForBothValues and
// WeatherTestbedDebugWiring (visibleDay).
#include <gtest/gtest.h>

#include <map>
#include <memory>
#include <set>
#include <sstream>
#include <string>

#include <World/Weather/WeatherModule.h>   // first: pulls WorldGenerationModule.h before windows.h
#include <World/Weather/Debug/WeatherFieldOffer.h>

#include <DraoiHexWorld/Testing/BiomeTestRegistry.h>
#include <DraoiHexWorldView/HexWorldView.h>
#include <DiaCellLayers/Testing/CellLayerTestSupport.h>
#include <DiaCellLayers/Testing/FakeMirrorRegistrar.h>
#include <DiaDeferredStep/Testing/LogCapture.h>
#include <DiaValueSchema/ValueSchemaLoader.h>
#include <DiaValueSchema/ValueSchemaRegistry.h>
#include <DiaValueSchema/ValueSchemaService.h>

namespace
{
using CoW::WeatherDebug::IWeatherLayerSource;
using CoW::WeatherDebug::WeatherField;
using CoW::WeatherDebug::WeatherFieldOffer;
using Dia::DeferredStep::Testing::LogCapture;
using namespace Draoi::HexWorld;

class FakeSource : public IWeatherLayerSource
{
public:
    explicit FakeSource(uint32_t cells) { SetCells(cells); }
    void SetCells(uint32_t cells)
    {
        n = cells;
        for (std::vector<float>& v : data) { v.assign(cells, 0.5f); }
    }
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

std::string ReadShipped(const char* relative)
{
    const std::string path = Draoi::HexWorld::Testing::Detail::FindUpwards(relative, false);
    EXPECT_FALSE(path.empty()) << relative;
    return Draoi::HexWorld::Testing::Detail::ReadFileText(path);
}

Json::Value ShippedViewConfig()
{
    Json::Value v;
    Json::CharReaderBuilder b;
    std::string errs;
    std::istringstream in(ReadShipped("Cluiche/Assets/CoW/Global/Weather/weather_view.json"));
    EXPECT_TRUE(Json::parseFromStream(b, in, &v, &errs)) << errs;
    return v;
}

Dia::SimTime::SimTimeContext Ctx()
{
    return Dia::SimTime::SimTimeContext{ Dia::Core::TimeAbsolute::Zero(), Dia::Core::TimeRelative::CreateFromSeconds(1.0f / 60.0f), 0, 1.0f, false };
}

// The shipped sidecar and the shipped view config over the weather offer, as WeatherViewHost wires them (less the terrain base).
struct Rig
{
    explicit Rig(uint32_t cells = 12) : source(cells), offer(source), schemaService(nullptr)
    {
        Dia::CellLayers::Testing::FakePuId() = 1;
        const std::string text = ReadShipped("Cluiche/Assets/CoW/Global/Weather/weather_layers.schema.json");
        Dia::ValueSchema::LoadResult r = Dia::ValueSchema::ValueSchemaLoader::LoadFromText(text.c_str(), "fixture.json");
        EXPECT_TRUE(r.mOk);
        for (unsigned i = 0; i < r.mEntries.Size(); ++i) { schemaRegistry.Register(r.mEntries[i]); }
        schemaRegistry.Publish();
        schemaService = std::make_unique<Dia::ValueSchema::ValueSchemaService>(schemaRegistry);

        offer.SetDimensions({ 4, 3 });
        HexWorldView::Deps d;
        d.registry = &registry;
        d.cellField = &cellField;
        d.registrar = &registrar;
        d.schema = schemaService.get();
        d.sources.push_back({ &offer, "Weather" });
        d.config = HexWorldViewConfig::LoadFromJson(ShippedViewConfig(), "weather_view.json", d.sources.data(),
            static_cast<uint32_t>(d.sources.size()), schemaService.get(), HexWorldViewConfig::DefaultReservedKeys());
        config = d.config;
        d.defaultLayerId = "weather.moisture";
        d.windowSize = []() { return Dia::Maths::Vector2D(1280.0f, 720.0f); };
        d.getCamera = [](float& x, float& y, float& z) { x = 0; y = 0; z = 1; };
        d.setCamera = [](float, float, float) {};
        d.readInput = [](HexWorldView::InputSnapshot&) { return false; };
        view = std::make_unique<HexWorldView>(d);
        EXPECT_TRUE(view->Build());
    }
    ~Rig() { view->Teardown(); }

    std::map<std::string, std::string> Hotkeys() const
    {
        std::map<std::string, std::string> out;
        view->ListLayers([&out](const HexWorldView::LayerInfo& l) { out[l.id] = l.hotkey != nullptr ? l.hotkey : ""; });
        return out;
    }

    FakeSource source;
    WeatherFieldOffer offer;
    Dia::ValueSchema::ValueSchemaRegistry schemaRegistry;
    std::unique_ptr<Dia::ValueSchema::ValueSchemaService> schemaService;
    Dia::Graphics::CellFieldRegistry cellField;
    Dia::CellLayers::CellLayerRegistry registry{ nullptr, &Dia::CellLayers::Testing::FakePuIdFn };
    Dia::CellLayers::Testing::FakeMirrorRegistrar registrar;
    HexWorldViewConfigResult config;
    std::unique_ptr<HexWorldView> view;
};
}

TEST(WeatherTestbedViewHotkeys, TheLayerListCarriesTheSidecarHotkeysAndNoOthers)
{
    Rig r;
    const std::map<std::string, std::string> want = {
        { "weather.moisture", "m" },     { "weather.temperature", "t" }, { "weather.pressure", "p" },
        { "weather.precipitation", "r" }, { "weather.cloud_cover", "c" }, { "weather.snow_pack", "k" },
        { "weather.water_to_ground", "" }, { "weather.climate_offset", "" }, { "weather.wind_east", "" }, { "weather.wind_north", "" },
    };
    EXPECT_EQ(want, r.Hotkeys());
}

TEST(WeatherTestbedViewHotkeys, SnowIsK)
{
    Rig r;
    ASSERT_STREQ("weather.moisture", r.view->ActiveLayer());
    EXPECT_TRUE(r.view->OnHotkey("k"));
    EXPECT_STREQ("weather.snow_pack", r.view->ActiveLayer());
    EXPECT_TRUE(r.view->OnHotkey("m"));
    EXPECT_STREQ("weather.moisture", r.view->ActiveLayer());
    EXPECT_TRUE(r.view->OnHotkey("K"));   // case-insensitive
    EXPECT_STREQ("weather.snow_pack", r.view->ActiveLayer());
}

TEST(WeatherTestbedViewHotkeys, TheShippedConfigHasNoClashAndLogsNone)
{
    LogCapture log("HexWorld");
    Rig r;
    EXPECT_EQ(0u, r.config.ErrorCount());
    EXPECT_EQ(0u, r.config.Count(ViewConfigIssue::DuplicateHotkey));
    EXPECT_EQ(0u, r.config.Count(ViewConfigIssue::ReservedHotkey));
    EXPECT_EQ(0u, log.Warnings("hotkey"));
    std::set<std::string> seen;
    for (const auto& kv : r.Hotkeys())
    {
        if (!kv.second.empty()) { EXPECT_TRUE(seen.insert(kv.second).second) << kv.first << " repeats '" << kv.second << "'"; }
    }
    EXPECT_EQ(6u, seen.size());
}

TEST(WeatherTestbedViewHotkeys, HotkeysAreInertWhileWeatherHasNoCells)
{
    Rig r(0);
    const std::string before = r.view->ActiveLayer();
    EXPECT_FALSE(r.view->OnHotkey("k"));
    EXPECT_EQ(before, r.view->ActiveLayer());
}

TEST(WeatherTestbedViewHotkeys, AHotkeyKeyStillWorksAfterTheWeatherBecomesReady)
{
    Rig r(0);
    ASSERT_FALSE(r.view->OnHotkey("k"));
    r.source.SetCells(12);
    r.view->Update(Ctx());
    EXPECT_TRUE(r.view->OnHotkey("k"));
    EXPECT_STREQ("weather.snow_pack", r.view->ActiveLayer());
}

#endif // DIA_DEBUG
