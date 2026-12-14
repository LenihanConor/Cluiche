// The hex world view is DIA_DEBUG only.
#ifdef DIA_DEBUG
// Roadmap W1 part 1 (plan row 27a): weather offers its ten layers to the shared Draoi view, and the CoW config
// (Global/Weather/weather_view.json) picks which of them appear. Spec ACs 27 (config picks) and 28 (not ready).
#include <gtest/gtest.h>

#include <cstring>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#include <World/Weather/WeatherModule.h>   // first: pulls WorldGenerationModule.h before windows.h
#include <World/Weather/Debug/WeatherFieldOffer.h>
#include <World/Weather/Debug/WeatherLayerRegistration.h>
#include <Shared/WorldSimNames.h>

#include <DraoiHexWorld/Testing/BiomeTestRegistry.h>
#include <DraoiHexWorld/Testing/FakeHexWorldFieldOffer.h>
#include <DraoiHexWorldView/HexWorldView.h>
#include <DiaCellLayers/Testing/CellLayerTestSupport.h>
#include <DiaCellLayers/Testing/FakeDebugDraw.h>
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
using CoW::WeatherDebug::WeatherLayerRegistration;
using Dia::DeferredStep::Testing::LogCapture;
using Dia::Observation::Log::LogLevel;
using namespace Draoi::HexWorld;

class FakeSource : public IWeatherLayerSource
{
public:
    explicit FakeSource(uint32_t cells = 0) { SetCells(cells); }
    void SetCells(uint32_t cells)
    {
        n = cells;
        for (uint32_t f = 0; f < CoW::WeatherDebug::kWeatherFieldCount; ++f)
        {
            data[f].resize(cells);
            for (uint32_t i = 0; i < cells; ++i) { data[f][i] = static_cast<float>(f) + 0.001f * static_cast<float>(i); }
        }
    }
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

Json::Value Parse(const std::string& text)
{
    Json::Value v;
    Json::CharReaderBuilder b;
    std::string errs;
    std::istringstream in(text);
    EXPECT_TRUE(Json::parseFromStream(b, in, &v, &errs)) << errs;
    return v;
}

std::string ReadShipped(const char* relative)
{
    const std::string path = Draoi::HexWorld::Testing::Detail::FindUpwards(relative, false);
    EXPECT_FALSE(path.empty()) << relative;
    return Draoi::HexWorld::Testing::Detail::ReadFileText(path);
}

Json::Value ShippedViewConfig() { return Parse(ReadShipped("Cluiche/Assets/CoW/Global/Weather/weather_view.json")); }

struct SchemaFixture
{
    SchemaFixture() : service(nullptr)
    {
        const std::string text = ReadShipped("Cluiche/Assets/CoW/Global/Weather/weather_layers.schema.json");
        Dia::ValueSchema::LoadResult r = Dia::ValueSchema::ValueSchemaLoader::LoadFromText(text.c_str(), "fixture.json");
        EXPECT_TRUE(r.mOk);
        for (unsigned i = 0; i < r.mEntries.Size(); ++i) { registry.Register(r.mEntries[i]); }
        registry.Publish();
        service = std::make_unique<Dia::ValueSchema::ValueSchemaService>(registry);
    }
    Dia::ValueSchema::ValueSchemaRegistry registry;
    std::unique_ptr<Dia::ValueSchema::ValueSchemaService> service;
};

Dia::SimTime::SimTimeContext Ctx()
{
    return Dia::SimTime::SimTimeContext{ Dia::Core::TimeAbsolute::Zero(), Dia::Core::TimeRelative::CreateFromSeconds(1.0f / 60.0f), 0, 1.0f, false };
}

// A shared view over the weather offer (and optionally the fake terrain-like offer as source 0 and default layer).
struct Rig
{
    FakeSource source{ 12 };
    WeatherFieldOffer offer{ source };
    FakeHexWorldFieldOffer fake{ { 4, 3 } };
    SchemaFixture schema;
    Dia::Graphics::CellFieldRegistry cellField;
    Dia::CellLayers::CellLayerRegistry registry{ nullptr, &Dia::CellLayers::Testing::FakePuIdFn };
    Dia::CellLayers::Testing::FakeMirrorRegistrar registrar;
    Dia::CellLayers::Testing::FakeDebugDraw draw;
    HexWorldView::InputSnapshot input;
    float camX = 0, camY = 0, camZoom = 1;
    HexWorldViewConfigResult config;
    std::unique_ptr<HexWorldView> view;

    Rig(Json::Value cfg, bool withFake = false, bool build = true)
    {
        Dia::CellLayers::Testing::FakePuId() = 1;
        offer.SetDimensions({ 4, 3 });
        HexWorldView::Deps d;
        d.registry = &registry;
        d.cellField = &cellField;
        d.registrar = &registrar;
        d.schema = schema.service.get();
        if (withFake)
        {
            d.sources.push_back({ &fake, "Fake" });
            Json::Value first(Json::objectValue);
            first["id"] = "fake.height";
            Json::Value fields(Json::arrayValue);
            fields.append(first);
            for (const Json::Value& f : cfg["fields"]) { fields.append(f); }
            cfg["fields"] = fields;
        }
        d.sources.push_back({ &offer, "Weather" });
        d.config = HexWorldViewConfig::LoadFromJson(cfg, "weather_view.json", d.sources.data(),
            static_cast<uint32_t>(d.sources.size()), schema.service.get(), HexWorldViewConfig::DefaultReservedKeys());
        config = d.config;
        d.defaultLayerId = withFake ? "fake.height" : "weather.moisture";
        d.windowSize = []() { return Dia::Maths::Vector2D(1280.0f, 720.0f); };
        d.getCamera = [this](float& x, float& y, float& z) { x = camX; y = camY; z = camZoom; };
        d.setCamera = [this](float x, float y, float z) { camX = x; camY = y; camZoom = z; };
        d.readInput = [](HexWorldView::InputSnapshot&) { return false; };
        view = std::make_unique<HexWorldView>(d);
        if (build) { EXPECT_TRUE(view->Build()); }
    }
    void Frame() { view->Update(Ctx()); view->DebugLayer().Draw(draw); }
};
}

// ---- The offer ----------------------------------------------------------------------------------------------------

TEST(WeatherFieldOffer, ListsTheTenLayerIdsInLayerOrderAndReadsTheSourceBitExactly)
{
    FakeSource src(7);
    WeatherFieldOffer offer(src);
    ASSERT_EQ(10u, offer.OfferCount());
    for (uint32_t i = 0; i < 10; ++i)
    {
        const FieldOffer o = offer.OfferAt(i);
        const std::string expected = CoW::World::LayerId(CoW::World::kWeather, WeatherLayerRegistration::LayerName(i)).c_str();
        EXPECT_EQ(expected, o.id) << i;
        EXPECT_STREQ("Weather", o.group);
        EXPECT_EQ(FieldKind::Continuous, o.kind);
        EXPECT_EQ(0u, o.categoryCount);
        std::vector<float> out(7, -1.0f);
        o.read(o.ctx, out.data(), 7);
        const float* want = src.Field(WeatherLayerRegistration::LayerField(i));
        EXPECT_EQ(0, std::memcmp(want, out.data(), sizeof(float) * 7)) << o.id;
    }
}

TEST(WeatherFieldOffer, VersionTracksTheSourceVersion)
{
    FakeSource src(3);
    WeatherFieldOffer offer(src);
    const FieldOffer o = offer.OfferAt(4);
    EXPECT_EQ(1u, o.version(o.ctx));
    src.version = 42;
    EXPECT_EQ(42u, o.version(o.ctx));
}

TEST(WeatherFieldOffer, CountMismatchWritesZerosWithoutOverrunAndLogsOnce)
{
    FakeSource src(6);
    WeatherFieldOffer offer(src);
    LogCapture log("WTH");
    const FieldOffer o = offer.OfferAt(0);
    std::vector<float> big(10 + 2, 5.0f);   // two guard floats past the asked count
    o.read(o.ctx, big.data(), 10);
    for (uint32_t i = 0; i < 10; ++i) { EXPECT_EQ(0.0f, big[i]); }
    EXPECT_EQ(5.0f, big[10]);
    EXPECT_EQ(5.0f, big[11]);
    std::vector<float> few(3, 5.0f);
    o.read(o.ctx, few.data(), 3);
    for (float f : few) { EXPECT_EQ(0.0f, f); }
    EXPECT_EQ(1u, log.Count(LogLevel::kWarning, "weather field offer"));
}

TEST(WeatherFieldOffer, NoCellsWritesZerosSilently)
{
    FakeSource src(0);
    WeatherFieldOffer offer(src);
    LogCapture log("WTH");
    std::vector<float> out(4, 9.0f);
    const FieldOffer o = offer.OfferAt(2);
    o.read(o.ctx, out.data(), 4);
    for (float f : out) { EXPECT_EQ(0.0f, f); }
    EXPECT_EQ(0u, log.Count(LogLevel::kWarning));
}

TEST(WeatherFieldOffer, NotReadyWithReasonWhileThereAreNoCellsReadyOtherwise)
{
    FakeSource src(0);
    WeatherFieldOffer offer(src);
    Availability a = offer.GetAvailability();
    EXPECT_FALSE(a.ready);
    EXPECT_GT(std::strlen(a.reason), 0u);
    src.SetCells(12);
    a = offer.GetAvailability();
    EXPECT_TRUE(a.ready);
}

TEST(WeatherFieldOffer, AvailabilityOverrideReplacesTheDefaultRule)
{
    FakeSource src(12);
    bool failing = false;
    WeatherFieldOffer offer(src, [&failing]() { return failing ? Availability{ false, "weather failing" } : Availability{ true, "" }; });
    EXPECT_TRUE(offer.GetAvailability().ready);
    failing = true;
    EXPECT_FALSE(offer.GetAvailability().ready);
    EXPECT_STREQ("weather failing", offer.GetAvailability().reason);
}

TEST(WeatherFieldOffer, RevisionChangesWithANewGridAndDimensionsFollow)
{
    FakeSource src(12);
    WeatherFieldOffer offer(src);
    offer.SetDimensions({ 4, 3 });
    const uint64_t r0 = offer.Revision();
    EXPECT_EQ(4, offer.Dimensions().width);
    EXPECT_EQ(3, offer.Dimensions().height);
    offer.SetDimensions({ 4, 3 });
    EXPECT_EQ(r0, offer.Revision());   // same grid: no change
    offer.SetDimensions({ 6, 2 });
    EXPECT_NE(r0, offer.Revision());
    EXPECT_EQ(6, offer.Dimensions().width);
}

// ---- AC 27: config picks, the offer supplies ------------------------------------------------------------------------

TEST(WeatherViewConfig, EveryConfigFieldAppearsAsALayerInPickerOrder)
{
    Rig r(ShippedViewConfig());
    EXPECT_EQ(0u, r.config.ErrorCount());
    ASSERT_EQ(10u, r.config.layers.size());
    EXPECT_EQ(10u, r.view->LayerCount());
    EXPECT_EQ(10u, r.registry.LayerCount());
    std::vector<std::string> seen;
    r.view->ListLayers([&](const HexWorldView::LayerInfo& l) { seen.push_back(l.id); });
    ASSERT_EQ(10u, seen.size());
    for (uint32_t i = 0; i < 10; ++i)
    {
        EXPECT_EQ(std::string(CoW::World::LayerId(CoW::World::kWeather, WeatherLayerRegistration::LayerName(i)).c_str()), seen[i]);
    }
    EXPECT_TRUE(r.view->SetLayer("weather.temperature"));
}

TEST(WeatherViewConfig, AnOfferedFieldTheConfigOmitsIsNotALayer)
{
    Json::Value cfg = ShippedViewConfig();
    Json::Value trimmed(Json::arrayValue);
    for (const Json::Value& f : cfg["fields"])
    {
        if (f["id"].asString() != "weather.wind_north") { trimmed.append(f); }
    }
    cfg["fields"] = trimmed;
    Rig r(cfg);
    EXPECT_EQ(9u, r.view->LayerCount());
    EXPECT_EQ(9u, r.registry.LayerCount());
    EXPECT_EQ(nullptr, r.config.FindLayer("weather.wind_north"));
    EXPECT_FALSE(r.view->SetLayer("weather.wind_north"));
}

TEST(WeatherViewConfig, AConfigIdNoOfferProvidesLogsOneErrorAndTheRestStillBuilds)
{
    Json::Value cfg = ShippedViewConfig();
    Json::Value bogus(Json::objectValue);
    bogus["id"] = "weather.no_such_field";
    bogus["key"] = "moisture";
    cfg["fields"].append(bogus);
    LogCapture log("HexWorld");
    Rig r(cfg);
    EXPECT_EQ(1u, r.config.Count(ViewConfigIssue::UnknownOfferId));
    EXPECT_EQ(1u, log.Count(LogLevel::kError, "weather.no_such_field"));
    EXPECT_EQ(10u, r.view->LayerCount());
}

TEST(WeatherViewConfig, ShippedFileSetsTheTerrainMixDefaultAndPicksNoSidecarLessLayer)
{
    Rig r(ShippedViewConfig());
    EXPECT_TRUE(r.config.terrainShade);
    ASSERT_TRUE(r.config.tweakables.shadeStrength.present);
    EXPECT_FLOAT_EQ(0.35f, r.config.tweakables.shadeStrength.value);
    for (const HexWorldViewLayer& l : r.config.layers) { EXPECT_TRUE(l.fromSidecar) << l.id; }
}

// ---- AC 28: not ready keeps the layers listed but unavailable; the active layer falls back ----------------------------

TEST(WeatherViewConfig, NotReadyWeatherLayersAreListedDisabledWithAReason)
{
    Rig r(ShippedViewConfig(), false, false);
    r.source.SetCells(0);
    ASSERT_TRUE(r.view->Build());
    uint32_t seen = 0;
    r.view->ListLayers([&](const HexWorldView::LayerInfo& l)
    {
        ++seen;
        EXPECT_FALSE(l.enabled) << l.id;
        EXPECT_GT(std::strlen(l.reason), 0u) << l.id;
    });
    EXPECT_EQ(10u, seen);
    EXPECT_FALSE(r.view->SetLayer("weather.pressure"));
}

TEST(WeatherViewConfig, ActiveWeatherLayerFallsBackToTheDefaultOnceWhenWeatherStopsBeingReady)
{
    Rig r(ShippedViewConfig(), true);
    ASSERT_TRUE(r.view->SetLayer("weather.pressure"));
    r.Frame();
    EXPECT_STREQ("weather.pressure", r.view->ActiveLayer());
    r.source.SetCells(0);   // weather loses its world
    r.Frame();
    EXPECT_STREQ("fake.height", r.view->ActiveLayer());
    EXPECT_EQ(1u, r.view->FallbackCount());
    r.Frame();
    r.Frame();
    EXPECT_EQ(1u, r.view->FallbackCount());
}

#endif // DIA_DEBUG
