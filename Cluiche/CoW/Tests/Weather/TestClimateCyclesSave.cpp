// A4 Climate Cycles, save codec (climate-cycles.md AC 34 codec half, AC 35).
#include <gtest/gtest.h>

#include <DraoiHexWorldWeather/ClimateCycleFile.h>
#include <DraoiHexWorldWeather/ClimateCycles.h>
#include <DraoiHexWorldWeather/Testing/ClimateTestCycles.h>
#include <DraoiHexWorldWeather/Testing/WeatherTestFixtures.h>

#include <cstring>
#include <sstream>
#include <string>

namespace
{
    using namespace Draoi::HexWorld::Weather;
    namespace WT = Draoi::HexWorld::Weather::Testing;
    using Dia::Core::StringCRC;

    WeatherTerrain Terrain()
    {
        WT::HexTerrainOptions o;
        o.latitudeRamp = true;
        return WT::MakeHexTerrain(4, 3, o);
    }

    // alpha (period 100), beta (period 50).
    ClimateCycleSet TwoCycles()
    {
        ClimateCycleSet s;
        s.cycles.Add(WT::MakeSineCycle("alpha", 100, 0.1f));
        s.cycles.Add(WT::MakeSineCycle("beta", 50, 0.1f));
        return s;
    }

    ClimateStartSpec Fractions(const char* id, float f)
    {
        ClimateStartSpec s;
        s.mode = ClimateStartMode::Fraction;
        s.ids.Add(StringCRC(id));
        s.fractions.Add(f);
        return s;
    }

    ClimateCycles Make(const ClimateCycleSet& set, const ClimateStartSpec& start = ClimateStartSpec())
    {
        ClimateCycles c;
        EXPECT_TRUE(c.Initialise(set, Terrain(), start, 1));
        return c;
    }

    ClimatePhaseState StateOf(const ClimateCycles& c, const char* id)
    {
        for (uint32_t i = 0; i < c.GetCycleCount(); ++i)
        {
            if (c.GetPhaseState(i).id == StringCRC(id)) { return c.GetPhaseState(i); }
        }
        ADD_FAILURE() << "no cycle " << id;
        return ClimatePhaseState();
    }

    Json::Value ThroughText(const Json::Value& v)
    {
        Json::StreamWriterBuilder wb;
        wb["indentation"] = "";
        const std::string text = Json::writeString(wb, v);
        Json::Value out;
        Json::CharReaderBuilder rb;
        std::string errs;
        std::istringstream in(text);
        EXPECT_TRUE(Json::parseFromStream(rb, in, &out, &errs)) << errs;
        return out;
    }

    Json::Value Entry(const char* id, bool enabled, Json::UInt phase)
    {
        Json::Value j(Json::objectValue);
        j["id"] = id;
        j["enabled"] = enabled;
        j["phase_days"] = phase;
        return j;
    }

    Json::Value Block(uint64_t hash, std::initializer_list<Json::Value> entries)
    {
        Json::Value b(Json::objectValue);
        b["cycles_hash"] = Json::Value(static_cast<Json::UInt64>(hash));
        Json::Value arr(Json::arrayValue);
        for (const Json::Value& e : entries) { arr.append(e); }
        b["cycles"] = arr;
        return b;
    }

    struct Defect { const char* name; const char* key; Json::Value json; };
}

TEST(ClimateCyclesSave, RoundTripThroughTextKeepsSeedAndPin)
{
    const ClimateCycleSet set = TwoCycles();
    ClimateStartSpec seeded;
    seeded.mode = ClimateStartMode::Seeded;
    ClimateCycles src = Make(set, seeded);
    ASSERT_TRUE(src.Pin(StringCRC("beta"), 17));
    ASSERT_TRUE(src.SetEnabled(StringCRC("alpha"), false));
    const uint64_t hash = HashClimateCycles(set);

    Json::Value json;
    EncodeClimateState(src, set, hash, json);
    const Json::Value parsed = ThroughText(json);

    ClimateCycles dst = Make(set);
    ClimateRestoreReport report;
    ClimateCodecError err;
    ASSERT_TRUE(DecodeClimateState(parsed, hash, set, dst, report, err));
    EXPECT_FALSE(report.hashMismatch);
    EXPECT_EQ(report.droppedIds, 0u);
    EXPECT_EQ(report.reducedPhases, 0u);
    for (const char* id : { "alpha", "beta" })
    {
        const ClimatePhaseState a = StateOf(src, id), b = StateOf(dst, id);
        EXPECT_EQ(a.enabled, b.enabled) << id;
        EXPECT_EQ(a.phaseDays, b.phaseDays) << id;
        EXPECT_EQ(a.pinned, b.pinned) << id;
        EXPECT_EQ(a.pinnedPhaseDays, b.pinnedPhaseDays) << id;
    }
    EXPECT_TRUE(StateOf(dst, "beta").pinned);
    EXPECT_EQ(StateOf(dst, "beta").pinnedPhaseDays, 17u);
    EXPECT_FALSE(StateOf(dst, "alpha").enabled);
}

TEST(ClimateCyclesSave, EncodedShapeHasNoVersionAndPinOnlyWhenPinned)
{
    const ClimateCycleSet set = TwoCycles();
    ClimateCycles c = Make(set);
    ASSERT_TRUE(c.Pin(StringCRC("beta"), 4));
    Json::Value json;
    EncodeClimateState(c, set, 5u, json);
    EXPECT_FALSE(json.isMember("version"));
    EXPECT_EQ(json.getMemberNames().size(), 2u);
    ASSERT_EQ(json["cycles"].size(), 2u);
    EXPECT_STREQ(json["cycles"][0]["id"].asCString(), "alpha");
    EXPECT_FALSE(json["cycles"][0].isMember("pinned_phase_days"));
    EXPECT_TRUE(json["cycles"][1].isMember("pinned_phase_days"));
    EXPECT_EQ(json["cycles"][1]["pinned_phase_days"].asUInt(), 4u);
    EXPECT_FALSE(json["cycles"][0].isMember("version"));
}

TEST(ClimateCyclesSave, HashAbove2Pow53SurvivesTextExactly)
{
    const ClimateCycleSet set = TwoCycles();
    ClimateCycles c = Make(set);
    const uint64_t big = (1ull << 60) + 12345ull;
    Json::Value json;
    EncodeClimateState(c, set, big, json);
    const Json::Value parsed = ThroughText(json);
    ASSERT_TRUE(parsed["cycles_hash"].isUInt64());
    EXPECT_EQ(parsed["cycles_hash"].asUInt64(), big);

    ClimateRestoreReport report;
    ClimateCodecError err;
    ASSERT_TRUE(DecodeClimateState(parsed, big, set, c, report, err));
    EXPECT_FALSE(report.hashMismatch);
}

TEST(ClimateCyclesSave, HashMismatchReportsAndKeepsSavedPhases)
{
    const ClimateCycleSet set = TwoCycles();
    ClimateCycles c = Make(set);
    const Json::Value json = Block(111u, { Entry("alpha", true, 40), Entry("beta", false, 9) });
    ClimateRestoreReport report;
    ClimateCodecError err;
    ASSERT_TRUE(DecodeClimateState(json, 222u, set, c, report, err));
    EXPECT_TRUE(report.hashMismatch);
    EXPECT_EQ(StateOf(c, "alpha").phaseDays, 40u);
    EXPECT_EQ(StateOf(c, "beta").phaseDays, 9u);
    EXPECT_FALSE(StateOf(c, "beta").enabled);
}

TEST(ClimateCyclesSave, SavedIdMissingFromFileIsDroppedAndCounted)
{
    const ClimateCycleSet set = TwoCycles();
    ClimateCycles c = Make(set);
    const Json::Value json = Block(1u, { Entry("alpha", true, 40), Entry("ghost", true, 3), Entry("gone", true, 4) });
    ClimateRestoreReport report;
    ClimateCodecError err;
    ASSERT_TRUE(DecodeClimateState(json, 1u, set, c, report, err));
    EXPECT_EQ(report.droppedIds, 2u);
    EXPECT_EQ(StateOf(c, "alpha").phaseDays, 40u);
    EXPECT_EQ(c.GetCycleCount(), 2u);
}

TEST(ClimateCyclesSave, FileCycleMissingFromSaveKeepsStartPhase)
{
    const ClimateCycleSet set = TwoCycles();
    ClimateCycles c = Make(set, Fractions("beta", 0.5f));   // beta starts at 25
    ASSERT_EQ(StateOf(c, "beta").phaseDays, 25u);
    const Json::Value json = Block(1u, { Entry("alpha", true, 40) });
    ClimateRestoreReport report;
    ClimateCodecError err;
    ASSERT_TRUE(DecodeClimateState(json, 1u, set, c, report, err));
    EXPECT_EQ(StateOf(c, "beta").phaseDays, 25u);
    EXPECT_TRUE(StateOf(c, "beta").enabled);
    EXPECT_FALSE(StateOf(c, "beta").pinned);
    EXPECT_EQ(report.droppedIds, 0u);
}

TEST(ClimateCyclesSave, AbsentBlockRestoresAsNoActiveCyclesWithoutWarning)
{
    const ClimateCycleSet set = TwoCycles();
    for (const Json::Value& absent : { Json::Value(), Json::Value(Json::nullValue) })
    {
        ClimateCycles c = Make(set, Fractions("alpha", 0.3f));
        ClimateRestoreReport report;
        ClimateCodecError err;
        ASSERT_TRUE(DecodeClimateState(absent, 7u, set, c, report, err));
        EXPECT_FALSE(StateOf(c, "alpha").enabled);
        EXPECT_FALSE(StateOf(c, "beta").enabled);
        EXPECT_EQ(report.droppedIds, 0u);
        EXPECT_EQ(report.reducedPhases, 0u);
        EXPECT_FALSE(report.hashMismatch);
        ClimateOffsets o;
        o.Resize(c.GetCellCount());
        c.Evaluate(10, o);
        EXPECT_FALSE(o.active);
    }
}

TEST(ClimateCyclesSave, PhaseAtOrPastPeriodIsReducedWithOneWarning)
{
    const ClimateCycleSet set = TwoCycles();
    ClimateCycles c = Make(set);
    const Json::Value json = Block(1u, { Entry("alpha", true, 250), Entry("beta", true, 10) });   // 250 % 100 = 50
    ClimateRestoreReport report;
    ClimateCodecError err;
    ASSERT_TRUE(DecodeClimateState(json, 1u, set, c, report, err));
    EXPECT_EQ(report.reducedPhases, 1u);
    EXPECT_EQ(StateOf(c, "alpha").phaseDays, 50u);
    EXPECT_EQ(StateOf(c, "beta").phaseDays, 10u);

    // Exactly the period also reduces (to 0).
    ClimateCycles c2 = Make(set);
    ASSERT_TRUE(DecodeClimateState(Block(1u, { Entry("beta", true, 50) }), 1u, set, c2, report, err));
    EXPECT_EQ(report.reducedPhases, 1u);
    EXPECT_EQ(StateOf(c2, "beta").phaseDays, 0u);
}

TEST(ClimateCyclesSave, ValidateRejectsEachDefectAndMutatesNothing)
{
    Json::Value seventeen = Block(1u, {});
    for (int i = 0; i < 17; ++i) { seventeen["cycles"].append(Entry(("c" + std::to_string(i)).c_str(), true, 1)); }

    Json::Value negative = Block(1u, { Entry("alpha", true, 1) });
    negative["cycles"][0]["phase_days"] = -3;
    Json::Value negHash = Block(1u, {});
    negHash["cycles_hash"] = -1;
    Json::Value badEnabled = Block(1u, { Entry("alpha", true, 1) });
    badEnabled["cycles"][0]["enabled"] = "yes";
    Json::Value badPhaseType = Block(1u, { Entry("alpha", true, 1) });
    badPhaseType["cycles"][0]["phase_days"] = "5";
    Json::Value badPin = Block(1u, { Entry("alpha", true, 1) });
    badPin["cycles"][0]["pinned_phase_days"] = 1.5;
    Json::Value badId = Block(1u, { Entry("alpha", true, 1) });
    badId["cycles"][0]["id"] = 5;
    Json::Value noHash = Block(1u, {});
    noHash.removeMember("cycles_hash");
    Json::Value cyclesNotArray = Block(1u, {});
    cyclesNotArray["cycles"] = "x";

    const Defect defects[] = {
        { "17 cycles",      "cycles",                        seventeen },
        { "duplicate id",   "cycles[1].id",                  Block(1u, { Entry("alpha", true, 1), Entry("alpha", true, 2) }) },
        { "empty id",       "cycles[0].id",                  Block(1u, { Entry("", true, 1) }) },
        { "32-char id",     "cycles[0].id",                  Block(1u, { Entry(std::string(32, 'a').c_str(), true, 1) }) },
        { "negative phase", "cycles[0].phase_days",          negative },
        { "negative hash",  "cycles_hash",                   negHash },
        { "enabled type",   "cycles[0].enabled",             badEnabled },
        { "phase type",     "cycles[0].phase_days",          badPhaseType },
        { "pin fraction",   "cycles[0].pinned_phase_days",   badPin },
        { "id type",        "cycles[0].id",                  badId },
        { "hash missing",   "cycles_hash",                   noHash },
        { "cycles type",    "cycles",                        cyclesNotArray },
        { "not an object",  "climate",                       Json::Value(5) },
    };

    const ClimateCycleSet set = TwoCycles();
    for (const Defect& d : defects)
    {
        ClimateCodecError err;
        EXPECT_FALSE(ValidateClimateState(d.json, err)) << d.name;
        EXPECT_STREQ(err.key.AsCStr(), d.key) << d.name;
        EXPECT_GT(std::strlen(err.reason.AsCStr()), 0u) << d.name;

        // Decode of a bad block fails and leaves the cycles as they were.
        ClimateCycles c = Make(set, Fractions("alpha", 0.3f));
        const ClimatePhaseState a0 = StateOf(c, "alpha"), b0 = StateOf(c, "beta");
        ClimateRestoreReport report;
        EXPECT_FALSE(DecodeClimateState(d.json, 1u, set, c, report, err)) << d.name;
        EXPECT_EQ(StateOf(c, "alpha").phaseDays, a0.phaseDays) << d.name;
        EXPECT_EQ(StateOf(c, "alpha").enabled, a0.enabled) << d.name;
        EXPECT_EQ(StateOf(c, "beta").phaseDays, b0.phaseDays) << d.name;
        EXPECT_EQ(StateOf(c, "beta").enabled, b0.enabled) << d.name;
    }
}

TEST(ClimateCyclesSave, ValidateAcceptsGoodAndAbsentBlocks)
{
    ClimateCodecError err;
    EXPECT_TRUE(ValidateClimateState(Json::Value(), err));
    EXPECT_TRUE(ValidateClimateState(Block(1u, {}), err));
    Json::Value full = Block(1u, { Entry("alpha", true, 1) });
    full["cycles"][0]["pinned_phase_days"] = 3;
    EXPECT_TRUE(ValidateClimateState(full, err));
    Json::Value sixteen = Block(1u, {});
    for (int i = 0; i < 16; ++i) { sixteen["cycles"].append(Entry(("c" + std::to_string(i)).c_str(), true, 1)); }
    EXPECT_TRUE(ValidateClimateState(sixteen, err));
    EXPECT_TRUE(ValidateClimateState(Block(1u, { Entry(std::string(31, 'a').c_str(), true, 1) }), err));
}
