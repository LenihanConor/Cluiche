#include <gtest/gtest.h>
#include <DraoiHexWorldHydrology/HydrologyPreset.h>
#include <DraoiHexWorld/WorldCellFields.h>

#include <cstring>
#include <functional>
#include <string>
#include <vector>

using namespace Draoi::HexWorld::Hydrology;

namespace
{
    const char* kValidPreset = R"({
        "format": "draoi.hydro_preset", "version": 1,
        "name": "melt_pulse",
        "startWeek": 7,
        "derived": {
            "dist_river": { "distance": { "from": "rivers" } }
        },
        "selectors": {
            "mountains": { "op": ">=", "slot": "terrain", "field": "elevation", "value": 0.6 },
            "rivers":    { "op": "==", "slot": "terrain", "field": "is_river", "value": 1 }
        },
        "fills": [
            { "field": "glacier", "value": 0.25, "where": "all" },
            { "field": "soilMoisture", "fraction": 0.8, "where": "rivers" }
        ],
        "basinFill": [ { "where": "mountains", "fraction": 0.5 } ],
        "phases": [
            { "weeks": 13,
              "temperature": { "base": 0.1, "seasonAmplitude": 0.2 },
              "snowPack": { "base": 0.0, "where": [ { "selector": "mountains", "value": 0.9 }, { "selector": "rivers", "value": 0.4 } ] },
              "waterToGround": { "base": 0.02, "seasonAmplitude": 0.01 } },
            { "weeks": 26, "temperature": { "base": 0.6 }, "waterToGround": { "base": 0.03 },
              "glacierInput": { "base": 0.05 },
              "melt": { "where": "mountains", "perWeek": 0.15, "weeks": 6 } }
        ]
    })";

    bool Parse(const char* text, Json::Value& out)
    {
        Json::Reader reader;
        return reader.parse(text, out);
    }
}

TEST(HydrologyPreset, FormatId)
{
    EXPECT_STREQ(kHydrologyPresetFormat, "draoi.hydro_preset");
    EXPECT_EQ(kHydrologyPresetVersion, 1);
}

TEST(HydrologyPreset, LoadsValidPresetWithoutSimulation)
{
    Json::Value doc;
    ASSERT_TRUE(Parse(kValidPreset, doc));
    HydrologyPreset p;
    PresetError err;
    ASSERT_TRUE(LoadHydrologyPreset(doc, p, err)) << err.key.AsCStr() << ": " << err.reason.AsCStr();

    EXPECT_STREQ(p.name.AsCStr(), "melt_pulse");
    EXPECT_EQ(p.startWeek, 7u);
    EXPECT_EQ(p.selectors.SelectorCount(), 3u);   // all + 2 declared
    EXPECT_EQ(p.selectors.DerivedCount(), 1u);
    const uint32_t mountains = static_cast<uint32_t>(p.selectors.FindSelector(Dia::Core::StringCRC("mountains")));
    const uint32_t rivers = static_cast<uint32_t>(p.selectors.FindSelector(Dia::Core::StringCRC("rivers")));

    ASSERT_EQ(p.fills.Size(), 2u);
    EXPECT_EQ(p.fills[0].field, HydroFillField::Glacier);
    EXPECT_FALSE(p.fills[0].isFraction);
    EXPECT_FLOAT_EQ(p.fills[0].value, 0.25f);
    EXPECT_EQ(p.fills[0].selector, 0u);   // "all"
    EXPECT_STREQ(p.fills[0].selectorName.AsCStr(), "all");
    EXPECT_EQ(p.fills[1].field, HydroFillField::SoilMoisture);
    EXPECT_TRUE(p.fills[1].isFraction);
    EXPECT_FLOAT_EQ(p.fills[1].value, 0.8f);
    EXPECT_EQ(p.fills[1].selector, rivers);

    ASSERT_EQ(p.basinFills.Size(), 1u);
    EXPECT_EQ(p.basinFills[0].selector, mountains);
    EXPECT_FLOAT_EQ(p.basinFills[0].fraction, 0.5f);

    ASSERT_EQ(p.phases.Size(), 2u);
    const PresetPhase& a = p.phases[0];
    EXPECT_EQ(a.weeks, 13u);
    EXPECT_TRUE(a.temperature.present);
    EXPECT_FLOAT_EQ(a.temperature.base, 0.1f);
    EXPECT_TRUE(a.temperature.hasSeasonAmplitude);
    EXPECT_FLOAT_EQ(a.temperature.seasonAmplitude, 0.2f);
    EXPECT_TRUE(a.snowPack.present);
    EXPECT_FLOAT_EQ(a.snowPack.base, 0.0f);
    EXPECT_FALSE(a.snowPack.hasSeasonAmplitude);
    ASSERT_EQ(a.snowPack.whereCount, 2u);
    EXPECT_EQ(a.snowPack.where[0].selector, mountains);
    EXPECT_FLOAT_EQ(a.snowPack.where[0].value, 0.9f);
    EXPECT_EQ(a.snowPack.where[1].selector, rivers);
    EXPECT_FLOAT_EQ(a.snowPack.where[1].value, 0.4f);
    EXPECT_TRUE(a.waterToGround.present);
    EXPECT_FLOAT_EQ(a.waterToGround.base, 0.02f);
    EXPECT_TRUE(a.waterToGround.hasSeasonAmplitude);
    EXPECT_FLOAT_EQ(a.waterToGround.seasonAmplitude, 0.01f);
    EXPECT_FALSE(a.glacierInput.present);
    EXPECT_FALSE(a.melt.present);

    const PresetPhase& b = p.phases[1];
    EXPECT_EQ(b.weeks, 26u);
    EXPECT_FLOAT_EQ(b.temperature.base, 0.6f);
    EXPECT_FALSE(b.temperature.hasSeasonAmplitude);
    EXPECT_FLOAT_EQ(b.waterToGround.base, 0.03f);
    EXPECT_FALSE(b.snowPack.present);
    EXPECT_TRUE(b.glacierInput.present);
    EXPECT_FLOAT_EQ(b.glacierInput.base, 0.05f);
    EXPECT_TRUE(b.melt.present);
    EXPECT_EQ(b.melt.selector, mountains);
    EXPECT_FLOAT_EQ(b.melt.perWeek, 0.15f);
    EXPECT_EQ(b.melt.weeks, 6u);
}

TEST(HydrologyPreset, LoadsAgainstSuppliedBaseFields)
{
    Json::Value doc;
    ASSERT_TRUE(Parse(kValidPreset, doc));
    Draoi::HexWorld::WorldCellFields fields;
    RegisterHydrologyPresetFieldVocabulary(fields);
    HydrologyPreset p;
    PresetError err;
    EXPECT_TRUE(LoadHydrologyPreset(doc, fields, p, err));
}

TEST(HydrologyPreset, MinimalPresetHasDefaults)
{
    Json::Value doc;
    ASSERT_TRUE(Parse(R"({"format":"draoi.hydro_preset","version":1,"name":"empty"})", doc));
    HydrologyPreset p;
    PresetError err;
    ASSERT_TRUE(LoadHydrologyPreset(doc, p, err));
    EXPECT_EQ(p.startWeek, 0u);
    EXPECT_EQ(p.fills.Size(), 0u);
    EXPECT_EQ(p.phases.Size(), 0u);
    EXPECT_EQ(p.basinFills.Size(), 0u);
}

// ---------------------------------------------------------------------------------------------------------------------
// Rejection table: each row is one edit of the valid preset. The loader must fail, name the offending key/item in
// the key or reason, and leave `out` untouched (all-or-nothing).
//
// Fill bounds (documented): fractions are in [0, 1]; absolute values are >= 0 and <= 10000.
// ---------------------------------------------------------------------------------------------------------------------
namespace
{
    struct RejectRow
    {
        const char* label;
        std::function<void(Json::Value&)> edit;
        const char* mustMention;   // substring of key + " " + reason
    };

    Json::Value PhaseWith(int weeks)
    {
        Json::Value p(Json::objectValue);
        p["weeks"] = weeks;
        return p;
    }

    Json::Value ValidFill()
    {
        Json::Value f(Json::objectValue);
        f["field"] = "glacier";
        f["value"] = 0.1;
        f["where"] = "all";
        return f;
    }

    void SetPhases(Json::Value& d, std::initializer_list<int> weeks)
    {
        d["phases"] = Json::Value(Json::arrayValue);
        for (int w : weeks) d["phases"].append(PhaseWith(w));
    }
}

TEST(HydrologyPreset, RejectionTable)
{
    const std::vector<RejectRow> rows = {
        { "unknown top-level key", [](Json::Value& d) { d["bogusKey"] = 1; }, "bogusKey" },
        { "unknown selector slot", [](Json::Value& d) { d["selectors"]["mountains"]["slot"] = "nope"; }, "mountains" },
        { "unknown selector field", [](Json::Value& d) { d["selectors"]["mountains"]["field"] = "nofield"; }, "mountains" },
        { "fill names unknown selector", [](Json::Value& d) { d["fills"][0]["where"] = "ghost"; }, "ghost" },
        { "phase input names unknown selector", [](Json::Value& d) { d["phases"][0]["snowPack"]["where"][0]["selector"] = "ghost"; }, "ghost" },
        { "phase melt names unknown selector", [](Json::Value& d) { d["phases"][1]["melt"]["where"] = "ghost"; }, "ghost" },
        { "derived cycle", [](Json::Value& d) {
              d["derived"] = Json::Value(Json::objectValue);
              d["derived"]["dd"]["distance"]["from"] = "ss";
              d["selectors"]["ss"] = Json::Value(Json::objectValue);
              d["selectors"]["ss"]["op"] = "<";
              d["selectors"]["ss"]["slot"] = "derived";
              d["selectors"]["ss"]["field"] = "dd";
              d["selectors"]["ss"]["value"] = 2; }, "dd" },
        { "derived maxSteps below 1", [](Json::Value& d) {
              d["derived"]["up"]["upstream"]["of"] = "rivers";
              d["derived"]["up"]["upstream"]["maxSteps"] = 0; }, "up" },
        { "fill absolute value negative", [](Json::Value& d) { d["fills"][0]["value"] = -0.5; }, "fills[0].value" },
        { "fill absolute value too large", [](Json::Value& d) { d["fills"][0]["value"] = 10001.0; }, "fills[0].value" },
        { "fill fraction above 1", [](Json::Value& d) { d["fills"][1]["fraction"] = 1.5; }, "fills[1].fraction" },
        { "fill fraction negative", [](Json::Value& d) { d["fills"][1]["fraction"] = -0.1; }, "fills[1].fraction" },
        { "basin fraction above 1", [](Json::Value& d) { d["basinFill"][0]["fraction"] = 2.0; }, "basinFill[0].fraction" },
        { "unknown fill field", [](Json::Value& d) { d["fills"][0]["field"] = "mud"; }, "mud" },
        { "unknown phase input", [](Json::Value& d) { d["phases"][0]["rainfall"] = Json::Value(Json::objectValue); }, "rainfall" },
        { "wrong format", [](Json::Value& d) { d["format"] = "draoi.weather_preset"; }, "format" },
        { "wrong version", [](Json::Value& d) { d["version"] = 2; }, "version" },
        { "17 fills", [](Json::Value& d) {
              d["fills"] = Json::Value(Json::arrayValue);
              for (int i = 0; i < 17; ++i) d["fills"].append(ValidFill()); }, "fills" },
        { "17 phases", [](Json::Value& d) { SetPhases(d, { 1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1 }); }, "phases" },
        { "total weeks 5201", [](Json::Value& d) { SetPhases(d, { 5200, 1 }); }, "phases" },
        { "phase weeks 0", [](Json::Value& d) { d["phases"][0]["weeks"] = 0; }, "phases[0].weeks" },
        { "phase weeks above 5200", [](Json::Value& d) { d["phases"][0]["weeks"] = 5201; }, "phases[0].weeks" },
        { "melt weeks 0", [](Json::Value& d) { d["phases"][1]["melt"]["weeks"] = 0; }, "melt.weeks" },
    };

    for (const RejectRow& row : rows)
    {
        SCOPED_TRACE(row.label);
        Json::Value doc;
        ASSERT_TRUE(Parse(kValidPreset, doc));
        row.edit(doc);

        HydrologyPreset p;
        PresetError err;
        EXPECT_FALSE(LoadHydrologyPreset(doc, p, err));
        const std::string text = std::string(err.key.AsCStr()) + " " + err.reason.AsCStr();
        EXPECT_NE(text.find(row.mustMention), std::string::npos) << "error was: " << text;
        // All-or-nothing: the output preset was never populated.
        EXPECT_EQ(p.phases.Size(), 0u);
        EXPECT_EQ(p.fills.Size(), 0u);
        EXPECT_EQ(p.basinFills.Size(), 0u);
        EXPECT_EQ(p.selectors.SelectorCount(), 1u);
        EXPECT_STREQ(p.name.AsCStr(), "");
    }
}

TEST(HydrologyPreset, AcceptsBoundaryValues)
{
    auto loads = [](const std::function<void(Json::Value&)>& edit) {
        Json::Value doc;
        EXPECT_TRUE(Parse(kValidPreset, doc));
        edit(doc);
        HydrologyPreset p;
        PresetError err;
        const bool ok = LoadHydrologyPreset(doc, p, err);
        EXPECT_TRUE(ok) << err.key.AsCStr() << ": " << err.reason.AsCStr();
        return ok;
    };
    EXPECT_TRUE(loads([](Json::Value& d) { SetPhases(d, { 5200 }); }));
    EXPECT_TRUE(loads([](Json::Value& d) { SetPhases(d, { 2600, 2600 }); }));
    EXPECT_TRUE(loads([](Json::Value& d) { SetPhases(d, { 1 }); }));
    EXPECT_TRUE(loads([](Json::Value& d) { d["fills"][1]["fraction"] = 1.0; d["fills"][0]["value"] = 0.0; }));
    EXPECT_TRUE(loads([](Json::Value& d) { d["fills"][1]["fraction"] = 0.0; d["fills"][0]["value"] = 10000.0; }));
    EXPECT_TRUE(loads([](Json::Value& d) {
        d["fills"] = Json::Value(Json::arrayValue);
        for (int i = 0; i < 16; ++i) d["fills"].append(ValidFill()); }));
    EXPECT_TRUE(loads([](Json::Value& d) { SetPhases(d, { 1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1 }); }));
}
