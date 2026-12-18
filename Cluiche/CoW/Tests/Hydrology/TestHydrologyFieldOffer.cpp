// The hex world view is DIA_DEBUG only.
#ifdef DIA_DEBUG
// A5 hydrology-debug Task 20: HydrologyLayerSource (committed copy) and HydrologyFieldOffer (the eight hydro.<field>
// offers to the shared Draoi hex world view). Spec ACs 1 (re-expressed) and 33 (offer half).
#include <gtest/gtest.h>

#include <cstring>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#include <World/Hydrology/Debug/HydrologyFieldOffer.h>
#include <World/Hydrology/Debug/HydrologyLayerSource.h>
#include <Shared/WorldSimNames.h>

#include <DraoiHexWorld/Testing/BiomeTestRegistry.h>
#include <DraoiHexWorld/Testing/FakeHexWorldFieldOffer.h>
#include <DraoiHexWorldHydrology/HydrologyTypes.h>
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
using CoW::Hydrology::HydrologyField;
using CoW::Hydrology::HydrologyFieldOffer;
using CoW::Hydrology::HydrologyLayerSource;
using CoW::Hydrology::IHydrologyLayerSource;
using Dia::DeferredStep::Testing::LogCapture;
using Dia::Observation::Log::LogLevel;
using Draoi::HexWorld::Hydrology::HydrologyFields;
using Draoi::HexWorld::Hydrology::Passability;
using namespace Draoi::HexWorld;

const char* const kExpectedNames[8] = { "soil_moisture", "ground_water", "surface_water", "river_flow", "ice", "glacier", "flooded", "passability" };

// Distinct, recognisable values per array and cell.
HydrologyFields MakeFields(uint32_t n, float seed = 0.0f)
{
    HydrologyFields f;
    f.Resize(n);
    for (uint32_t i = 0; i < n; ++i)
    {
        const float c = static_cast<float>(i);
        f.soilMoisture[i] = seed + 0.10f + 0.001f * c;
        f.groundWater[i]  = seed + 0.20f + 0.001f * c;
        f.surfaceWater[i] = seed + 0.30f + 0.001f * c;
        f.riverFlow[i]    = seed + 0.40f + 0.001f * c;
        f.ice[i]          = seed + 0.50f + 0.001f * c;
        f.glacier[i]      = seed + 0.60f + 0.001f * c;
        f.flooded[i]      = static_cast<uint8_t>(i % 2);
        f.passability[i]  = static_cast<uint8_t>(i % 5);
    }
    return f;
}

std::string ReadShipped(const char* relative)
{
    const std::string path = Draoi::HexWorld::Testing::Detail::FindUpwards(relative, false);
    EXPECT_FALSE(path.empty()) << relative;
    return Draoi::HexWorld::Testing::Detail::ReadFileText(path);
}

Json::Value Parse(const std::string& text)
{
    Json::Value v;
    Json::CharReaderBuilder b;
    std::string errs;
    std::istringstream in(text);
    EXPECT_TRUE(Json::parseFromStream(b, in, &v, &errs)) << errs;
    return v;
}

Json::Value ShippedViewConfig() { return Parse(ReadShipped("Cluiche/Assets/CoW/Global/Hydrology/hydrology_view.json")); }

struct SchemaFixture
{
    SchemaFixture() : service(nullptr)
    {
        const std::string text = ReadShipped("Cluiche/Assets/CoW/Global/Hydrology/hydrology_layers.schema.json");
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

// A real HexWorldView over the hydrology offer, configured from the shipped hydrology_view.json (optionally edited).
struct Rig
{
    HydrologyLayerSource source;
    HydrologyFieldOffer offer{ source };
    SchemaFixture schema;
    Dia::Graphics::CellFieldRegistry cellField;
    Dia::CellLayers::CellLayerRegistry registry{ nullptr, &Dia::CellLayers::Testing::FakePuIdFn };
    Dia::CellLayers::Testing::FakeMirrorRegistrar registrar;
    Dia::CellLayers::Testing::FakeDebugDraw draw;
    float camX = 0, camY = 0, camZoom = 1;
    HexWorldViewConfigResult config;
    std::unique_ptr<HexWorldView> view;

    explicit Rig(Json::Value cfg, bool ready = true, bool build = true)
    {
        Dia::CellLayers::Testing::FakePuId() = 1;
        if (ready) { source.CaptureFrom(MakeFields(12)); }
        offer.SetDimensions({ 4, 3 });
        HexWorldView::Deps d;
        d.registry = &registry;
        d.cellField = &cellField;
        d.registrar = &registrar;
        d.schema = schema.service.get();
        d.sources.push_back({ &offer, "Hydrology" });
        d.config = HexWorldViewConfig::LoadFromJson(cfg, "hydrology_view.json", d.sources.data(),
            static_cast<uint32_t>(d.sources.size()), schema.service.get(), HexWorldViewConfig::DefaultReservedKeys());
        config = d.config;
        d.defaultLayerId = "hydro.river_flow";
        d.windowSize = []() { return Dia::Maths::Vector2D(1280.0f, 720.0f); };
        d.getCamera = [this](float& x, float& y, float& z) { x = camX; y = camY; z = camZoom; };
        d.setCamera = [this](float x, float y, float z) { camX = x; camY = y; camZoom = z; };
        d.readInput = [](HexWorldView::InputSnapshot&) { return false; };
        view = std::make_unique<HexWorldView>(d);
        if (build) { EXPECT_TRUE(view->Build()); }
    }
};
}

// ---- The source -----------------------------------------------------------------------------------------------------

TEST(HydrologyLayerSource, StartsEmptyWithNullFields)
{
    HydrologyLayerSource src;
    EXPECT_EQ(0u, src.CellCount());
    for (uint32_t i = 0; i < 8; ++i) { EXPECT_EQ(nullptr, src.Field(static_cast<HydrologyField>(i))); }
}

TEST(HydrologyLayerSource, CaptureCopiesTheSixFloatArraysExactly)
{
    const HydrologyFields f = MakeFields(9);
    HydrologyLayerSource src;
    src.CaptureFrom(f);
    ASSERT_EQ(9u, src.CellCount());
    for (uint32_t i = 0; i < 9; ++i)
    {
        EXPECT_EQ(f.soilMoisture[i], src.Field(HydrologyField::SoilMoisture)[i]);
        EXPECT_EQ(f.groundWater[i],  src.Field(HydrologyField::GroundWater)[i]);
        EXPECT_EQ(f.surfaceWater[i], src.Field(HydrologyField::SurfaceWater)[i]);
        EXPECT_EQ(f.riverFlow[i],    src.Field(HydrologyField::RiverFlow)[i]);
        EXPECT_EQ(f.ice[i],          src.Field(HydrologyField::Ice)[i]);
        EXPECT_EQ(f.glacier[i],      src.Field(HydrologyField::Glacier)[i]);
    }
}

TEST(HydrologyLayerSource, FloodedAndPassabilityAreConvertedToFloatAtCapture)
{
    HydrologyFields f = MakeFields(5);
    f.passability[4] = static_cast<uint8_t>(Passability::Frozen);
    HydrologyLayerSource src;
    src.CaptureFrom(f);
    const float* fl = src.Field(HydrologyField::Flooded);
    const float* pa = src.Field(HydrologyField::Passability);
    for (uint32_t i = 0; i < 5; ++i)
    {
        EXPECT_EQ(static_cast<float>(f.flooded[i]), fl[i]) << i;
        EXPECT_EQ(static_cast<float>(f.passability[i]), pa[i]) << i;
    }
    EXPECT_EQ(1.0f, fl[1]);
    EXPECT_EQ(4.0f, pa[4]);
}

TEST(HydrologyLayerSource, TheCopyIsDetachedFromLaterChangesToTheSimArrays)
{
    HydrologyFields f = MakeFields(4);
    HydrologyLayerSource src;
    src.CaptureFrom(f);
    const float before = src.Field(HydrologyField::RiverFlow)[2];
    f.riverFlow[2] = 99.0f;   // the sim's working set moves on; the reader keeps the last commit
    f.flooded[2] = 1;
    EXPECT_EQ(before, src.Field(HydrologyField::RiverFlow)[2]);
    EXPECT_EQ(0.0f, src.Field(HydrologyField::Flooded)[2]);
}

TEST(HydrologyLayerSource, VersionChangesOnCommitOnly)
{
    HydrologyLayerSource src;
    const uint64_t v0 = src.Version();
    EXPECT_EQ(v0, src.Version());
    EXPECT_EQ(nullptr, src.Field(HydrologyField::Ice));
    EXPECT_EQ(v0, src.Version());   // reading changes nothing
    src.CaptureFrom(MakeFields(6));
    const uint64_t v1 = src.Version();
    EXPECT_NE(v0, v1);
    (void)src.Field(HydrologyField::Glacier);
    EXPECT_EQ(v1, src.Version());
    src.CaptureFrom(MakeFields(6, 1.0f));
    EXPECT_NE(v1, src.Version());
    src.CaptureFrom(MakeFields(6), 777);
    EXPECT_EQ(777u, src.Version());
}

TEST(HydrologyLayerSource, ClearReturnsToNoWorld)
{
    HydrologyLayerSource src;
    src.CaptureFrom(MakeFields(6));
    const uint64_t v = src.Version();
    src.Clear();
    EXPECT_EQ(0u, src.CellCount());
    EXPECT_EQ(nullptr, src.Field(HydrologyField::SoilMoisture));
    EXPECT_NE(v, src.Version());
}

// ---- The offer ------------------------------------------------------------------------------------------------------

TEST(HydrologyFieldOffer, EightOffersWithHydroIdsGroupAndKinds)
{
    HydrologyLayerSource src;
    HydrologyFieldOffer offer(src);
    ASSERT_EQ(8u, offer.OfferCount());
    for (uint32_t i = 0; i < 8; ++i)
    {
        const FieldOffer o = offer.OfferAt(i);
        EXPECT_EQ(std::string("hydro.") + kExpectedNames[i], o.id) << i;
        EXPECT_EQ(std::string(CoW::World::LayerId(CoW::World::kHydro, kExpectedNames[i]).c_str()), o.id);
        EXPECT_STREQ("Hydrology", o.group);
        if (i == 7)
        {
            EXPECT_EQ(FieldKind::Categorical, o.kind);
            EXPECT_EQ(5u, o.categoryCount);
        }
        else
        {
            EXPECT_EQ(FieldKind::Continuous, o.kind) << o.id;
            EXPECT_EQ(0u, o.categoryCount) << o.id;
        }
    }
}

TEST(HydrologyFieldOffer, ReadReturnsExactlyTheCommittedArrays)
{
    const HydrologyFields f = MakeFields(7);
    HydrologyLayerSource src;
    src.CaptureFrom(f);
    HydrologyFieldOffer offer(src);
    for (uint32_t i = 0; i < 8; ++i)
    {
        const FieldOffer o = offer.OfferAt(i);
        std::vector<float> out(7, -1.0f);
        o.read(o.ctx, out.data(), 7);
        EXPECT_EQ(0, std::memcmp(src.Field(static_cast<HydrologyField>(i)), out.data(), sizeof(float) * 7)) << o.id;
    }
    // Spot-check against the sim's own arrays, including the conversions.
    std::vector<float> out(7);
    FieldOffer o = offer.OfferAt(3);   // river_flow
    o.read(o.ctx, out.data(), 7);
    for (uint32_t c = 0; c < 7; ++c) { EXPECT_EQ(f.riverFlow[c], out[c]); }
    o = offer.OfferAt(6);              // flooded
    o.read(o.ctx, out.data(), 7);
    for (uint32_t c = 0; c < 7; ++c) { EXPECT_EQ(static_cast<float>(f.flooded[c]), out[c]); }
    o = offer.OfferAt(7);              // passability
    o.read(o.ctx, out.data(), 7);
    for (uint32_t c = 0; c < 7; ++c) { EXPECT_EQ(static_cast<float>(f.passability[c]), out[c]); }
}

TEST(HydrologyFieldOffer, VersionChangesOnCommitOnly)
{
    HydrologyLayerSource src;
    src.CaptureFrom(MakeFields(3));
    HydrologyFieldOffer offer(src);
    const FieldOffer o = offer.OfferAt(2);
    const uint64_t v = o.version(o.ctx);
    EXPECT_EQ(v, o.version(o.ctx));
    std::vector<float> out(3);
    o.read(o.ctx, out.data(), 3);
    EXPECT_EQ(v, o.version(o.ctx));
    src.CaptureFrom(MakeFields(3, 2.0f));
    EXPECT_NE(v, o.version(o.ctx));
}

TEST(HydrologyFieldOffer, CountMismatchWritesZerosWithoutOverrunAndLogsOnce)
{
    HydrologyLayerSource src;
    src.CaptureFrom(MakeFields(6));
    HydrologyFieldOffer offer(src);
    LogCapture log("HYD");
    const FieldOffer o = offer.OfferAt(0);
    std::vector<float> big(10 + 2, 5.0f);   // two guard floats past the asked count
    o.read(o.ctx, big.data(), 10);
    for (uint32_t i = 0; i < 10; ++i) { EXPECT_EQ(0.0f, big[i]); }
    EXPECT_EQ(5.0f, big[10]);
    EXPECT_EQ(5.0f, big[11]);
    std::vector<float> few(3, 5.0f);
    o.read(o.ctx, few.data(), 3);
    for (float f : few) { EXPECT_EQ(0.0f, f); }
    EXPECT_EQ(1u, log.Count(LogLevel::kWarning, "hydrology field offer"));
}

TEST(HydrologyFieldOffer, NoCellsWritesZerosSilently)
{
    HydrologyLayerSource src;
    HydrologyFieldOffer offer(src);
    LogCapture log("HYD");
    std::vector<float> out(4, 9.0f);
    const FieldOffer o = offer.OfferAt(2);
    o.read(o.ctx, out.data(), 4);
    for (float f : out) { EXPECT_EQ(0.0f, f); }
    EXPECT_EQ(0u, log.Count(LogLevel::kWarning));
}

TEST(HydrologyFieldOffer, NotReadyWithReasonUntilAWorldIsReady)
{
    HydrologyLayerSource src;
    HydrologyFieldOffer offer(src);
    Availability a = offer.GetAvailability();
    EXPECT_FALSE(a.ready);
    EXPECT_GT(std::strlen(a.reason), 0u);
    src.CaptureFrom(MakeFields(12));
    EXPECT_TRUE(offer.GetAvailability().ready);
    src.Clear();
    EXPECT_FALSE(offer.GetAvailability().ready);
}

TEST(HydrologyFieldOffer, AvailabilityOverrideReplacesTheDefaultRule)
{
    HydrologyLayerSource src;
    src.CaptureFrom(MakeFields(12));
    bool failing = false;
    HydrologyFieldOffer offer(src, [&failing]() { return failing ? Availability{ false, "hydrology failing" } : Availability{ true, "" }; });
    EXPECT_TRUE(offer.GetAvailability().ready);
    failing = true;
    EXPECT_FALSE(offer.GetAvailability().ready);
    EXPECT_STREQ("hydrology failing", offer.GetAvailability().reason);
}

TEST(HydrologyFieldOffer, RebindingToANewWorldRebindsWithoutADuplicateOffer)
{
    HydrologyLayerSource first, second;
    first.CaptureFrom(MakeFields(6));
    second.CaptureFrom(MakeFields(6, 5.0f));
    HydrologyFieldOffer offer(first);
    const uint64_t rev = offer.Revision();
    const FieldOffer before = offer.OfferAt(0);
    std::vector<float> out(6);
    before.read(before.ctx, out.data(), 6);
    EXPECT_EQ(first.Field(HydrologyField::SoilMoisture)[1], out[1]);

    offer.Rebind(second);
    EXPECT_EQ(8u, offer.OfferCount());
    EXPECT_NE(rev, offer.Revision());
    const FieldOffer after = offer.OfferAt(0);
    EXPECT_STREQ(before.id, after.id);
    EXPECT_EQ(before.ctx, after.ctx);   // same binding: one offer per field
    after.read(after.ctx, out.data(), 6);
    EXPECT_EQ(second.Field(HydrologyField::SoilMoisture)[1], out[1]);
    EXPECT_NE(first.Field(HydrologyField::SoilMoisture)[1], out[1]);
}

TEST(HydrologyFieldOffer, RevisionChangesWithANewGridAndDimensionsFollow)
{
    HydrologyLayerSource src;
    HydrologyFieldOffer offer(src);
    offer.SetDimensions({ 4, 3 });
    const uint64_t r0 = offer.Revision();
    EXPECT_EQ(4, offer.Dimensions().width);
    offer.SetDimensions({ 4, 3 });
    EXPECT_EQ(r0, offer.Revision());
    offer.SetDimensions({ 6, 2 });
    EXPECT_NE(r0, offer.Revision());
}

// ---- AC 33 offer half: the real view against the shipped config ---------------------------------------------------------

TEST(HydrologyFieldOffer, ViewRegistersTheEightConfigListedFieldsInOrder)
{
    Rig r(ShippedViewConfig());
    EXPECT_EQ(0u, r.config.ErrorCount());
    ASSERT_EQ(8u, r.config.layers.size());
    EXPECT_EQ(8u, r.view->LayerCount());
    std::vector<std::string> seen;
    r.view->ListLayers([&](const HexWorldView::LayerInfo& l) { seen.push_back(l.id); });
    ASSERT_EQ(8u, seen.size());
    EXPECT_EQ("hydro.river_flow", seen[0]);
    EXPECT_EQ("hydro.passability", seen[7]);
    EXPECT_TRUE(r.view->SetLayer("hydro.surface_water"));
}

TEST(HydrologyFieldOffer, ViewDoesNotRegisterAnOfferedFieldTheConfigOmits)
{
    Json::Value cfg = ShippedViewConfig();
    Json::Value trimmed(Json::arrayValue);
    for (const Json::Value& f : cfg["fields"]) { if (f["id"].asString() != "hydro.glacier") { trimmed.append(f); } }
    cfg["fields"] = trimmed;
    Rig r(cfg);
    EXPECT_EQ(7u, r.view->LayerCount());
    EXPECT_EQ(nullptr, r.config.FindLayer("hydro.glacier"));
    EXPECT_FALSE(r.view->SetLayer("hydro.glacier"));
}

TEST(HydrologyFieldOffer, AConfigIdNoOfferProvidesLogsOneErrorAndTheRestStillBuilds)
{
    Json::Value cfg = ShippedViewConfig();
    Json::Value bogus(Json::objectValue);
    bogus["id"] = "hydro.no_such_field";
    bogus["key"] = "ice";
    cfg["fields"].append(bogus);
    LogCapture log("HexWorld");
    Rig r(cfg);
    EXPECT_EQ(1u, r.config.Count(ViewConfigIssue::UnknownOfferId));
    EXPECT_EQ(1u, log.Count(LogLevel::kError, "hydro.no_such_field"));
    EXPECT_EQ(8u, r.view->LayerCount());
}

TEST(HydrologyFieldOffer, NotReadyLayersAreListedDisabledWithAReason)
{
    Rig r(ShippedViewConfig(), false);
    uint32_t seen = 0;
    r.view->ListLayers([&](const HexWorldView::LayerInfo& l)
    {
        ++seen;
        EXPECT_FALSE(l.enabled) << l.id;
        EXPECT_GT(std::strlen(l.reason), 0u) << l.id;
    });
    EXPECT_EQ(8u, seen);
    EXPECT_FALSE(r.view->SetLayer("hydro.ice"));
}

#endif // DIA_DEBUG
