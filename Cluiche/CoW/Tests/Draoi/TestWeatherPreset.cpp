// A4 Weather Feature 6 (presets-and-regression.plan.md): weather preset types, loader, rejection table, shipped files.
#include <gtest/gtest.h>

#include <DiaCore/Json/external/json/json.h>
#include <DiaGeometry2D/Grid/HexTopology.h>
#include <DraoiHexWorld/CellSelector.h>
#include <DraoiHexWorld/WorldCellFields.h>
#include <DraoiHexWorldWeather/Testing/WeatherTestTerrains.h>
#include <DraoiHexWorldWeather/WeatherPreset.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace
{
    using Dia::Core::StringCRC;
    using Draoi::HexWorld::FieldReader;
    using Draoi::HexWorld::SelectorError;
    using Draoi::HexWorld::WorldCellFields;
    using namespace Draoi::HexWorld::Weather;

    Json::Value Parse(const std::string& text)
    {
        Json::Value v;
        Json::Reader reader;
        EXPECT_TRUE(reader.parse(text, v)) << text;
        return v;
    }

    // Covers every clause: a derived field, selectors over terrain and derived, and all four forcing shapes.
    const char* kBase = R"({
      "format": "cow.weather_preset",
      "version": 1,
      "name": "unit_preset",
      "season": "Autumn",
      "derived": {
        "dist_water": { "distance": { "from": "water" } }
      },
      "selectors": {
        "water": { "op": "!=", "slot": "terrain", "field": "water_source", "value": 0 },
        "high":  { "op": ">=", "slot": "terrain", "field": "elevation", "value": 0.6 },
        "near":  { "op": "<=", "slot": "derived", "field": "dist_water", "value": 3 }
      },
      "fills": [
        { "field": "moisture",        "value": 0.8, "where": "near" },
        { "field": "pressureAnomaly", "value": -0.25, "where": "all" },
        { "field": "windDirection",   "value": 3.0, "where": "high" }
      ],
      "forcings": [
        { "kind": "PressureHold", "where": "near", "value": 0.2, "weeks": 6 },
        { "kind": "WindOverride", "where": "high", "angleDegrees": 270, "speed": 0.7, "weeks": 0 },
        { "kind": "WindOverride", "where": "near", "direction": "inland",  "speed": 0.5, "weeks": 4 },
        { "kind": "WindOverride", "where": "near", "direction": "seaward", "speed": 0.5, "weeks": 4 }
      ],
      "parameters": { "solar.cloud_decay": 0.3 }
    })";

    WeatherPreset Sentinel()
    {
        WeatherPreset p;
        p.name.SetText("sentinel");
        p.season = Season::Winter;
        PresetFill fill;
        fill.field = WeatherField::SnowPack;
        fill.value = 0.5f;
        p.fills.Reserve(1);   // DynamicArray does not grow on Add
        p.fills.Add(fill);
        return p;
    }

    void ExpectUntouched(const WeatherPreset& p)
    {
        EXPECT_STREQ("sentinel", p.name.AsCStr());
        EXPECT_EQ(Season::Winter, p.season);
        ASSERT_EQ(1u, p.fills.Size());
        EXPECT_EQ(WeatherField::SnowPack, p.fills[0u].field);
        EXPECT_EQ(0u, p.forcings.Size());
        EXPECT_EQ(1u, p.selectors.SelectorCount());   // only the predefined `all`
        EXPECT_TRUE(p.parameters.isNull());
    }

    // Offending key must appear in the error key or reason.
    ::testing::AssertionResult Names(const PresetError& err, const char* needle)
    {
        if (std::strstr(err.key.AsCStr(), needle) || std::strstr(err.reason.AsCStr(), needle))
            return ::testing::AssertionSuccess();
        return ::testing::AssertionFailure() << "'" << needle << "' not in key '" << err.key.AsCStr() << "' / reason '"
                                              << err.reason.AsCStr() << "'";
    }

    // ---- loading shipped files ---------------------------------------------------------------------------------

    std::string FindShippedFile(const char* relative)
    {
        std::error_code ec;
        std::filesystem::path dir = std::filesystem::absolute(std::filesystem::path(__FILE__), ec).parent_path();
        while (!dir.empty())
        {
            const std::filesystem::path candidate = dir / "Cluiche/Assets/CoW" / relative;
            if (std::filesystem::is_regular_file(candidate, ec)) { return candidate.string(); }
            const std::filesystem::path parent = dir.parent_path();
            if (parent == dir) { break; }
            dir = parent;
        }
        return {};
    }

    bool ReadJsonFile(const char* relative, Json::Value& out, std::string& path)
    {
        path = FindShippedFile(relative);
        std::ifstream in(path, std::ios::binary);
        if (path.empty() || !in.good()) return false;
        std::stringstream ss;
        ss << in.rdbuf();
        Json::Reader reader;
        return reader.parse(ss.str(), out);
    }

    float ArrayFloat(const void* ctx, uint32_t cell) { return static_cast<const float*>(ctx)[cell]; }

    const char* const kShipped[] = { "coastal_storm", "rain_shadow", "winter_snow", "spring_melt", "drought" };
}

// ---- valid path -----------------------------------------------------------------------------------------------

TEST(WeatherPresetLoad, ValidDocumentLoadsEveryPart)
{
    WeatherPreset p;
    PresetError err;
    ASSERT_TRUE(LoadWeatherPreset(Parse(kBase), p, err)) << err.key.AsCStr() << ": " << err.reason.AsCStr();

    EXPECT_STREQ("unit_preset", p.name.AsCStr());
    EXPECT_EQ(Season::Autumn, p.season);

    // `all` plus the three declared selectors; one derived field.
    EXPECT_EQ(4u, p.selectors.SelectorCount());
    EXPECT_EQ(1u, p.selectors.DerivedCount());
    EXPECT_GE(p.selectors.FindSelector(StringCRC("near")), 1);

    ASSERT_EQ(3u, p.fills.Size());
    EXPECT_EQ(WeatherField::Moisture, p.fills[0u].field);
    EXPECT_FLOAT_EQ(0.8f, p.fills[0u].value);
    EXPECT_EQ(static_cast<uint32_t>(p.selectors.FindSelector(StringCRC("near"))), p.fills[0u].selector);
    EXPECT_STREQ("near", p.fills[0u].selectorName.AsCStr());
    EXPECT_EQ(WeatherField::PressureAnomaly, p.fills[1u].field);
    EXPECT_FLOAT_EQ(-0.25f, p.fills[1u].value);
    EXPECT_EQ(0u, p.fills[1u].selector);   // `all`
    EXPECT_EQ(WeatherField::WindDirection, p.fills[2u].field);

    ASSERT_EQ(4u, p.forcings.Size());
    EXPECT_EQ(ForcingKind::PressureHold, p.forcings[0u].kind);
    EXPECT_FLOAT_EQ(0.2f, p.forcings[0u].value);
    EXPECT_EQ(6u, p.forcings[0u].weeks);

    EXPECT_EQ(ForcingKind::WindOverride, p.forcings[1u].kind);
    EXPECT_EQ(WindDirectionSpec::Absolute, p.forcings[1u].direction);
    EXPECT_NEAR(4.71238898f, p.forcings[1u].angleRadians, 1e-5f);   // 270 degrees
    EXPECT_FLOAT_EQ(0.7f, p.forcings[1u].speed);
    EXPECT_EQ(0u, p.forcings[1u].weeks);

    EXPECT_EQ(WindDirectionSpec::Inland, p.forcings[2u].direction);
    EXPECT_EQ(4u, p.forcings[2u].weeks);
    EXPECT_EQ(WindDirectionSpec::Seaward, p.forcings[3u].direction);

    ASSERT_TRUE(p.parameters.isObject());
    EXPECT_NEAR(0.3, p.parameters["solar.cloud_decay"].asDouble(), 1e-9);
}

TEST(WeatherPresetLoad, NegativeAndLargeAnglesWrapIntoZeroToTwoPi)
{
    Json::Value doc = Parse(kBase);
    doc["forcings"][1u]["angleDegrees"] = -90;
    doc["forcings"][2u]["direction"] = "inland";
    WeatherPreset p;
    PresetError err;
    ASSERT_TRUE(LoadWeatherPreset(doc, p, err));
    EXPECT_NEAR(4.71238898f, p.forcings[1u].angleRadians, 1e-5f);   // -90 == 270

    doc["forcings"][1u]["angleDegrees"] = 450;
    WeatherPreset q;
    ASSERT_TRUE(LoadWeatherPreset(doc, q, err));
    EXPECT_NEAR(1.57079633f, q.forcings[1u].angleRadians, 1e-5f);   // 450 == 90
}

TEST(WeatherPresetLoad, OptionalBlocksMayBeOmitted)
{
    Json::Value doc = Parse(kBase);
    doc.removeMember("fills");
    doc.removeMember("forcings");
    doc.removeMember("parameters");
    doc.removeMember("derived");
    doc.removeMember("selectors");
    WeatherPreset p;
    PresetError err;
    ASSERT_TRUE(LoadWeatherPreset(doc, p, err)) << err.reason.AsCStr();
    EXPECT_EQ(0u, p.fills.Size());
    EXPECT_EQ(0u, p.forcings.Size());
    EXPECT_EQ(1u, p.selectors.SelectorCount());
    EXPECT_TRUE(p.parameters.isNull());
}

TEST(WeatherPresetLoad, EverySeasonAndForcingKindParses)
{
    const char* seasons[] = { "Spring", "Summer", "Autumn", "Winter" };
    for (uint32_t i = 0; i < 4; ++i)
    {
        Json::Value doc = Parse(kBase);
        doc["season"] = seasons[i];
        WeatherPreset p;
        PresetError err;
        ASSERT_TRUE(LoadWeatherPreset(doc, p, err)) << seasons[i];
        EXPECT_EQ(static_cast<Season>(i), p.season);
    }
    const struct { const char* name; ForcingKind kind; } kinds[] = {
        { "PressureHold", ForcingKind::PressureHold }, { "MoistureHold", ForcingKind::MoistureHold }, { "Rain", ForcingKind::Rain } };
    for (const auto& k : kinds)
    {
        Json::Value doc = Parse(kBase);
        doc["forcings"][0u]["kind"] = k.name;
        WeatherPreset p;
        PresetError err;
        ASSERT_TRUE(LoadWeatherPreset(doc, p, err)) << k.name << ": " << err.reason.AsCStr();
        EXPECT_EQ(k.kind, p.forcings[0u].kind);
    }
}

TEST(WeatherPresetLoad, FillRangesAreInclusiveAndPerField)
{
    struct Case { const char* field; double value; bool ok; };
    const Case cases[] = {
        { "moisture", 0.0, true },        { "moisture", 1.0, true },        { "moisture", -0.01, false },
        { "pressureAnomaly", -0.5, true }, { "pressureAnomaly", 0.5, true }, { "pressureAnomaly", 0.51, false },
        { "pressureAnomaly", -0.51, false },
        { "windDirection", 0.0, true },   { "windDirection", 6.28, true },  { "windDirection", 6.2832, false },
        { "windDirection", -0.1, false },
        { "waterToGround", 2.0, true },   { "waterToGround", 2.1, false },
    };
    for (const Case& c : cases)
    {
        Json::Value doc = Parse(kBase);
        doc["fills"][0u]["field"] = c.field;
        doc["fills"][0u]["value"] = c.value;
        WeatherPreset p;
        PresetError err;
        EXPECT_EQ(c.ok, LoadWeatherPreset(doc, p, err)) << c.field << " = " << c.value;
        if (!c.ok) EXPECT_TRUE(Names(err, "fills[0].value"));
    }
}

TEST(WeatherPresetLoad, AllTenFieldNamesAreRecognised)
{
    const char* names[] = { "moisture", "temperature", "pressure", "windDirection", "windSpeed", "precipitation",
                            "cloudCover", "waterToGround", "snowPack", "pressureAnomaly" };
    for (uint32_t i = 0; i < kWeatherFieldCount; ++i)
    {
        EXPECT_STREQ(names[i], WeatherFieldName(static_cast<WeatherField>(i)));
        Json::Value doc = Parse(kBase);
        doc["fills"][0u]["field"] = names[i];
        doc["fills"][0u]["value"] = 0.1;
        WeatherPreset p;
        PresetError err;
        EXPECT_TRUE(LoadWeatherPreset(doc, p, err)) << names[i] << ": " << err.reason.AsCStr();
    }
}

TEST(WeatherPresetLoad, ExplicitFieldContextOverloadValidatesAgainstIt)
{
    // A context that lacks terrain.water_source rejects a preset selecting on it.
    WorldCellFields fields;
    FieldReader zero{};
    zero.getFloat = [](const void*, uint32_t) { return 0.0f; };
    fields.Register(StringCRC("terrain"), StringCRC("elevation"), zero);
    WeatherPreset p;
    PresetError err;
    EXPECT_FALSE(LoadWeatherPreset(Parse(kBase), fields, p, err));
    EXPECT_TRUE(Names(err, "selectors.water"));

    RegisterPresetFieldVocabulary(fields);
    EXPECT_TRUE(LoadWeatherPreset(Parse(kBase), fields, p, err)) << err.reason.AsCStr();
}

// ---- rejection table ------------------------------------------------------------------------------------------

namespace
{
    struct Rejection
    {
        const char* label;
        std::function<void(Json::Value&)> edit;
        const char* key;        // must appear in the error key or reason
        const char* reasonPart; // optional extra substring of the reason (nullptr = none)
    };

    std::vector<Rejection> Rejections()
    {
        std::vector<Rejection> r;
        r.push_back({ "unknown top-level key", [](Json::Value& d) { d["bogus"] = 1; }, "bogus", nullptr });
        r.push_back({ "unknown key in a fill", [](Json::Value& d) { d["fills"][0u]["extra"] = 1; }, "fills[0].extra", nullptr });
        r.push_back({ "unknown key in a forcing", [](Json::Value& d) { d["forcings"][2u]["extra"] = 1; }, "forcings[2].extra", nullptr });
        r.push_back({ "selector with unknown field", [](Json::Value& d) { d["selectors"]["high"]["field"] = "nope"; }, "selectors.high", nullptr });
        r.push_back({ "selector with unknown slot", [](Json::Value& d) { d["selectors"]["high"]["slot"] = "nowhere"; }, "selectors.high", nullptr });
        r.push_back({ "fill names an unknown selector", [](Json::Value& d) { d["fills"][0u]["where"] = "ghost"; }, "fills[0].where", "ghost" });
        r.push_back({ "forcing names an unknown selector", [](Json::Value& d) { d["forcings"][1u]["where"] = "ghost"; }, "forcings[1].where", "ghost" });
        r.push_back({ "derived-field cycle", [](Json::Value& d)
            {
                d["derived"]["da"] = Parse(R"({ "distance": { "from": "sa" } })");
                d["derived"]["db"] = Parse(R"({ "distance": { "from": "sb" } })");
                d["selectors"]["sa"] = Parse(R"({ "op": "<=", "slot": "derived", "field": "db", "value": 3 })");
                d["selectors"]["sb"] = Parse(R"({ "op": "<=", "slot": "derived", "field": "da", "value": 3 })");
            }, "derived.", "cycle" });
        r.push_back({ "fill value above range", [](Json::Value& d) { d["fills"][0u]["value"] = 1.5; }, "fills[0].value", nullptr });
        r.push_back({ "fill value below range", [](Json::Value& d) { d["fills"][1u]["value"] = -0.6; }, "fills[1].value", nullptr });
        r.push_back({ "windDirection fill at 2pi", [](Json::Value& d) { d["fills"][2u]["value"] = 6.2831854; }, "fills[2].value", nullptr });
        r.push_back({ "fill value not a number", [](Json::Value& d) { d["fills"][0u]["value"] = "high"; }, "fills[0].value", nullptr });
        r.push_back({ "unknown fill field", [](Json::Value& d) { d["fills"][0u]["field"] = "humidity"; }, "fills[0].field", "humidity" });
        r.push_back({ "fill missing where", [](Json::Value& d) { d["fills"][0u].removeMember("where"); }, "fills[0].where", nullptr });
        r.push_back({ "unknown forcing kind", [](Json::Value& d) { d["forcings"][0u]["kind"] = "Hail"; }, "forcings[0].kind", "Hail" });
        r.push_back({ "wrong format", [](Json::Value& d) { d["format"] = "cow.weather_params"; }, "format", nullptr });
        r.push_back({ "missing format", [](Json::Value& d) { d.removeMember("format"); }, "format", nullptr });
        r.push_back({ "wrong version", [](Json::Value& d) { d["version"] = 2; }, "version", nullptr });
        r.push_back({ "weeks missing on a non-wind forcing", [](Json::Value& d) { d["forcings"][0u].removeMember("weeks"); }, "forcings[0].weeks", nullptr });
        r.push_back({ "weeks 0 on a non-wind forcing", [](Json::Value& d) { d["forcings"][0u]["weeks"] = 0; }, "forcings[0].weeks", nullptr });
        r.push_back({ "negative weeks", [](Json::Value& d) { d["forcings"][1u]["weeks"] = -1; }, "forcings[1].weeks", nullptr });
        r.push_back({ "fractional weeks", [](Json::Value& d) { d["forcings"][0u]["weeks"] = 2.5; }, "forcings[0].weeks", nullptr });
        r.push_back({ "wind override with both angleDegrees and direction", [](Json::Value& d) { d["forcings"][1u]["direction"] = "inland"; }, "direction", "not both" });
        r.push_back({ "wind override with neither", [](Json::Value& d) { d["forcings"][1u].removeMember("angleDegrees"); }, "forcings[1].direction", "angleDegrees or direction" });
        r.push_back({ "wind direction other than inland/seaward", [](Json::Value& d) { d["forcings"][2u]["direction"] = "north"; }, "forcings[2].direction", "north" });
        r.push_back({ "wind override speed out of range", [](Json::Value& d) { d["forcings"][1u]["speed"] = 1.5; }, "forcings[1].speed", nullptr });
        r.push_back({ "wind override missing speed", [](Json::Value& d) { d["forcings"][1u].removeMember("speed"); }, "forcings[1].speed", nullptr });
        r.push_back({ "wind override with a value", [](Json::Value& d) { d["forcings"][1u]["value"] = 0.5; }, "forcings[1].value", nullptr });
        r.push_back({ "angle on a non-wind forcing", [](Json::Value& d) { d["forcings"][0u]["angleDegrees"] = 10; }, "forcings[0].angleDegrees", nullptr });
        r.push_back({ "non-wind forcing missing value", [](Json::Value& d) { d["forcings"][0u].removeMember("value"); }, "forcings[0].value", nullptr });
        r.push_back({ "non-wind forcing value out of range", [](Json::Value& d) { d["forcings"][0u]["value"] = 1.2; }, "forcings[0].value", nullptr });
        r.push_back({ "climate not an object", [](Json::Value& d) { d["climate"] = 3; }, "climate", nullptr });
        r.push_back({ "climate unknown key", [](Json::Value& d) { d["climate"] = Parse(R"({ "bogus": 1 })"); }, "climate.bogus", nullptr });
        r.push_back({ "climate cycles not an object", [](Json::Value& d) { d["climate"] = Parse(R"({ "cycles": [] })"); }, "climate.cycles", nullptr });
        r.push_back({ "climate cycle entry not an object", [](Json::Value& d) { d["climate"] = Parse(R"({ "cycles": { "enso": 1 } })"); }, "climate.cycles.enso", nullptr });
        r.push_back({ "climate cycle unknown key", [](Json::Value& d) { d["climate"] = Parse(R"({ "cycles": { "enso": { "bogus": 1 } } })"); }, "climate.cycles.enso.bogus", nullptr });
        r.push_back({ "climate enabled not a bool", [](Json::Value& d) { d["climate"] = Parse(R"({ "cycles": { "enso": { "enabled": 1 } } })"); }, "climate.cycles.enso.enabled", nullptr });
        r.push_back({ "climate pinned negative", [](Json::Value& d) { d["climate"] = Parse(R"({ "cycles": { "enso": { "pinned_phase_days": -1 } } })"); }, "climate.cycles.enso.pinned_phase_days", nullptr });
        r.push_back({ "climate pinned fractional", [](Json::Value& d) { d["climate"] = Parse(R"({ "cycles": { "enso": { "pinned_phase_days": 2.5 } } })"); }, "climate.cycles.enso.pinned_phase_days", nullptr });
        r.push_back({ "climate pinned too large", [](Json::Value& d) { d["climate"] = Parse(R"({ "cycles": { "enso": { "pinned_phase_days": 5000000000 } } })"); }, "climate.cycles.enso.pinned_phase_days", nullptr });
        r.push_back({ "climate cycle id too long", [](Json::Value& d) { d["climate"] = Parse(R"({ "cycles": { "abcdefghijklmnopqrstuvwxyz0123456": {} } })"); }, "climate.cycles.", nullptr });
        r.push_back({ "parameters not an object", [](Json::Value& d) { d["parameters"] = 3; }, "parameters", nullptr });
        r.push_back({ "unknown season", [](Json::Value& d) { d["season"] = "Monsoon"; }, "season", "Monsoon" });
        r.push_back({ "lower-case season", [](Json::Value& d) { d["season"] = "autumn"; }, "season", nullptr });
        r.push_back({ "empty name", [](Json::Value& d) { d["name"] = ""; }, "name", nullptr });
        r.push_back({ "fills not an array", [](Json::Value& d) { d["fills"] = Parse("{}"); }, "fills", nullptr });
        r.push_back({ "forcings not an array", [](Json::Value& d) { d["forcings"] = 1; }, "forcings", nullptr });
        return r;
    }
}

TEST(WeatherPresetLoad, RejectionTableNamesTheOffendingKeyAndLeavesOutputUntouched)
{
    for (const Rejection& row : Rejections())
    {
        SCOPED_TRACE(row.label);
        Json::Value doc = Parse(kBase);
        row.edit(doc);

        WeatherPreset out = Sentinel();
        PresetError err;
        EXPECT_FALSE(LoadWeatherPreset(doc, out, err));
        EXPECT_TRUE(Names(err, row.key));
        if (row.reasonPart) EXPECT_NE(nullptr, std::strstr(err.reason.AsCStr(), row.reasonPart)) << err.reason.AsCStr();
        ExpectUntouched(out);
    }
}

TEST(WeatherPresetLoad, ValidClimateBlockLoadsEntriesInFileOrder)
{
    Json::Value doc = Parse(kBase);
    doc["climate"] = Parse(R"({ "cycles": { "oscillation_4y": { "enabled": false }, "ice_age_40y": { "pinned_phase_days": 364 }, "x": {} } })");
    WeatherPreset out;
    PresetError err;
    ASSERT_TRUE(LoadWeatherPreset(doc, out, err)) << err.key.AsCStr() << ": " << err.reason.AsCStr();
    EXPECT_TRUE(out.hasClimate);
    ASSERT_EQ(3u, out.cycles.Size());
    EXPECT_STREQ("ice_age_40y", out.cycles[0].idText);   // jsoncpp members iterate in key order
    EXPECT_TRUE(out.cycles[0].enabled);
    EXPECT_TRUE(out.cycles[0].hasPinned);
    EXPECT_EQ(364u, out.cycles[0].pinnedPhaseDays);
    EXPECT_STREQ("oscillation_4y", out.cycles[1].idText);
    EXPECT_FALSE(out.cycles[1].enabled);
    EXPECT_FALSE(out.cycles[1].hasPinned);
    EXPECT_EQ(Dia::Core::StringCRC("oscillation_4y"), out.cycles[1].id);
    EXPECT_STREQ("x", out.cycles[2].idText);
    EXPECT_TRUE(out.cycles[2].enabled);
}

TEST(WeatherPresetLoad, EmptyClimateBlockLoadsAndMarksTheBlockPresent)
{
    Json::Value doc = Parse(kBase);
    doc["climate"] = Parse(R"({})");
    WeatherPreset out;
    PresetError err;
    ASSERT_TRUE(LoadWeatherPreset(doc, out, err)) << err.reason.AsCStr();
    EXPECT_TRUE(out.hasClimate);
    EXPECT_EQ(0u, out.cycles.Size());
    WeatherPreset none;
    ASSERT_TRUE(LoadWeatherPreset(Parse(kBase), none, err));
    EXPECT_FALSE(none.hasClimate);
}

TEST(WeatherPresetLoad, ClimateErrorIsReportedAtTheClimateKey)
{
    Json::Value doc = Parse(kBase);
    doc["climate"] = Parse(R"({ "cycles": { "enso": { "enabled": "yes" } } })");
    WeatherPreset out = Sentinel();
    PresetError err;
    EXPECT_FALSE(LoadWeatherPreset(doc, out, err));
    EXPECT_STREQ("climate.cycles.enso.enabled", err.key.AsCStr());
    ExpectUntouched(out);
}

TEST(WeatherPresetLoad, NonObjectDocumentIsRejected)
{
    WeatherPreset out = Sentinel();
    PresetError err;
    EXPECT_FALSE(LoadWeatherPreset(Parse("[1,2]"), out, err));
    ExpectUntouched(out);
}

TEST(WeatherPresetLoad, FailureAfterEarlierPartsParsedStillLeavesOutputUntouched)
{
    // The last forcing is the bad one: fills and the earlier forcings were already built into the local.
    Json::Value doc = Parse(kBase);
    doc["forcings"][3u]["direction"] = "sideways";
    WeatherPreset out = Sentinel();
    PresetError err;
    EXPECT_FALSE(LoadWeatherPreset(doc, out, err));
    EXPECT_TRUE(Names(err, "forcings[3].direction"));
    ExpectUntouched(out);
}

// ---- shipped files --------------------------------------------------------------------------------------------

TEST(WeatherPresetShipped, CatalogueListsAllFivePresets)
{
    Json::Value catalogue;
    std::string path;
    ASSERT_TRUE(ReadJsonFile("assets.catalogue.json", catalogue, path)) << path;
    for (const char* name : kShipped)
    {
        const std::string id = std::string("json.weather_preset_") + name;
        const std::string source = std::string("Global/Weather/Presets/") + name + ".weather_preset.json";
        bool found = false;
        for (const Json::Value& asset : catalogue["assets"])
        {
            if (asset["id"].asString() == id)
            {
                found = true;
                EXPECT_EQ(source, asset["source_path"].asString());
                EXPECT_EQ("json", asset["type"].asString());
            }
        }
        EXPECT_TRUE(found) << id;
    }
}

TEST(WeatherPresetShipped, AllFivePresetsLoadWithTheirFileNames)
{
    // TODO: loads by path; the asset catalogue / PathStore is exercised by the catalogue-listing test above, not at runtime.
    const Season expectedSeason[] = { Season::Autumn, Season::Autumn, Season::Winter, Season::Spring, Season::Summer };
    uint32_t i = 0;
    for (const char* name : kShipped)
    {
        SCOPED_TRACE(name);
        Json::Value doc;
        std::string path;
        ASSERT_TRUE(ReadJsonFile((std::string("Global/Weather/Presets/") + name + ".weather_preset.json").c_str(), doc, path)) << path;

        WeatherPreset p;
        PresetError err;
        ASSERT_TRUE(LoadWeatherPreset(doc, p, err)) << err.key.AsCStr() << ": " << err.reason.AsCStr();
        EXPECT_STREQ(name, p.name.AsCStr());
        EXPECT_EQ(expectedSeason[i], p.season);
        EXPECT_GE(p.fills.Size(), 1u);
        EXPECT_TRUE(p.parameters.isNull());   // none of the shipped presets carries a parameters block
        ++i;
    }
}

TEST(WeatherPresetShipped, ForcingsMatchTheGddTable)
{
    auto load = [](const char* name, WeatherPreset& p)
    {
        Json::Value doc;
        std::string path;
        ASSERT_TRUE(ReadJsonFile((std::string("Global/Weather/Presets/") + name + ".weather_preset.json").c_str(), doc, path));
        PresetError err;
        ASSERT_TRUE(LoadWeatherPreset(doc, p, err)) << err.reason.AsCStr();
    };

    WeatherPreset storm;
    load("coastal_storm", storm);
    ASSERT_EQ(2u, storm.forcings.Size());
    EXPECT_EQ(ForcingKind::PressureHold, storm.forcings[0u].kind);
    EXPECT_FLOAT_EQ(0.2f, storm.forcings[0u].value);
    EXPECT_EQ(6u, storm.forcings[0u].weeks);
    EXPECT_EQ(WindDirectionSpec::Inland, storm.forcings[1u].direction);
    EXPECT_EQ(6u, storm.forcings[1u].weeks);

    WeatherPreset shadow;
    load("rain_shadow", shadow);
    ASSERT_EQ(1u, shadow.forcings.Size());
    EXPECT_EQ(ForcingKind::WindOverride, shadow.forcings[0u].kind);
    EXPECT_NEAR(0.0f, shadow.forcings[0u].angleRadians, 1e-5f);   // 0 degrees: east, from the west-coast ocean (Tuning log 2026-11-24)
    EXPECT_FLOAT_EQ(0.5f, shadow.forcings[0u].speed);   // rain_shadow retune 2026-11-24 (lapse 0.15): speed 0.7 -> 0.5
    EXPECT_EQ(0u, shadow.forcings[0u].weeks);

    WeatherPreset drought;
    load("drought", drought);
    ASSERT_EQ(2u, drought.forcings.Size());
    EXPECT_FLOAT_EQ(0.8f, drought.forcings[0u].value);
    EXPECT_EQ(8u, drought.forcings[0u].weeks);
    EXPECT_EQ(WindDirectionSpec::Inland, drought.forcings[1u].direction);

    WeatherPreset winter, melt;
    load("winter_snow", winter);
    load("spring_melt", melt);
    EXPECT_EQ(0u, winter.forcings.Size());
    EXPECT_EQ(0u, melt.forcings.Size());
}

TEST(WeatherPresetShipped, SelectorsValidateAgainstWorldCellFieldsAndResolve)
{
    // A real (array-backed) elevation ramp over 20 cells: spring_melt's high/low selectors partition it at 0.6.
    float elevation[20];
    for (uint32_t i = 0; i < 20; ++i) elevation[i] = static_cast<float>(i) / 20.0f;
    float zero[20] = {};
    WorldCellFields fields;
    FieldReader elev{}; elev.getFloat = &ArrayFloat; elev.ctx = elevation;
    FieldReader flat{}; flat.getFloat = &ArrayFloat; flat.ctx = zero;
    fields.Register(StringCRC("terrain"), StringCRC("elevation"), elev);
    fields.Register(StringCRC("terrain"), StringCRC("latitude"), flat);
    fields.Register(StringCRC("terrain"), StringCRC("water_source"), flat);
    fields.Register(StringCRC("terrain"), StringCRC("flow_direction"), flat);

    for (const char* name : kShipped)
    {
        SCOPED_TRACE(name);
        Json::Value doc;
        std::string path;
        ASSERT_TRUE(ReadJsonFile((std::string("Global/Weather/Presets/") + name + ".weather_preset.json").c_str(), doc, path));
        WeatherPreset p;
        PresetError err;
        EXPECT_TRUE(LoadWeatherPreset(doc, fields, p, err)) << err.key.AsCStr() << ": " << err.reason.AsCStr();
    }

    Json::Value doc;
    std::string path;
    ASSERT_TRUE(ReadJsonFile("Global/Weather/Presets/spring_melt.weather_preset.json", doc, path));
    WeatherPreset melt;
    PresetError err;
    ASSERT_TRUE(LoadWeatherPreset(doc, fields, melt, err));
    SelectorError se;
    ASSERT_TRUE(melt.selectors.Resolve(fields, 20, se)) << se.reason.AsCStr();
    const int high = melt.selectors.FindSelector(StringCRC("high"));
    const int low = melt.selectors.FindSelector(StringCRC("low"));
    ASSERT_GE(high, 0);
    ASSERT_GE(low, 0);
    EXPECT_EQ(8u, melt.selectors.ResolvedCount(static_cast<uint32_t>(high)));   // cells 12..19 (elevation >= 0.6)
    EXPECT_EQ(12u, melt.selectors.ResolvedCount(static_cast<uint32_t>(low)));
}

// ---- shipped presets over the hand-built terrains (plan row 12: old 12 / old 4 / old 5) -------------------------------

namespace
{
    namespace WT = Draoi::HexWorld::Weather::Testing;
    using Dia::Geometry2D::HexTopology;
    using Draoi::HexWorld::CellSelectorSet;

    void LoadShipped(const char* name, const WorldCellFields& fields, WeatherPreset& out)
    {
        Json::Value doc;
        std::string path;
        ASSERT_TRUE(ReadJsonFile((std::string("Global/Weather/Presets/") + name + ".weather_preset.json").c_str(), doc, path)) << path;
        PresetError err;
        ASSERT_TRUE(LoadWeatherPreset(doc, fields, out, err)) << name << " " << err.key.AsCStr() << ": " << err.reason.AsCStr();
        EXPECT_STREQ(name, out.name.AsCStr());
    }

    std::vector<uint32_t> ListOf(const CellSelectorSet& set, const char* selector)
    {
        const int s = set.FindSelector(StringCRC(selector));
        EXPECT_GE(s, 0) << selector;
        if (s < 0) return {};
        const uint32_t* cells = set.ResolvedCells(static_cast<uint32_t>(s));
        return std::vector<uint32_t>(cells, cells + set.ResolvedCount(static_cast<uint32_t>(s)));
    }

    // Name of the first selector a fill or forcing uses that resolved to no cells; empty when none.
    std::string FirstEmptyUsedSelector(const WeatherPreset& p)
    {
        for (uint32_t i = 0; i < p.fills.Size(); ++i)
            if (p.selectors.ResolvedCount(p.fills[i].selector) == 0) return p.fills[i].selectorName.AsCStr();
        for (uint32_t i = 0; i < p.forcings.Size(); ++i)
            if (p.selectors.ResolvedCount(p.forcings[i].selector) == 0) return p.forcings[i].selectorName.AsCStr();
        return {};
    }

    // Array-backed terrain fields over n cells with the given water_source (and optional elevation) values.
    struct ArrayWorld
    {
        std::vector<float> elevation, latitude, water, flow;
        WorldCellFields    fields;
        ArrayWorld(uint32_t n, std::vector<float> waterSource, std::vector<float> elev = {})
            : elevation(elev.empty() ? std::vector<float>(n, 0.0f) : std::move(elev)), latitude(n, 0.0f), water(std::move(waterSource)), flow(n, 6.0f)
        {
            FieldReader r{};
            r.getFloat = &ArrayFloat;
            r.ctx = elevation.data(); fields.Register(StringCRC("terrain"), StringCRC("elevation"), r);
            r.ctx = latitude.data();  fields.Register(StringCRC("terrain"), StringCRC("latitude"), r);
            r.ctx = water.data();     fields.Register(StringCRC("terrain"), StringCRC("water_source"), r);
            r.ctx = flow.data();      fields.Register(StringCRC("terrain"), StringCRC("flow_direction"), r);
        }
    };

    const float* DistWater(const CellSelectorSet& set)
    {
        const int d = set.FindDerived(StringCRC("dist_water"));
        return d < 0 ? nullptr : set.DerivedValues(static_cast<uint32_t>(d));
    }
}

// [old 12] every shipped file validates against the CoastRange WorldCellFields (the kit's real field vocabulary).
TEST(WeatherPresetShipped, AllFivePresetsValidateAgainstCoastRangeFields)
{
    const WT::CoastRange coast = WT::MakeCoastRange(66, 42);
    for (const char* name : kShipped)
    {
        SCOPED_TRACE(name);
        WeatherPreset p;
        LoadShipped(name, *coast.fields, p);
    }
}

// [old 4] dist_water is 0 on water-source cells and +1 per hex step, on odd and even columns.
TEST(WeatherPresetDistance, DistWaterIsZeroOnWaterAndOneMorePerHexStepOnOddAndEvenColumns)
{
    constexpr uint32_t W = 9, H = 3;
    for (uint32_t waterCol : { 2u, 3u })   // even, odd
    {
        SCOPED_TRACE(waterCol);
        std::vector<float> water(W * H, 0.0f);
        for (uint32_t row = 0; row < H; ++row) water[row * W + waterCol] = 1.0f;
        ArrayWorld world(W * H, water);
        WeatherPreset p;
        LoadShipped("coastal_storm", world.fields, p);
        SelectorError se;
        const HexTopology topo(static_cast<int>(W), static_cast<int>(H));
        ASSERT_TRUE(p.selectors.Resolve(world.fields, topo, se)) << se.reason.AsCStr();
        const float* dist = DistWater(p.selectors);
        ASSERT_NE(nullptr, dist);
        for (uint32_t i = 0; i < W * H; ++i)
        {
            const uint32_t col = i % W;
            const float expected = static_cast<float>(col > waterCol ? col - waterCol : waterCol - col);
            EXPECT_EQ(expected, dist[i]) << "cell " << i;
        }
    }
}

TEST(WeatherPresetDistance, CornerOnlyWaterGivesTheExpectedMaximum)
{
    // 6 x 4 grid, water only at cell 0 (col 0, row 0). Cube distance (q = col, r = row - col / 2):
    // the farthest cell is (col 5, row 3) = index 23 at 6 steps; no other cell exceeds 5.
    std::vector<float> water(24, 0.0f);
    water[0] = 1.0f;
    ArrayWorld world(24, water);
    WeatherPreset p;
    LoadShipped("drought", world.fields, p);
    SelectorError se;
    const HexTopology topo(6, 4);
    ASSERT_TRUE(p.selectors.Resolve(world.fields, topo, se)) << se.reason.AsCStr();
    const float* dist = DistWater(p.selectors);
    ASSERT_NE(nullptr, dist);
    EXPECT_EQ(0.0f, dist[0]);
    float maxDist = 0.0f;
    uint32_t maxCell = 0;
    for (uint32_t i = 0; i < 24; ++i)
        if (dist[i] > maxDist) { maxDist = dist[i]; maxCell = i; }
    EXPECT_EQ(6.0f, maxDist);
    EXPECT_EQ(23u, maxCell);
    // far_water (>= 6, inclusive) is exactly that cell.
    EXPECT_EQ(std::vector<uint32_t>({ 23u }), ListOf(p.selectors, "far_water"));
}

// [old 5] pinned selector sets on MakeCoastRange(66, 42): columns 0..21 ocean, coast column 22, ridge column 40;
// elevation >= 0.6 on columns 38..43, >= 0.4 on columns 36..45; hex distance from ocean = column - 21;
// hex distance from `high` = column gap. Index = row * 66 + column, 2772 cells.
TEST(WeatherPresetSelectors, ResolvedSetsOnCoastRangeArePinned)
{
    constexpr uint32_t W = 66, H = 42, N = W * H;
    struct Pin { const char* preset; const char* selector; uint32_t count, first, last; };
    const Pin pins[] = {
        { "coastal_storm", "water",      924,  0,  41 * W + 21 },
        { "coastal_storm", "near_water", 1050, 0,  41 * W + 24 },
        { "drought",       "water",      924,  0,  41 * W + 21 },
        { "drought",       "far_water",  1638, 27, 41 * W + 65 },
        { "rain_shadow",   "high",       252,  38, 41 * W + 43 },
        { "rain_shadow",   "ridge_zone", 588,  34, 41 * W + 47 },
        { "spring_melt",   "high",       252,  38, 41 * W + 43 },
        { "spring_melt",   "low",        2520, 0,  41 * W + 65 },
        { "winter_snow",   "upland",     420,  36, 41 * W + 45 },
    };

    const WT::CoastRange coast = WT::MakeCoastRange(W, H);
    const HexTopology topo(static_cast<int>(W), static_cast<int>(H));
    for (const char* name : kShipped)
    {
        SCOPED_TRACE(name);
        WeatherPreset p;
        LoadShipped(name, *coast.fields, p);
        SelectorError se;
        ASSERT_TRUE(p.selectors.Resolve(*coast.fields, topo, se)) << se.item.AsCStr() << ": " << se.reason.AsCStr();

        // Every selector: strictly increasing (sorted + de-duplicated) and in range.
        for (uint32_t s = 0; s < p.selectors.SelectorCount(); ++s)
        {
            SCOPED_TRACE(p.selectors.SelectorName(s));
            const uint32_t* cells = p.selectors.ResolvedCells(s);
            for (uint32_t i = 0; i < p.selectors.ResolvedCount(s); ++i)
            {
                ASSERT_LT(cells[i], N);
                if (i > 0) ASSERT_LT(cells[i - 1], cells[i]);
            }
        }
        EXPECT_EQ(N, p.selectors.ResolvedCount(0));   // `all`

        // The pin table covers every declared selector of the preset, and none of them is empty.
        uint32_t pinned = 0;
        for (const Pin& pin : pins)
        {
            if (std::strcmp(pin.preset, name) != 0) continue;
            ++pinned;
            SCOPED_TRACE(pin.selector);
            const std::vector<uint32_t> list = ListOf(p.selectors, pin.selector);
            ASSERT_EQ(pin.count, list.size());
            EXPECT_EQ(pin.first, list.front());
            EXPECT_EQ(pin.last, list.back());
        }
        EXPECT_EQ(p.selectors.SelectorCount() - 1, pinned);
        EXPECT_EQ("", FirstEmptyUsedSelector(p));

        // Cross-checks against the builder's named lists.
        if (std::strcmp(name, "drought") == 0)
        {
            EXPECT_EQ(coast.inland, ListOf(p.selectors, "far_water"));   // land >= 6 steps from ocean
        }
        if (std::strcmp(name, "coastal_storm") == 0)
        {
            const std::vector<uint32_t> nearWater = ListOf(p.selectors, "near_water");
            for (uint32_t c : coast.coastal) EXPECT_TRUE(std::binary_search(nearWater.begin(), nearWater.end(), c)) << c;
        }
        if (std::strcmp(name, "spring_melt") == 0 || std::strcmp(name, "rain_shadow") == 0)
        {
            EXPECT_EQ(coast.mountain, ListOf(p.selectors, "high"));
        }
    }
}

TEST(WeatherPresetSelectors, BoundariesAreInclusive)
{
    // elevation: 0.6 is high (>=) and not low (<); 0.4 is upland (>=).
    {
        const float elev[] = { 0.59f, 0.6f, 0.61f, 0.39f, 0.4f, 0.41f };
        ArrayWorld world(6, std::vector<float>(6, 0.0f), std::vector<float>(elev, elev + 6));
        WeatherPreset melt, winter;
        LoadShipped("spring_melt", world.fields, melt);
        LoadShipped("winter_snow", world.fields, winter);
        SelectorError se;
        ASSERT_TRUE(melt.selectors.Resolve(world.fields, 6, se));
        ASSERT_TRUE(winter.selectors.Resolve(world.fields, 6, se));
        EXPECT_EQ(std::vector<uint32_t>({ 1u, 2u }), ListOf(melt.selectors, "high"));
        EXPECT_EQ(std::vector<uint32_t>({ 0u, 3u, 4u, 5u }), ListOf(melt.selectors, "low"));
        EXPECT_EQ(std::vector<uint32_t>({ 0u, 1u, 2u, 4u, 5u }), ListOf(winter.selectors, "upland"));
    }
    // distance: near_water includes exactly 3 steps, far_water includes exactly 6 (water on column 0 of a 9 x 2 grid).
    {
        constexpr uint32_t W = 9, H = 2;
        std::vector<float> water(W * H, 0.0f);
        for (uint32_t row = 0; row < H; ++row) water[row * W] = 1.0f;
        ArrayWorld world(W * H, water);
        const HexTopology topo(static_cast<int>(W), static_cast<int>(H));
        SelectorError se;
        WeatherPreset storm, drought;
        LoadShipped("coastal_storm", world.fields, storm);
        LoadShipped("drought", world.fields, drought);
        ASSERT_TRUE(storm.selectors.Resolve(world.fields, topo, se));
        ASSERT_TRUE(drought.selectors.Resolve(world.fields, topo, se));
        const std::vector<uint32_t> nearWater = ListOf(storm.selectors, "near_water");
        EXPECT_EQ(4u * H, nearWater.size());   // columns 0..3
        for (uint32_t c : nearWater) EXPECT_LE(c % W, 3u);
        const std::vector<uint32_t> farWater = ListOf(drought.selectors, "far_water");
        EXPECT_EQ(3u * H, farWater.size());   // columns 6, 7, 8
        for (uint32_t c : farWater) EXPECT_GE(c % W, 6u);
    }
}

TEST(WeatherPresetSelectors, EmptyUsedSelectorIsDetectedByName)
{
    // No water anywhere: coastal_storm's fills and forcings use near_water, which resolves to no cells.
    constexpr uint32_t W = 6, H = 4;
    ArrayWorld world(W * H, std::vector<float>(W * H, 0.0f));
    WeatherPreset p;
    LoadShipped("coastal_storm", world.fields, p);
    SelectorError se;
    const HexTopology topo(static_cast<int>(W), static_cast<int>(H));
    ASSERT_TRUE(p.selectors.Resolve(world.fields, topo, se));
    EXPECT_EQ("near_water", FirstEmptyUsedSelector(p));

    // And on a terrain that has water, the same preset reports nothing.
    std::vector<float> water(W * H, 0.0f);
    water[0] = 1.0f;
    ArrayWorld wet(W * H, water);
    WeatherPreset q;
    LoadShipped("coastal_storm", wet.fields, q);
    ASSERT_TRUE(q.selectors.Resolve(wet.fields, topo, se));
    EXPECT_EQ("", FirstEmptyUsedSelector(q));
}

// ---- Row 21 edges: missing biome tag, selector-count cap ----
namespace
{
    std::string SelectorDoc(const std::string& selectors)
    {
        return std::string(R"({"format":"cow.weather_preset","version":1,"name":"edge","season":"Summer",)") + selectors +
               R"(,"fills":[],"forcings":[]})";
    }
}

TEST(WeatherPresetEdges, SelectorNamingAMissingBiomeTagIsRejectedNamingTheSelector)
{
    const WT::CoastRange coast = WT::MakeCoastRange(40, 24);
    WeatherPreset p = Sentinel();
    PresetError err;
    EXPECT_FALSE(LoadWeatherPreset(Parse(SelectorDoc(
        R"("selectors":{"ghosts":{"op":"==","slot":"biome","field":"tag.no_such_tag","value":1}})")), *coast.fields, p, err));
    EXPECT_TRUE(Names(err, "selectors.ghosts"));
    ExpectUntouched(p);
}

TEST(WeatherPresetEdges, SelectorCountCapIsThirtyTwoDeclaredSelectors)
{
    const WT::CoastRange coast = WT::MakeCoastRange(40, 24);
    const Dia::Geometry2D::HexTopology topo(40, 24);
    for (int count : { 32, 33 })
    {
        SCOPED_TRACE(count);
        std::string selectors = "\"selectors\":{";
        for (int i = 0; i < count; ++i)
            selectors += (i ? "," : "") + std::string("\"s") + std::to_string(i) +
                         "\":{\"op\":\">=\",\"slot\":\"terrain\",\"field\":\"elevation\",\"value\":0.5}";
        selectors += "}";
        WeatherPreset p;
        PresetError err;
        bool accepted = LoadWeatherPreset(Parse(SelectorDoc(selectors)), *coast.fields, p, err);
        if (accepted)
        {
            SelectorError se;
            accepted = p.selectors.Resolve(*coast.fields, topo, se);
        }
        EXPECT_EQ(count == 32, accepted) << err.key.AsCStr() << ": " << err.reason.AsCStr();
    }
}
