// A4 Climate Cycles, cycle file loading and validation (climate-cycles.md AC 1, 2, 3, 5).
#include <gtest/gtest.h>

#include <DraoiHexWorldWeather/ClimateCycleFile.h>
#include <Shared/CoWCalendar.h>

#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <limits>
#include <sstream>
#include <string>
#include <vector>

namespace
{
    using namespace Draoi::HexWorld::Weather;

    const char* const kDataRel = "Cluiche/Assets/CoW/Global/Weather/climate_cycles.json";
    const char* const kSidecarRel = "Cluiche/Assets/CoW/Global/Weather/climate_cycles.schema.json";

    std::string FindShipped(const char* rel)
    {
        std::error_code ec;
        std::filesystem::path dir = std::filesystem::absolute(std::filesystem::path(__FILE__), ec).parent_path();
        while (!dir.empty())
        {
            const std::filesystem::path candidate = dir / rel;
            if (std::filesystem::is_regular_file(candidate, ec)) { return candidate.string(); }
            const std::filesystem::path parent = dir.parent_path();
            if (parent == dir) break;
            dir = parent;
        }
        ADD_FAILURE() << "not found: " << rel;
        return std::string();
    }

    Json::Value ParseFile(const char* rel)
    {
        std::ifstream in(FindShipped(rel), std::ios::binary);
        std::stringstream ss;
        ss << in.rdbuf();
        Json::Value v;
        Json::CharReaderBuilder b;
        std::string errs;
        std::istringstream text(ss.str());
        EXPECT_TRUE(Json::parseFromStream(b, text, &v, &errs)) << errs;
        return v;
    }

    const Json::Value& Sidecar() { static const Json::Value v = ParseFile(kSidecarRel); return v; }
    Json::Value Shipped() { return ParseFile(kDataRel); }

    double Nan() { return std::numeric_limits<double>::quiet_NaN(); }
    double Inf() { return std::numeric_limits<double>::infinity(); }

    Json::Value Points(std::initializer_list<std::pair<double, double>> pts)
    {
        Json::Value arr(Json::arrayValue);
        for (const auto& p : pts)
        {
            Json::Value pt(Json::arrayValue);
            pt.append(p.first);
            pt.append(p.second);
            arr.append(pt);
        }
        return arr;
    }

    struct Loaded { bool ok; ClimateCycleSet set; ClimateCycleError err; };

    Loaded Load(const Json::Value& data)
    {
        Loaded l;
        // Pre-fill so a failed load that leaves the output untouched is caught.
        l.set = DefaultCycles();
        l.ok = LoadClimateCycles(data, Sidecar(), "test_cycles.json", l.set, l.err);
        return l;
    }

    void ExpectFail(const Json::Value& data, const char* path)
    {
        Loaded l = Load(data);
        EXPECT_FALSE(l.ok) << path;
        EXPECT_STREQ(l.err.path.AsCStr(), path);
        EXPECT_GT(std::strlen(l.err.reason.AsCStr()), 0u) << path;
        const std::string msg = l.err.Message().AsCStr();
        EXPECT_NE(msg.find("test_cycles.json"), std::string::npos) << path;
        EXPECT_NE(msg.find(path), std::string::npos) << path;
        EXPECT_EQ(l.set.cycles.Size(), 0u) << "a failed load must leave no active cycles: " << path;
    }

    struct Fault
    {
        const char* name;
        const char* path;
        std::function<void(Json::Value&)> mutate;
    };

    Json::Value& Cycle(Json::Value& root, int i) { return root["climate_cycles"][i]; }
    Json::Value& KeyPts(Json::Value& root) { return Cycle(root, 1)["shape"]["points"]; }

    void RunFaults(const std::vector<Fault>& faults)
    {
        for (const Fault& f : faults)
        {
            SCOPED_TRACE(f.name);
            Json::Value d = Shipped();
            f.mutate(d);
            ExpectFail(d, f.path);
        }
    }
}

// ---- AC 1, 5: the shipped file ------------------------------------------------------------------------------------

TEST(ClimateCyclesFile, ShippedFileLoadsAndEqualsGddLiterals)
{
    Loaded l = Load(Shipped());
    ASSERT_TRUE(l.ok) << l.err.Message().AsCStr();
    ASSERT_EQ(l.set.cycles.Size(), 2u);

    const ClimateCycleDef& osc = l.set.cycles[0];
    EXPECT_STREQ(osc.idText, "oscillation_4y");
    EXPECT_EQ(osc.id, Dia::Core::StringCRC("oscillation_4y"));
    EXPECT_TRUE(osc.enabled);
    EXPECT_EQ(osc.periodDays, 1456u);
    EXPECT_EQ(osc.phaseDays, 0u);
    EXPECT_FALSE(osc.hasPinned);
    EXPECT_EQ(osc.shape, CycleShape::Sine);
    EXPECT_EQ(osc.keyframes.Size(), 0u);
    EXPECT_FLOAT_EQ(osc.amplitude.temperature, 0.03f);
    EXPECT_FLOAT_EQ(osc.amplitude.evaporation, 0.15f);
    EXPECT_FLOAT_EQ(osc.amplitude.windLatitudeShift, 0.03f);
    EXPECT_EQ(osc.pattern.type, CyclePatternType::CoastInland);
    EXPECT_FLOAT_EQ(osc.pattern.a, 1.0f);
    EXPECT_FLOAT_EQ(osc.pattern.b, 0.5f);

    const ClimateCycleDef& ice = l.set.cycles[1];
    EXPECT_STREQ(ice.idText, "ice_age_40y");
    EXPECT_TRUE(ice.enabled);
    EXPECT_EQ(ice.periodDays, 14560u);
    EXPECT_EQ(ice.phaseDays, 0u);
    EXPECT_EQ(ice.shape, CycleShape::Keyframe);
    ASSERT_EQ(ice.keyframes.Size(), 3u);
    EXPECT_FLOAT_EQ(ice.keyframes[0].u, 0.0f);   EXPECT_FLOAT_EQ(ice.keyframes[0].value, 0.0f);
    EXPECT_FLOAT_EQ(ice.keyframes[1].u, 0.6f);   EXPECT_FLOAT_EQ(ice.keyframes[1].value, 1.0f);
    EXPECT_FLOAT_EQ(ice.keyframes[2].u, 1.0f);   EXPECT_FLOAT_EQ(ice.keyframes[2].value, 0.0f);
    EXPECT_FLOAT_EQ(ice.amplitude.temperature, -0.12f);
    EXPECT_FLOAT_EQ(ice.amplitude.evaporation, -0.2f);
    EXPECT_FLOAT_EQ(ice.amplitude.windLatitudeShift, -0.05f);
    EXPECT_EQ(ice.pattern.type, CyclePatternType::Latitude);
    EXPECT_FLOAT_EQ(ice.pattern.a, 0.6f);
    EXPECT_FLOAT_EQ(ice.pattern.b, 1.0f);
}

TEST(ClimateCyclesFile, DefaultCyclesEqualsTheShippedFile)
{
    Loaded l = Load(Shipped());
    ASSERT_TRUE(l.ok);
    const ClimateCycleSet d = DefaultCycles();
    ASSERT_EQ(d.cycles.Size(), l.set.cycles.Size());
    ASSERT_EQ(d.cycles.Size(), 2u);
    for (unsigned i = 0; i < d.cycles.Size(); ++i)
    {
        const ClimateCycleDef& a = d.cycles[i];
        const ClimateCycleDef& b = l.set.cycles[i];
        EXPECT_STREQ(a.idText, b.idText);
        EXPECT_EQ(a.id, b.id);
        EXPECT_EQ(a.enabled, b.enabled);
        EXPECT_EQ(a.periodDays, b.periodDays);
        EXPECT_EQ(a.phaseDays, b.phaseDays);
        EXPECT_EQ(a.hasPinned, b.hasPinned);
        EXPECT_EQ(a.shape, b.shape);
        ASSERT_EQ(a.keyframes.Size(), b.keyframes.Size());
        for (unsigned k = 0; k < a.keyframes.Size(); ++k)
        {
            EXPECT_FLOAT_EQ(a.keyframes[k].u, b.keyframes[k].u);
            EXPECT_FLOAT_EQ(a.keyframes[k].value, b.keyframes[k].value);
        }
        EXPECT_FLOAT_EQ(a.amplitude.temperature, b.amplitude.temperature);
        EXPECT_FLOAT_EQ(a.amplitude.evaporation, b.amplitude.evaporation);
        EXPECT_FLOAT_EQ(a.amplitude.windLatitudeShift, b.amplitude.windLatitudeShift);
        EXPECT_EQ(a.pattern.type, b.pattern.type);
        EXPECT_FLOAT_EQ(a.pattern.a, b.pattern.a);
        EXPECT_FLOAT_EQ(a.pattern.b, b.pattern.b);
    }
}

TEST(ClimateCyclesFile, DefaultPeriodsAreWholeGameYears)
{
    const ClimateCycleSet d = DefaultCycles();
    ASSERT_EQ(d.cycles.Size(), 2u);
    EXPECT_EQ(d.cycles[0].periodDays % CoW::kDaysPerYear, 0u);
    EXPECT_EQ(d.cycles[1].periodDays % CoW::kDaysPerYear, 0u);
    EXPECT_EQ(d.cycles[0].periodDays, 4u * CoW::kDaysPerYear);
    EXPECT_EQ(d.cycles[1].periodDays, 40u * CoW::kDaysPerYear);
}

TEST(ClimateCyclesFile, ShippedPeriodsAreWholeGameYears)
{
    Loaded l = Load(Shipped());
    ASSERT_TRUE(l.ok);
    ASSERT_EQ(l.set.cycles.Size(), 2u);
    for (unsigned i = 0; i < l.set.cycles.Size(); ++i)
    {
        EXPECT_EQ(l.set.cycles[i].periodDays % CoW::kDaysPerYear, 0u) << l.set.cycles[i].idText;
    }
}

TEST(ClimateCyclesFile, WarmPointConventionHolds)
{
    // u = 0 is the warm point: the default ice age starts at keyframe value 0 and its temperature amplitude is negative.
    const ClimateCycleSet d = DefaultCycles();
    ASSERT_EQ(d.cycles.Size(), 2u);
    EXPECT_GT(d.cycles[0].amplitude.temperature, 0.0f);
    EXPECT_FLOAT_EQ(d.cycles[1].keyframes[0].value, 0.0f);
    EXPECT_LT(d.cycles[1].amplitude.temperature, 0.0f);
}

TEST(ClimateCyclesFile, EmptyCycleListLoadsNoCycles)
{
    Json::Value d = Shipped();
    d["climate_cycles"] = Json::Value(Json::arrayValue);
    Loaded l = Load(d);
    ASSERT_TRUE(l.ok) << l.err.Message().AsCStr();
    EXPECT_EQ(l.set.cycles.Size(), 0u);
}

TEST(ClimateCyclesFile, OptionalFieldsTakeDefaults)
{
    Json::Value d = Shipped();
    Json::Value& c = Cycle(d, 0);
    c.removeMember("enabled");
    c.removeMember("phase_days");
    c.removeMember("pattern");
    Loaded l = Load(d);
    ASSERT_TRUE(l.ok) << l.err.Message().AsCStr();
    ASSERT_EQ(l.set.cycles.Size(), 2u);
    EXPECT_TRUE(l.set.cycles[0].enabled);
    EXPECT_EQ(l.set.cycles[0].phaseDays, 0u);
    EXPECT_EQ(l.set.cycles[0].pattern.type, CyclePatternType::Global);
}

TEST(ClimateCyclesFile, PinnedPhaseAndRegionsPatternLoad)
{
    Json::Value d = Shipped();
    Json::Value& c = Cycle(d, 0);
    c["pinned_phase_days"] = 100;
    Json::Value pat(Json::objectValue);
    pat["type"] = "REGIONS";
    pat["weight"] = 0.75;
    pat["ids"] = Json::Value(Json::arrayValue);
    pat["ids"].append(3);
    pat["ids"].append(9);
    c["pattern"] = pat;
    Loaded l = Load(d);
    ASSERT_TRUE(l.ok) << l.err.Message().AsCStr();
    ASSERT_EQ(l.set.cycles.Size(), 2u);
    const ClimateCycleDef& r = l.set.cycles[0];
    EXPECT_TRUE(r.hasPinned);
    EXPECT_EQ(r.pinnedPhaseDays, 100u);
    EXPECT_EQ(r.pattern.type, CyclePatternType::Regions);
    EXPECT_FLOAT_EQ(r.pattern.a, 0.75f);
    ASSERT_EQ(r.pattern.regionIds.Size(), 2u);
    EXPECT_EQ(r.pattern.regionIds[0], 3u);
    EXPECT_EQ(r.pattern.regionIds[1], 9u);
}

TEST(ClimateCyclesFile, SixteenCyclesAndSixtyFourKeyframesAreAccepted)
{
    Json::Value d = Shipped();
    Json::Value list(Json::arrayValue);
    for (int i = 0; i < 16; ++i)
    {
        Json::Value c = Cycle(d, 0);
        c["id"] = "cycle_" + std::to_string(i);
        list.append(c);
    }
    Json::Value pts(Json::arrayValue);
    for (int i = 0; i < 64; ++i)
    {
        Json::Value pt(Json::arrayValue);
        pt.append(i == 63 ? 1.0 : i / 63.0);
        pt.append((i == 0 || i == 63) ? 0.0 : 0.5);
        pts.append(pt);
    }
    list[0]["shape"] = Json::Value(Json::objectValue);
    list[0]["shape"]["type"] = "KEYFRAME";
    list[0]["shape"]["points"] = pts;
    d["climate_cycles"] = list;
    Loaded l = Load(d);
    ASSERT_TRUE(l.ok) << l.err.Message().AsCStr();
    EXPECT_EQ(l.set.cycles.Size(), 16u);
    EXPECT_EQ(l.set.cycles[0].keyframes.Size(), 64u);
}

TEST(ClimateCyclesFile, TwoPointFlatKeyframeIsAccepted)
{
    Json::Value d = Shipped();
    KeyPts(d) = Points({{0.0, 0.25}, {1.0, 0.25}});
    Loaded l = Load(d);
    ASSERT_TRUE(l.ok) << l.err.Message().AsCStr();
    ASSERT_EQ(l.set.cycles.Size(), 2u);
    EXPECT_EQ(l.set.cycles[1].keyframes.Size(), 2u);
}

// ---- missing and unreadable files ---------------------------------------------------------------------------------

TEST(ClimateCyclesFile, MissingFileIsNoCyclesAndNotAnError)
{
    ClimateCycleSet set = DefaultCycles();
    ClimateCycleError err;
    const ClimateCycleLoadStatus s = LoadClimateCyclesFile("this/does/not/exist/climate_cycles.json",
                                                           FindShipped(kSidecarRel).c_str(), set, err);
    EXPECT_EQ(s, ClimateCycleLoadStatus::Missing);
    EXPECT_EQ(set.cycles.Size(), 0u);
    EXPECT_EQ(std::strlen(err.reason.AsCStr()), 0u);
}

TEST(ClimateCyclesFile, ShippedFilesLoadFromDisk)
{
    ClimateCycleSet set;
    ClimateCycleError err;
    const ClimateCycleLoadStatus s = LoadClimateCyclesFile(FindShipped(kDataRel).c_str(), FindShipped(kSidecarRel).c_str(), set, err);
    EXPECT_EQ(s, ClimateCycleLoadStatus::Loaded) << err.Message().AsCStr();
    EXPECT_EQ(set.cycles.Size(), 2u);
}

TEST(ClimateCyclesFile, MalformedJsonOnDiskIsInvalidWithNoCycles)
{
    const std::filesystem::path p = std::filesystem::temp_directory_path() / "climate_cycles_bad_test.json";
    { std::ofstream out(p, std::ios::binary); out << "{ not json"; }
    ClimateCycleSet set = DefaultCycles();
    ClimateCycleError err;
    const ClimateCycleLoadStatus s = LoadClimateCyclesFile(p.string().c_str(), FindShipped(kSidecarRel).c_str(), set, err);
    std::error_code ec;
    std::filesystem::remove(p, ec);
    EXPECT_EQ(s, ClimateCycleLoadStatus::Invalid);
    EXPECT_EQ(set.cycles.Size(), 0u);
    EXPECT_GT(std::strlen(err.reason.AsCStr()), 0u);
}

// ---- AC 2: rejections ---------------------------------------------------------------------------------------------

TEST(ClimateCyclesFile, RejectsEnvelopeAndUnknownKeys)
{
    RunFaults({
        { "wrong format",            "format",  [](Json::Value& d) { d["format"] = "cow.other"; } },
        { "missing format",          "format",  [](Json::Value& d) { d.removeMember("format"); } },
        { "wrong version",           "version", [](Json::Value& d) { d["version"] = 2; } },
        { "root unknown key",        "extra",   [](Json::Value& d) { d["extra"] = 1; } },
        { "list not array",          "climate_cycles", [](Json::Value& d) { d["climate_cycles"] = 5; } },
        { "removed period",          "climate_cycles[0].period",       [](Json::Value& d) { Cycle(d, 0)["period"] = 4; } },
        { "removed phase_offset",    "climate_cycles[0].phase_offset", [](Json::Value& d) { Cycle(d, 0)["phase_offset"] = 0; } },
        { "moisture amplitude",      "climate_cycles[0].amplitude.moisture", [](Json::Value& d) { Cycle(d, 0)["amplitude"]["moisture"] = 0.1; } },
        { "unknown pattern key",     "climate_cycles[0].pattern.bogus", [](Json::Value& d) { Cycle(d, 0)["pattern"]["bogus"] = 1; } },
        { "pattern key of another type", "climate_cycles[0].pattern.weight_at_pole", [](Json::Value& d) { Cycle(d, 0)["pattern"]["weight_at_pole"] = 1.0; } },
        { "unknown shape key",       "climate_cycles[1].shape.bogus",  [](Json::Value& d) { Cycle(d, 1)["shape"]["bogus"] = 1; } },
        { "record not object",       "climate_cycles[0]",              [](Json::Value& d) { Cycle(d, 0) = 7; } },
    });
}

TEST(ClimateCyclesFile, RejectsBadIdsAndUnknownTypes)
{
    RunFaults({
        { "duplicate id",            "climate_cycles[1].id",           [](Json::Value& d) { Cycle(d, 1)["id"] = "oscillation_4y"; } },
        { "missing id",              "climate_cycles[0].id",           [](Json::Value& d) { Cycle(d, 0).removeMember("id"); } },
        { "empty id",                "climate_cycles[0].id",           [](Json::Value& d) { Cycle(d, 0)["id"] = ""; } },
        { "uppercase id",            "climate_cycles[0].id",           [](Json::Value& d) { Cycle(d, 0)["id"] = "Osc"; } },
        { "space in id",             "climate_cycles[0].id",           [](Json::Value& d) { Cycle(d, 0)["id"] = "a b"; } },
        { "dash in id",              "climate_cycles[0].id",           [](Json::Value& d) { Cycle(d, 0)["id"] = "a-b"; } },
        { "32 char id",              "climate_cycles[0].id",           [](Json::Value& d) { Cycle(d, 0)["id"] = std::string(32, 'a'); } },
        { "numeric id",              "climate_cycles[0].id",           [](Json::Value& d) { Cycle(d, 0)["id"] = 5; } },
        { "unknown shape",           "climate_cycles[0].shape",        [](Json::Value& d) { Cycle(d, 0)["shape"] = "TRIANGLE"; } },
        { "KEYFRAME as bare string", "climate_cycles[0].shape",        [](Json::Value& d) { Cycle(d, 0)["shape"] = "KEYFRAME"; } },
        { "unknown shape object type", "climate_cycles[1].shape.type", [](Json::Value& d) { Cycle(d, 1)["shape"]["type"] = "SAW"; } },
        { "missing shape",           "climate_cycles[0].shape",        [](Json::Value& d) { Cycle(d, 0).removeMember("shape"); } },
        { "unknown pattern type",    "climate_cycles[0].pattern.type", [](Json::Value& d) { Cycle(d, 0)["pattern"]["type"] = "RADIAL"; } },
    });
}

TEST(ClimateCyclesFile, RejectsPeriodPhaseAndCountFaults)
{
    RunFaults({
        { "period too small",        "climate_cycles[0].period_days",  [](Json::Value& d) { Cycle(d, 0)["period_days"] = 6; } },
        { "period too large",        "climate_cycles[0].period_days",  [](Json::Value& d) { Cycle(d, 0)["period_days"] = 36401; } },
        { "period fractional",       "climate_cycles[0].period_days",  [](Json::Value& d) { Cycle(d, 0)["period_days"] = 1456.5; } },
        { "period not a number",     "climate_cycles[0].period_days",  [](Json::Value& d) { Cycle(d, 0)["period_days"] = "1456"; } },
        { "missing period_days",     "climate_cycles[0].period_days",  [](Json::Value& d) { Cycle(d, 0).removeMember("period_days"); } },
        { "phase equals period",     "climate_cycles[0].phase_days",   [](Json::Value& d) { Cycle(d, 0)["phase_days"] = 1456; } },
        { "phase beyond period",     "climate_cycles[1].phase_days",   [](Json::Value& d) { Cycle(d, 1)["phase_days"] = 20000; } },
        { "phase negative",          "climate_cycles[0].phase_days",   [](Json::Value& d) { Cycle(d, 0)["phase_days"] = -1; } },
        { "enabled not bool",        "climate_cycles[0].enabled",      [](Json::Value& d) { Cycle(d, 0)["enabled"] = "yes"; } },
        { "pinned negative",         "climate_cycles[0].pinned_phase_days", [](Json::Value& d) { Cycle(d, 0)["pinned_phase_days"] = -5; } },
        { "regions without ids",     "climate_cycles[0].pattern.ids",  [](Json::Value& d) { Json::Value p(Json::objectValue); p["type"] = "REGIONS"; Cycle(d, 0)["pattern"] = p; } },
        { "region id out of range",  "climate_cycles[0].pattern.ids[1]", [](Json::Value& d) {
              Json::Value p(Json::objectValue); p["type"] = "REGIONS"; p["ids"] = Json::Value(Json::arrayValue); p["ids"].append(1); p["ids"].append(70000);
              Cycle(d, 0)["pattern"] = p; } },
        { "17 cycles",               "climate_cycles", [](Json::Value& d) {
              Json::Value list(Json::arrayValue);
              for (int i = 0; i < 17; ++i) { Json::Value c = Cycle(d, 0); c["id"] = "c" + std::to_string(i); list.append(c); }
              d["climate_cycles"] = list; } },
    });
}

TEST(ClimateCyclesFile, RejectsNonFiniteAndOutOfRangeNumbers)
{
    RunFaults({
        { "NaN temperature",         "climate_cycles[0].amplitude.temperature", [](Json::Value& d) { Cycle(d, 0)["amplitude"]["temperature"] = Nan(); } },
        { "Inf evaporation",         "climate_cycles[1].amplitude.evaporation", [](Json::Value& d) { Cycle(d, 1)["amplitude"]["evaporation"] = Inf(); } },
        { "NaN pattern weight",      "climate_cycles[0].pattern.coast", [](Json::Value& d) { Cycle(d, 0)["pattern"]["coast"] = Nan(); } },
        { "Inf pattern weight",      "climate_cycles[1].pattern.weight_at_pole", [](Json::Value& d) { Cycle(d, 1)["pattern"]["weight_at_pole"] = -Inf(); } },
        { "temperature too high",    "climate_cycles[0].amplitude.temperature", [](Json::Value& d) { Cycle(d, 0)["amplitude"]["temperature"] = 0.31; } },
        { "temperature too low",     "climate_cycles[1].amplitude.temperature", [](Json::Value& d) { Cycle(d, 1)["amplitude"]["temperature"] = -0.31; } },
        { "evaporation too high",    "climate_cycles[0].amplitude.evaporation", [](Json::Value& d) { Cycle(d, 0)["amplitude"]["evaporation"] = 0.91; } },
        { "evaporation too low",     "climate_cycles[1].amplitude.evaporation", [](Json::Value& d) { Cycle(d, 1)["amplitude"]["evaporation"] = -0.91; } },
        { "wind shift too high",     "climate_cycles[0].amplitude.wind_latitude_shift", [](Json::Value& d) { Cycle(d, 0)["amplitude"]["wind_latitude_shift"] = 0.26; } },
        { "wind shift too low",      "climate_cycles[1].amplitude.wind_latitude_shift", [](Json::Value& d) { Cycle(d, 1)["amplitude"]["wind_latitude_shift"] = -0.26; } },
        { "amplitude not object",    "climate_cycles[0].amplitude",    [](Json::Value& d) { Cycle(d, 0)["amplitude"] = 3; } },
    });
}

TEST(ClimateCyclesFile, ErrorOnLaterRecordLeavesEarlierRecordsOut)
{
    Json::Value d = Shipped();
    Cycle(d, 1)["amplitude"]["temperature"] = 9.0;
    Loaded l = Load(d);
    EXPECT_FALSE(l.ok);
    EXPECT_EQ(l.set.cycles.Size(), 0u) << "all-or-nothing: the valid first record must not stay active";
}

// ---- AC 3: keyframe rules -----------------------------------------------------------------------------------------

TEST(ClimateCyclesFile, RejectsEachKeyframeRuleViolation)
{
    RunFaults({
        { "u equal (not strictly increasing)", "climate_cycles[1].shape.points[2].u",
          [](Json::Value& d) { KeyPts(d) = Points({{0.0, 0.0}, {0.6, 1.0}, {0.6, 0.5}, {1.0, 0.0}}); } },
        { "u decreasing", "climate_cycles[1].shape.points[2].u",
          [](Json::Value& d) { KeyPts(d) = Points({{0.0, 0.0}, {0.6, 1.0}, {0.4, 0.5}, {1.0, 0.0}}); } },
        { "first u not 0", "climate_cycles[1].shape.points[0].u",
          [](Json::Value& d) { KeyPts(d) = Points({{0.1, 0.0}, {0.6, 1.0}, {1.0, 0.0}}); } },
        { "last u not 1", "climate_cycles[1].shape.points[2].u",
          [](Json::Value& d) { KeyPts(d) = Points({{0.0, 0.0}, {0.6, 1.0}, {0.9, 0.0}}); } },
        { "u beyond 1", "climate_cycles[1].shape.points[3].u",
          [](Json::Value& d) { KeyPts(d) = Points({{0.0, 0.0}, {0.6, 1.0}, {1.0, 0.0}, {1.2, 0.0}}); } },
        { "first value != last value", "climate_cycles[1].shape.points[2].value",
          [](Json::Value& d) { KeyPts(d) = Points({{0.0, 0.0}, {0.6, 1.0}, {1.0, 0.5}}); } },
        { "one point", "climate_cycles[1].shape.points",
          [](Json::Value& d) { KeyPts(d) = Points({{0.0, 0.0}}); } },
        { "no points", "climate_cycles[1].shape.points",
          [](Json::Value& d) { KeyPts(d) = Json::Value(Json::arrayValue); } },
        { "65 points", "climate_cycles[1].shape.points",
          [](Json::Value& d) {
              Json::Value arr(Json::arrayValue);
              for (int i = 0; i < 65; ++i) { Json::Value pt(Json::arrayValue); pt.append(i / 64.0); pt.append(0.0); arr.append(pt); }
              KeyPts(d) = arr; } },
        { "value above 1", "climate_cycles[1].shape.points[1].value",
          [](Json::Value& d) { KeyPts(d) = Points({{0.0, 0.0}, {0.6, 1.5}, {1.0, 0.0}}); } },
        { "value below -1", "climate_cycles[1].shape.points[1].value",
          [](Json::Value& d) { KeyPts(d) = Points({{0.0, 0.0}, {0.6, -1.5}, {1.0, 0.0}}); } },
        { "NaN value", "climate_cycles[1].shape.points[1].value",
          [](Json::Value& d) { KeyPts(d) = Points({{0.0, 0.0}, {0.6, Nan()}, {1.0, 0.0}}); } },
        { "Inf u", "climate_cycles[1].shape.points[1].u",
          [](Json::Value& d) { KeyPts(d) = Points({{0.0, 0.0}, {Inf(), 1.0}, {1.0, 0.0}}); } },
        { "points missing", "climate_cycles[1].shape.points",
          [](Json::Value& d) { Cycle(d, 1)["shape"].removeMember("points"); } },
        { "point not a pair", "climate_cycles[1].shape.points[1]",
          [](Json::Value& d) { KeyPts(d)[1] = Json::Value(Json::arrayValue); } },
        { "point with three numbers", "climate_cycles[1].shape.points[1]",
          [](Json::Value& d) { KeyPts(d)[1].append(0.0); } },
        { "point component not a number", "climate_cycles[1].shape.points[1].value",
          [](Json::Value& d) { KeyPts(d)[1][1] = "one"; } },
    });
}
