#include <gtest/gtest.h>
#include <DraoiHexWorldHydrology/HydrologyPreset.h>
#include <DraoiHexWorld/WorldCellFields.h>
#include <DraoiHexWorldHydrology/Testing/HydrologyTestFields.h>
#include <DraoiHexWorldHydrology/Testing/HydrologyTestGrids.h>

#include <algorithm>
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


// Feature 6 task 6 (AC 3): hydro.* fields read committed state by cell index; selectors over hydro.basin_kind.
// Grid MakeTwoLakesDryBasinRiver (10x8): lakes at x=1 and x=4, dry basin at x=8, each rows 1..4.
namespace
{
    std::vector<uint32_t> Column(uint32_t x) { return { 10 + x, 20 + x, 30 + x, 40 + x }; }

    std::vector<uint32_t> Select(HydrologyTestFields& tf, const char* json, const char* name)
    {
        Json::Value block;
        EXPECT_TRUE(Parse(json, block));
        Draoi::HexWorld::CellSelectorSet set;
        Draoi::HexWorld::SelectorError err;
        EXPECT_TRUE(set.Load(block, tf.fields, err)) << err.reason.AsCStr();
        EXPECT_TRUE(set.Resolve(tf.fields, tf.CellCount(), err)) << err.reason.AsCStr();
        const int s = set.FindSelector(Dia::Core::StringCRC(name));
        EXPECT_GE(s, 0);
        std::vector<uint32_t> out;
        if (s < 0) return out;
        const uint32_t* cells = set.ResolvedCells(static_cast<uint32_t>(s));
        for (uint32_t i = 0; i < set.ResolvedCount(static_cast<uint32_t>(s)); ++i) out.push_back(cells[i]);
        return out;
    }

    const char* kBasinSelectors = R"({"selectors":{
        "lake": { "op": "==", "slot": "hydro", "field": "basin_kind", "value": 1 },
        "dry":  { "op": "==", "slot": "hydro", "field": "basin_kind", "value": 2 },
        "any":  { "op": "!=", "slot": "hydro", "field": "basin_kind", "value": 0 },
        "flow": { "op": ">=", "slot": "hydro", "field": "river_flow", "value": 5 } }})";
}

TEST(HydrologyTestFields, BasinKindSelectorsSelectExactCells)
{
    HydrologyTestFields tf(MakeTwoLakesDryBasinRiver());
    ASSERT_TRUE(tf.initialised);

    std::vector<uint32_t> lakes = Column(1), c4 = Column(4), dry = Column(8);
    lakes.insert(lakes.end(), c4.begin(), c4.end());
    std::vector<uint32_t> any = lakes;
    any.insert(any.end(), dry.begin(), dry.end());
    auto sorted = [](std::vector<uint32_t> v) { std::sort(v.begin(), v.end()); return v; };

    EXPECT_EQ(sorted(Select(tf, kBasinSelectors, "lake")), sorted(lakes));
    EXPECT_EQ(sorted(Select(tf, kBasinSelectors, "dry")), sorted(dry));
    EXPECT_EQ(sorted(Select(tf, kBasinSelectors, "any")), sorted(any));
}

TEST(HydrologyTestFields, TerrainFieldsReadTerrainArrays)
{
    HydrologyTestFields tf(MakeTwoLakesDryBasinRiver());
    ASSERT_TRUE(tf.initialised);
    const Dia::Core::StringCRC terrain("terrain");
    for (uint32_t c = 0; c < tf.CellCount(); ++c)
    {
        tf.fields.SetCell(c);
        EXPECT_EQ(tf.fields.GetFloat(terrain, Dia::Core::StringCRC("elevation")), tf.terrain.elevation[c]) << c;
        EXPECT_EQ(tf.fields.GetBool(terrain, Dia::Core::StringCRC("is_river")), tf.terrain.isRiver[c] != 0) << c;
        EXPECT_EQ(tf.fields.GetBool(terrain, Dia::Core::StringCRC("is_protected")), tf.terrain.isProtected[c] != 0) << c;
    }
}

TEST(HydrologyTestFields, HydroFieldsReadCommittedStateByIndex)
{
    HydrologyTestFields tf(MakeTwoLakesDryBasinRiver());
    ASSERT_TRUE(tf.initialised);
    const Dia::Core::StringCRC hydro("hydro");
    const Dia::Core::StringCRC flow("river_flow");
    for (const char* f : { "surface_water", "soil_moisture", "ground_water", "river_flow", "open_water", "ice", "glacier",
                           "passability", "basin_kind", "flooded" })
        EXPECT_TRUE(tf.fields.Has(hydro, Dia::Core::StringCRC(f))) << f;

    const uint32_t cell = 6 * 10 + 6;
    tf.fields.SetCell(cell);
    const float before = tf.fields.GetFloat(hydro, flow);
    tf.MutableFields().riverFlow[cell] = before + 12.5f;
    EXPECT_EQ(tf.fields.GetFloat(hydro, flow), before + 12.5f);
    tf.fields.SetCell(cell + 1);
    EXPECT_NE(tf.fields.GetFloat(hydro, flow), before + 12.5f);

    const std::vector<uint32_t> hit = Select(tf, kBasinSelectors, "flow");
    EXPECT_NE(std::find(hit.begin(), hit.end(), cell), hit.end());
}
