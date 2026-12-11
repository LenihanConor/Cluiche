#include <gtest/gtest.h>
#include <DraoiHexWorldSimRunner/BaselineStore.h>

#include <cmath>
#include <cstring>
#include <initializer_list>
#include <limits>
#include <memory>
#include <string>

using namespace Draoi::HexWorld::SimRunner;
using Dia::Core::StringCRC;
using Dia::Core::Containers::String128;

namespace
{
    constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();
    constexpr double kInf = std::numeric_limits<double>::infinity();

    bool NameOfKnown(void*, StringCRC id, String128& out)
    {
        static const char* kNames[] = { "t1.alpha", "t1.beta", "t1.gamma", "t1.delta", "t1.eps" };
        for (const char* n : kNames)
        {
            if (StringCRC(n) == id)
            {
                out.SetText(n);
                return true;
            }
        }
        return false;
    }

    NameLookup Names()
    {
        NameLookup n;
        n.nameOf = &NameOfKnown;
        return n;
    }

    std::string Text(const BaselineStore& s)
    {
        Json::Value v;
        EXPECT_TRUE(s.Serialize(v));
        Json::StreamWriterBuilder b;
        b["indentation"] = "  ";
        b["precisionType"] = "significant";
        b["precision"] = 17;
        return Json::writeString(b, v);
    }

    Json::Value Envelope()
    {
        Json::Value v(Json::objectValue);
        v["format"] = "draoi.simrunner_baseline";
        v["version"] = 1;
        v["worlds"] = Json::Value(Json::objectValue);
        return v;
    }

    CheckResult Res(const char* id, double measured, CheckState st = CheckState::Pass, CheckKind kind = CheckKind::Default)
    {
        CheckResult r;
        r.id = StringCRC(id);
        r.kind = kind;
        r.state = st;
        r.measured = measured;
        return r;
    }

    using Results = Dia::Core::Containers::DynamicArray<CheckResult>;

    struct RS : Results
    {
        RS(std::initializer_list<CheckResult> list)
        {
            Reserve(static_cast<unsigned int>(list.size()) + 1);
            for (const CheckResult& r : list)
            {
                Add(r);
            }
        }
    };

    BaselineStore LoadedWith(double value, bool thresholdsOnly = false)
    {
        Json::Value v = Envelope();
        v["worlds"]["w1"]["t1.alpha"]["value"] = value;
        if (thresholdsOnly)
        {
            v["worlds"]["w1"]["t1.alpha"]["thresholdsOnly"] = true;
        }
        BaselineStore s;
        BaselineError err;
        EXPECT_TRUE(s.Load(v, err)) << err.message.AsCStr();
        return s;
    }

    CheckState Cmp(const BaselineStore& s, double measured)
    {
        return s.Compare(Res("t1.alpha", measured), StringCRC("w1")).state;
    }
}

TEST(SimRunnerBaseline, LoadValidEnvelopeAndLookup)
{
    Json::Value v = Envelope();
    v["worlds"]["w1"]["t1.alpha"]["value"] = 12.5;
    v["worlds"]["w2"]["t1.alpha"]["value"] = -3.0;
    BaselineStore s;
    BaselineError err;
    ASSERT_TRUE(s.Load(v, err)) << err.message.AsCStr();
    double out = 0;
    ASSERT_TRUE(s.Lookup(StringCRC("w1"), StringCRC("t1.alpha"), out));
    EXPECT_DOUBLE_EQ(out, 12.5);
    ASSERT_TRUE(s.Lookup(StringCRC("w2"), StringCRC("t1.alpha"), out));
    EXPECT_DOUBLE_EQ(out, -3.0);
    EXPECT_FALSE(s.Lookup(StringCRC("w1"), StringCRC("t1.beta"), out));
    EXPECT_FALSE(s.Lookup(StringCRC("w3"), StringCRC("t1.alpha"), out));
}

TEST(SimRunnerBaseline, FailedLoadLeavesStoreByteIdentical)
{
    BaselineStore s = LoadedWith(5.0, true);
    const std::string before = Text(s);

    auto expectRejected = [&](Json::Value bad, const char* what)
    {
        BaselineError err;
        EXPECT_FALSE(s.Load(bad, err)) << what;
        EXPECT_GT(err.message.Length(), 0u) << what;
        EXPECT_EQ(Text(s), before) << what;
    };

    { Json::Value v = Envelope(); v["extra"] = 1; expectRejected(v, "unknown root key"); }
    { Json::Value v = Envelope(); v["worlds"]["w9"]["t1.beta"]["value"] = 1.0; v["worlds"]["w9"]["t1.beta"]["bogus"] = 1; expectRejected(v, "unknown entry key"); }
    { Json::Value v = Envelope(); v["worlds"]["w9"]["t1.beta"]["value"] = kNaN; expectRejected(v, "NaN value"); }
    { Json::Value v = Envelope(); v["worlds"]["w9"]["t1.beta"]["value"] = kInf; expectRejected(v, "inf value"); }
    { Json::Value v = Envelope(); v["format"] = "other"; expectRejected(v, "wrong format"); }
    { Json::Value v = Envelope(); v["version"] = 2; expectRejected(v, "wrong version"); }
    { Json::Value v = Envelope(); v.removeMember("format"); expectRejected(v, "missing format"); }
    { Json::Value v = Envelope(); v.removeMember("worlds"); expectRejected(v, "missing worlds"); }
    { Json::Value v = Envelope(); v["worlds"] = 3; expectRejected(v, "worlds not an object"); }
    { Json::Value v = Envelope(); v["worlds"]["w9"] = 3; expectRejected(v, "world not an object"); }
    { Json::Value v = Envelope(); v["worlds"]["w9"]["t1.beta"] = 3; expectRejected(v, "entry not an object"); }
    { Json::Value v = Envelope(); v["worlds"]["w9"]["t1.beta"]["value"] = "x"; expectRejected(v, "string value"); }
    { Json::Value v = Envelope(); v["worlds"]["w9"]["t1.beta"]["thresholdsOnly"] = true; expectRejected(v, "missing value"); }
    { Json::Value v = Envelope(); v["worlds"]["w9"]["t1.beta"]["value"] = 1.0; v["worlds"]["w9"]["t1.beta"]["thresholdsOnly"] = 1; expectRejected(v, "thresholdsOnly not bool"); }
    { expectRejected(Json::Value(3), "root not an object"); }
    {
        // A failure late in the document must not leave earlier worlds half-loaded.
        Json::Value v = Envelope();
        v["worlds"]["a"]["t1.beta"]["value"] = 1.0;
        v["worlds"]["z"]["t1.beta"]["value"] = kNaN;
        expectRejected(v, "late failure");
    }
}

TEST(SimRunnerBaseline, SuccessfulLoadReplacesPreviousContents)
{
    BaselineStore s = LoadedWith(5.0);
    Json::Value v = Envelope();
    v["worlds"]["w2"]["t1.beta"]["value"] = 7.0;
    BaselineError err;
    ASSERT_TRUE(s.Load(v, err));
    double out;
    EXPECT_FALSE(s.Lookup(StringCRC("w1"), StringCRC("t1.alpha"), out));
    EXPECT_TRUE(s.Lookup(StringCRC("w2"), StringCRC("t1.beta"), out));
}

TEST(SimRunnerBaseline, CompareNoEntryFollowsCheckOwnState)
{
    BaselineStore s;
    auto pass = s.Compare(Res("t1.alpha", 1.0, CheckState::Pass), StringCRC("w1"));
    EXPECT_EQ(pass.state, CheckState::Pass);
    EXPECT_FALSE(pass.recorded);
    auto miss = s.Compare(Res("t1.alpha", 1.0, CheckState::MagnitudeMiss), StringCRC("w1"));
    EXPECT_EQ(miss.state, CheckState::MagnitudeMiss);
    EXPECT_FALSE(miss.recorded);

    BaselineStore other = LoadedWith(5.0);   // entry exists for w1 only
    auto otherWorld = other.Compare(Res("t1.alpha", 1.0, CheckState::Pass), StringCRC("w2"));
    EXPECT_EQ(otherWorld.state, CheckState::Pass);
    EXPECT_FALSE(otherWorld.recorded);
}

TEST(SimRunnerBaseline, CompareRelativeBoundariesInclusive)
{
    BaselineStore s = LoadedWith(100.0);
    EXPECT_TRUE(s.Compare(Res("t1.alpha", 100.0), StringCRC("w1")).recorded);
    EXPECT_EQ(Cmp(s, 100.0), CheckState::Pass);
    EXPECT_EQ(Cmp(s, 110.0), CheckState::Pass);
    EXPECT_EQ(Cmp(s, 90.0), CheckState::Pass);
    EXPECT_EQ(Cmp(s, 110.001), CheckState::MagnitudeMiss);
    EXPECT_EQ(Cmp(s, 89.999), CheckState::MagnitudeMiss);
}

TEST(SimRunnerBaseline, CompareNegativeEntryUsesMagnitude)
{
    BaselineStore s = LoadedWith(-100.0);
    EXPECT_EQ(Cmp(s, -110.0), CheckState::Pass);
    EXPECT_EQ(Cmp(s, -90.0), CheckState::Pass);
    EXPECT_EQ(Cmp(s, -110.001), CheckState::MagnitudeMiss);
}

TEST(SimRunnerBaseline, CompareSmallEntryUsesAbsoluteTolerance)
{
    BaselineStore s = LoadedWith(0.05);
    EXPECT_EQ(Cmp(s, 0.06), CheckState::Pass);
    EXPECT_EQ(Cmp(s, 0.04), CheckState::Pass);
    EXPECT_EQ(Cmp(s, 0.0601), CheckState::MagnitudeMiss);
    EXPECT_EQ(Cmp(s, 0.0399), CheckState::MagnitudeMiss);

    BaselineStore zero = LoadedWith(0.0);
    EXPECT_EQ(Cmp(zero, 0.01), CheckState::Pass);
    EXPECT_EQ(Cmp(zero, -0.01), CheckState::Pass);
    EXPECT_EQ(Cmp(zero, 0.0101), CheckState::MagnitudeMiss);
}

TEST(SimRunnerBaseline, CompareSwitchesToRelativeAtPointOne)
{
    BaselineStore s = LoadedWith(0.1);   // not under 0.1, so relative: +-0.01 as well, 0.1 * 10% = 0.01
    EXPECT_EQ(Cmp(s, 0.11), CheckState::Pass);
    EXPECT_EQ(Cmp(s, 0.1101), CheckState::MagnitudeMiss);
    BaselineStore big = LoadedWith(0.5);   // relative 0.05, wider than 0.01
    EXPECT_EQ(Cmp(big, 0.55), CheckState::Pass);
    EXPECT_EQ(Cmp(big, 0.5501), CheckState::MagnitudeMiss);
}

TEST(SimRunnerBaseline, CompareNonFiniteMeasuredIsMiss)
{
    BaselineStore s = LoadedWith(100.0);
    EXPECT_EQ(Cmp(s, kNaN), CheckState::MagnitudeMiss);
    EXPECT_EQ(Cmp(s, kInf), CheckState::MagnitudeMiss);
    EXPECT_EQ(Cmp(s, -kInf), CheckState::MagnitudeMiss);
    EXPECT_TRUE(s.Compare(Res("t1.alpha", kNaN), StringCRC("w1")).recorded);
}

TEST(SimRunnerBaseline, CompareHardResultNotCompared)
{
    BaselineStore s = LoadedWith(100.0);
    auto hardFail = s.Compare(Res("t1.alpha", 500.0, CheckState::Fail, CheckKind::Hard), StringCRC("w1"));
    EXPECT_EQ(hardFail.state, CheckState::Fail);
    EXPECT_FALSE(hardFail.recorded);
    auto hardPass = s.Compare(Res("t1.alpha", 500.0, CheckState::Pass, CheckKind::Hard), StringCRC("w1"));
    EXPECT_EQ(hardPass.state, CheckState::Pass);
    EXPECT_FALSE(hardPass.recorded);
}

TEST(SimRunnerBaseline, ThresholdsOnlyCarriedThroughLoadAndSerialize)
{
    BaselineStore s = LoadedWith(5.0, true);
    Json::Value v;
    ASSERT_TRUE(s.Serialize(v));
    EXPECT_TRUE(v["worlds"]["w1"]["t1.alpha"]["thresholdsOnly"].asBool());
    BaselineStore plain = LoadedWith(5.0, false);
    ASSERT_TRUE(plain.Serialize(v));
    EXPECT_FALSE(v["worlds"]["w1"]["t1.alpha"].isMember("thresholdsOnly"));
}

TEST(SimRunnerBaseline, RecordAddsEligibleResultsAndRecordThenComparePasses)
{
    BaselineStore s;
    BaselineError err;
    RS rs({ Res("t1.alpha", 10.0), Res("t1.beta", 0.05, CheckState::MagnitudeMiss) });
    ASSERT_TRUE(s.Record(StringCRC("w1"), "w1", rs, Names(), false, err)) << err.message.AsCStr();
    double out;
    ASSERT_TRUE(s.Lookup(StringCRC("w1"), StringCRC("t1.alpha"), out));
    EXPECT_DOUBLE_EQ(out, 10.0);
    ASSERT_TRUE(s.Lookup(StringCRC("w1"), StringCRC("t1.beta"), out));
    EXPECT_DOUBLE_EQ(out, 0.05);
    for (unsigned int i = 0; i < rs.Size(); ++i)
    {
        auto c = s.Compare(rs[i], StringCRC("w1"));
        EXPECT_EQ(c.state, CheckState::Pass);
        EXPECT_TRUE(c.recorded);
    }
}

TEST(SimRunnerBaseline, RecordSkipsIneligibleResults)
{
    BaselineStore s;
    BaselineError err;
    RS rs({
        Res("t1.alpha", 1.0, CheckState::Pending),
        Res("t1.beta", 1.0, CheckState::InvalidWorld),
        Res("t1.gamma", 1.0, CheckState::Fail),
        Res("t1.delta", 1.0, CheckState::Pass, CheckKind::Hard),
        Res("t1.eps", kNaN, CheckState::Pass),
        Res("t1.alpha", kInf, CheckState::MagnitudeMiss) });
    ASSERT_TRUE(s.Record(StringCRC("w1"), "w1", rs, Names(), false, err));
    EXPECT_EQ(s.EntryCount(), 0u);
    ASSERT_TRUE(s.Record(StringCRC("w1"), "w1", rs, Names(), true, err));
    EXPECT_EQ(s.EntryCount(), 0u);
}

TEST(SimRunnerBaseline, RecordIneligibleUnknownNameDoesNotFail)
{
    BaselineStore s;
    BaselineError err;
    RS rs({ Res("unknown.id", 1.0, CheckState::Pending) });
    EXPECT_TRUE(s.Record(StringCRC("w1"), "w1", rs, Names(), false, err));
}

TEST(SimRunnerBaseline, RecordWithoutForceKeepsExistingEntriesByteIdentical)
{
    BaselineStore s;
    BaselineError err;
    ASSERT_TRUE(s.Record(StringCRC("w1"), "w1", RS({ Res("t1.alpha", 10.0) }), Names(), false, err));
    const std::string before = Text(s);

    ASSERT_TRUE(s.Record(StringCRC("w1"), "w1", RS({ Res("t1.alpha", 99.0) }), Names(), false, err));
    EXPECT_EQ(Text(s), before);

    ASSERT_TRUE(s.Record(StringCRC("w1"), "w1", RS({ Res("t1.alpha", 99.0), Res("t1.beta", 2.0) }), Names(), false, err));
    double out;
    ASSERT_TRUE(s.Lookup(StringCRC("w1"), StringCRC("t1.alpha"), out));
    EXPECT_DOUBLE_EQ(out, 10.0);
    ASSERT_TRUE(s.Lookup(StringCRC("w1"), StringCRC("t1.beta"), out));
    EXPECT_DOUBLE_EQ(out, 2.0);
}

TEST(SimRunnerBaseline, RecordForceReplacesAllOfWorldAndLeavesOthers)
{
    BaselineStore s;
    BaselineError err;
    ASSERT_TRUE(s.Record(StringCRC("w1"), "w1", RS({ Res("t1.alpha", 10.0), Res("t1.beta", 20.0) }), Names(), false, err));
    ASSERT_TRUE(s.Record(StringCRC("w2"), "w2", RS({ Res("t1.alpha", 30.0) }), Names(), false, err));

    BaselineStore expected;
    ASSERT_TRUE(expected.Record(StringCRC("w1"), "w1", RS({ Res("t1.alpha", 11.0) }), Names(), false, err));
    ASSERT_TRUE(expected.Record(StringCRC("w2"), "w2", RS({ Res("t1.alpha", 30.0) }), Names(), false, err));

    ASSERT_TRUE(s.Record(StringCRC("w1"), "w1", RS({ Res("t1.alpha", 11.0) }), Names(), true, err));
    double out;
    EXPECT_FALSE(s.Lookup(StringCRC("w1"), StringCRC("t1.beta"), out));   // replaced wholesale, beta gone
    EXPECT_EQ(Text(s), Text(expected));
}

TEST(SimRunnerBaseline, RecordUnknownNameFailsNamingIdAndRecordsNothing)
{
    BaselineStore s;
    BaselineError err;
    ASSERT_TRUE(s.Record(StringCRC("w1"), "w1", RS({ Res("t1.alpha", 10.0) }), Names(), false, err));
    const std::string before = Text(s);

    const StringCRC unknown("not.registered");
    char hex[16];
    std::snprintf(hex, sizeof hex, "%08x", unknown.Value());

    RS rs({ Res("t1.beta", 1.0), Res("not.registered", 2.0) });
    EXPECT_FALSE(s.Record(StringCRC("w1"), "w1", rs, Names(), false, err));
    EXPECT_NE(std::string(err.message.AsCStr()).find(hex), std::string::npos) << err.message.AsCStr();
    EXPECT_EQ(Text(s), before);

    EXPECT_FALSE(s.Record(StringCRC("w1"), "w1", rs, Names(), true, err));   // force must not wipe the world either
    EXPECT_EQ(Text(s), before);

    NameLookup none;
    EXPECT_FALSE(s.Record(StringCRC("w1"), "w1", RS({ Res("t1.beta", 1.0) }), none, false, err));
    EXPECT_EQ(Text(s), before);
}

TEST(SimRunnerBaseline, SerializeSortedKeysAndEnvelope)
{
    BaselineStore s;
    BaselineError err;
    ASSERT_TRUE(s.Record(StringCRC("wb"), "wb", RS({ Res("t1.beta", 2.0), Res("t1.alpha", 1.0) }), Names(), false, err));
    ASSERT_TRUE(s.Record(StringCRC("wa"), "wa", RS({ Res("t1.gamma", 3.0) }), Names(), false, err));
    const std::string t = Text(s);
    EXPECT_LT(t.find("\"wa\""), t.find("\"wb\""));
    EXPECT_LT(t.find("t1.alpha"), t.find("t1.beta"));
    Json::Value v;
    ASSERT_TRUE(s.Serialize(v));
    EXPECT_EQ(v["format"].asString(), "draoi.simrunner_baseline");
    EXPECT_EQ(v["version"].asInt(), 1);
}

TEST(SimRunnerBaseline, SerializeIndependentOfInsertionOrder)
{
    BaselineStore a;
    BaselineStore b;
    BaselineError err;
    ASSERT_TRUE(a.Record(StringCRC("w1"), "w1", RS({ Res("t1.alpha", 1.5), Res("t1.beta", 2.5) }), Names(), false, err));
    ASSERT_TRUE(a.Record(StringCRC("w2"), "w2", RS({ Res("t1.gamma", 3.5) }), Names(), false, err));
    ASSERT_TRUE(b.Record(StringCRC("w2"), "w2", RS({ Res("t1.gamma", 3.5) }), Names(), false, err));
    ASSERT_TRUE(b.Record(StringCRC("w1"), "w1", RS({ Res("t1.beta", 2.5), Res("t1.alpha", 1.5) }), Names(), false, err));
    EXPECT_EQ(Text(a), Text(b));
}

TEST(SimRunnerBaseline, SerializeLoadRoundTripIsExactAt17Digits)
{
    BaselineStore s;
    BaselineError err;
    const double awkward = 0.1 + 0.2;   // 0.30000000000000004
    const double third = 1.0 / 3.0;
    ASSERT_TRUE(s.Record(StringCRC("w1"), "w1", RS({ Res("t1.alpha", awkward), Res("t1.beta", third) }), Names(), false, err));
    const std::string text = Text(s);
    EXPECT_NE(text.find("0.30000000000000004"), std::string::npos) << text;

    Json::CharReaderBuilder rb;
    Json::Value parsed;
    std::string errs;
    std::unique_ptr<Json::CharReader> reader(rb.newCharReader());
    ASSERT_TRUE(reader->parse(text.data(), text.data() + text.size(), &parsed, &errs)) << errs;

    BaselineStore loaded;
    ASSERT_TRUE(loaded.Load(parsed, err)) << err.message.AsCStr();
    double out;
    ASSERT_TRUE(loaded.Lookup(StringCRC("w1"), StringCRC("t1.alpha"), out));
    EXPECT_EQ(out, awkward);
    ASSERT_TRUE(loaded.Lookup(StringCRC("w1"), StringCRC("t1.beta"), out));
    EXPECT_EQ(out, third);
    EXPECT_EQ(Text(loaded), text);
}

TEST(SimRunnerBaseline, SerializeRoundTripKeepsThresholdsOnly)
{
    BaselineStore s = LoadedWith(5.0, true);
    Json::Value v;
    ASSERT_TRUE(s.Serialize(v));
    BaselineStore t;
    BaselineError err;
    ASSERT_TRUE(t.Load(v, err));
    EXPECT_EQ(Text(t), Text(s));
}

TEST(SimRunnerBaseline, SerializeEmptyStore)
{
    BaselineStore s;
    Json::Value v;
    ASSERT_TRUE(s.Serialize(v));
    BaselineStore t;
    BaselineError err;
    EXPECT_TRUE(t.Load(v, err)) << err.message.AsCStr();
    EXPECT_EQ(t.EntryCount(), 0u);
}

// ---- Exhaustive pass (Feature 2 row 7) ----

TEST(SimRunnerBaseline, LoadEmptyWorldsObjectGivesEmptyStore)
{
    BaselineStore s = LoadedWith(5.0);
    BaselineError err;
    ASSERT_TRUE(s.Load(Envelope(), err)) << err.message.AsCStr();
    EXPECT_EQ(s.EntryCount(), 0u);
}

TEST(SimRunnerBaseline, WorldWithZeroEntriesLoadsAndIsDroppedOnSerialize)
{
    Json::Value v = Envelope();
    v["worlds"]["w1"] = Json::Value(Json::objectValue);
    BaselineStore s;
    BaselineError err;
    ASSERT_TRUE(s.Load(v, err)) << err.message.AsCStr();
    EXPECT_EQ(s.EntryCount(), 0u);
    // Documented: an empty world carries no entries, so it is not reproduced by Serialize.
    Json::Value out;
    ASSERT_TRUE(s.Serialize(out));
    EXPECT_FALSE(out["worlds"].isMember("w1"));
}

TEST(SimRunnerBaseline, CompareAtExactlyPointOneUsesRelativeRule)
{
    const BaselineStore s = LoadedWith(0.1);
    EXPECT_EQ(Cmp(s, 0.11), CheckState::Pass);       // +10% relative, inclusive
    EXPECT_EQ(Cmp(s, 0.09), CheckState::Pass);
    EXPECT_EQ(Cmp(s, 0.1101), CheckState::MagnitudeMiss);
    EXPECT_EQ(Cmp(s, 0.0899), CheckState::MagnitudeMiss);
}

TEST(SimRunnerBaseline, CompareJustBelowPointOneUsesAbsoluteRule)
{
    const BaselineStore s = LoadedWith(0.0999);
    EXPECT_EQ(Cmp(s, 0.1099), CheckState::Pass);     // +0.01 absolute (wider than 10% of 0.0999)
    EXPECT_EQ(Cmp(s, 0.1100), CheckState::MagnitudeMiss);
}

TEST(SimRunnerBaseline, CompareZeroEntryUsesAbsoluteTolerance)
{
    const BaselineStore s = LoadedWith(0.0);
    EXPECT_EQ(Cmp(s, 0.0), CheckState::Pass);
    EXPECT_EQ(Cmp(s, 0.01), CheckState::Pass);
    EXPECT_EQ(Cmp(s, -0.01), CheckState::Pass);
    EXPECT_EQ(Cmp(s, 0.0101), CheckState::MagnitudeMiss);
    EXPECT_EQ(Cmp(s, -0.0101), CheckState::MagnitudeMiss);
}

TEST(SimRunnerBaseline, CompareNegativeSmallEntryUsesAbsoluteTolerance)
{
    const BaselineStore s = LoadedWith(-0.05);
    EXPECT_EQ(Cmp(s, -0.06), CheckState::Pass);
    EXPECT_EQ(Cmp(s, -0.04), CheckState::Pass);
    EXPECT_EQ(Cmp(s, -0.0601), CheckState::MagnitudeMiss);
    EXPECT_EQ(Cmp(s, 0.0), CheckState::MagnitudeMiss);
}

TEST(SimRunnerBaseline, CompareNegativeLargeEntryBoundaries)
{
    const BaselineStore s = LoadedWith(-50.0);
    EXPECT_EQ(Cmp(s, -55.0), CheckState::Pass);
    EXPECT_EQ(Cmp(s, -45.0), CheckState::Pass);
    EXPECT_EQ(Cmp(s, -55.01), CheckState::MagnitudeMiss);
    EXPECT_EQ(Cmp(s, -44.99), CheckState::MagnitudeMiss);
}

TEST(SimRunnerBaseline, RecordWorldNameCasingIsADifferentWorld)
{
    BaselineStore s;
    BaselineError err;
    ASSERT_TRUE(s.Record(StringCRC("w1"), "w1", RS({ Res("t1.alpha", 1.0) }), Names(), false, err));
    ASSERT_TRUE(s.Record(StringCRC("W1"), "W1", RS({ Res("t1.alpha", 2.0) }), Names(), false, err));
    EXPECT_EQ(s.EntryCount(), 2u);
    double out = 0;
    ASSERT_TRUE(s.Lookup(StringCRC("w1"), StringCRC("t1.alpha"), out));
    EXPECT_EQ(out, 1.0);
    ASSERT_TRUE(s.Lookup(StringCRC("W1"), StringCRC("t1.alpha"), out));
    EXPECT_EQ(out, 2.0);
    Json::Value v;
    ASSERT_TRUE(s.Serialize(v));
    EXPECT_TRUE(v["worlds"].isMember("w1"));
    EXPECT_TRUE(v["worlds"].isMember("W1"));
}

TEST(SimRunnerBaseline, RecordWithEmptyResultsAddsNothingAndSucceeds)
{
    BaselineStore s = LoadedWith(5.0);
    const std::string before = Text(s);
    BaselineError err;
    EXPECT_TRUE(s.Record(StringCRC("w1"), "w1", RS({}), Names(), false, err));
    EXPECT_EQ(Text(s), before);
}

TEST(SimRunnerBaseline, RecordForceWithEmptyResultsClearsThatWorld)
{
    BaselineStore s;
    BaselineError err;
    ASSERT_TRUE(s.Record(StringCRC("w1"), "w1", RS({ Res("t1.alpha", 1.0) }), Names(), false, err));
    ASSERT_TRUE(s.Record(StringCRC("w2"), "w2", RS({ Res("t1.alpha", 2.0) }), Names(), false, err));
    ASSERT_TRUE(s.Record(StringCRC("w1"), "w1", RS({}), Names(), true, err));
    double out;
    EXPECT_FALSE(s.Lookup(StringCRC("w1"), StringCRC("t1.alpha"), out));
    EXPECT_TRUE(s.Lookup(StringCRC("w2"), StringCRC("t1.alpha"), out));
}

TEST(SimRunnerBaseline, ExtremeDoublesRoundTripBitExactly)
{
    const double values[] = { 1.7976931348623157e308, -1.7976931348623157e308, 2.2250738585072014e-308,
                              4.9406564584124654e-324, 1e-300, 123456789.12345678, 0.0 };
    const char* ids[] = { "t1.alpha", "t1.beta", "t1.gamma", "t1.delta", "t1.eps" };
    BaselineStore s;
    BaselineError err;
    // Seven values over five check ids: spread over two worlds.
    for (int i = 0; i < 5; ++i)
    {
        ASSERT_TRUE(s.Record(StringCRC("w1"), "w1", RS({ Res(ids[i], values[i]) }), Names(), false, err));
    }
    for (int i = 5; i < 7; ++i)
    {
        ASSERT_TRUE(s.Record(StringCRC("w2"), "w2", RS({ Res(ids[i - 5], values[i]) }), Names(), false, err));
    }
    const std::string text = Text(s);
    Json::CharReaderBuilder rb;
    Json::Value parsed;
    std::string errs;
    std::unique_ptr<Json::CharReader> reader(rb.newCharReader());
    ASSERT_TRUE(reader->parse(text.data(), text.data() + text.size(), &parsed, &errs)) << errs;
    BaselineStore loaded;
    ASSERT_TRUE(loaded.Load(parsed, err)) << err.message.AsCStr();
    for (int i = 0; i < 5; ++i)
    {
        double out = 1.0;
        ASSERT_TRUE(loaded.Lookup(StringCRC("w1"), StringCRC(ids[i]), out));
        EXPECT_EQ(std::memcmp(&out, &values[i], sizeof out), 0) << "w1 " << ids[i] << " " << out;
    }
    for (int i = 5; i < 7; ++i)
    {
        double out = 1.0;
        ASSERT_TRUE(loaded.Lookup(StringCRC("w2"), StringCRC(ids[i - 5]), out));
        EXPECT_EQ(std::memcmp(&out, &values[i], sizeof out), 0) << "w2 " << ids[i - 5] << " " << out;
    }
    EXPECT_EQ(Text(loaded), text);
}

TEST(SimRunnerBaseline, LoadTwiceReplacesNeverMerges)
{
    // Documented: Load replaces the whole store; entries absent from the second document are gone.
    BaselineStore s;
    BaselineError err;
    Json::Value a = Envelope();
    a["worlds"]["w1"]["t1.alpha"]["value"] = 1.0;
    a["worlds"]["w1"]["t1.beta"]["value"] = 2.0;
    Json::Value b = Envelope();
    b["worlds"]["w1"]["t1.alpha"]["value"] = 9.0;
    ASSERT_TRUE(s.Load(a, err));
    ASSERT_TRUE(s.Load(b, err));
    EXPECT_EQ(s.EntryCount(), 1u);
    double out = 0;
    ASSERT_TRUE(s.Lookup(StringCRC("w1"), StringCRC("t1.alpha"), out));
    EXPECT_EQ(out, 9.0);
    EXPECT_FALSE(s.Lookup(StringCRC("w1"), StringCRC("t1.beta"), out));
}

TEST(SimRunnerBaseline, LoadRejectsEmptyAndOverlongNames)
{
    BaselineStore s = LoadedWith(5.0);
    const std::string before = Text(s);
    BaselineError err;
    Json::Value v = Envelope();
    v["worlds"][""]["t1.alpha"]["value"] = 1.0;
    EXPECT_FALSE(s.Load(v, err));
    Json::Value w = Envelope();
    w["worlds"]["w1"][std::string(200, 'x')]["value"] = 1.0;
    EXPECT_FALSE(s.Load(w, err));
    EXPECT_EQ(Text(s), before);
}

TEST(SimRunnerBaseline, LoadAcceptsIntegerValues)
{
    Json::Value v = Envelope();
    v["worlds"]["w1"]["t1.alpha"]["value"] = 7;
    BaselineStore s;
    BaselineError err;
    ASSERT_TRUE(s.Load(v, err)) << err.message.AsCStr();
    double out = 0;
    ASSERT_TRUE(s.Lookup(StringCRC("w1"), StringCRC("t1.alpha"), out));
    EXPECT_EQ(out, 7.0);
}

TEST(SimRunnerBaseline, RecordRejectsInvalidWorldName)
{
    BaselineStore s;
    BaselineError err;
    EXPECT_FALSE(s.Record(StringCRC("w1"), "", RS({ Res("t1.alpha", 1.0) }), Names(), false, err));
    EXPECT_GT(err.message.Length(), 0u);
    EXPECT_FALSE(s.Record(StringCRC("w1"), nullptr, RS({ Res("t1.alpha", 1.0) }), Names(), false, err));
    EXPECT_FALSE(s.Record(StringCRC("w1"), std::string(300, 'w').c_str(), RS({ Res("t1.alpha", 1.0) }), Names(), false, err));
    EXPECT_EQ(s.EntryCount(), 0u);
}

TEST(SimRunnerBaseline, RecordWithNoNameLookupFailsAtomically)
{
    BaselineStore s;
    BaselineError err;
    NameLookup none;
    EXPECT_FALSE(s.Record(StringCRC("w1"), "w1", RS({ Res("t1.alpha", 1.0) }), none, false, err));
    EXPECT_GT(err.message.Length(), 0u);
    EXPECT_EQ(s.EntryCount(), 0u);
}

TEST(SimRunnerBaseline, RecordDuplicateIdWithinResultsKeepsFirst)
{
    BaselineStore s;
    BaselineError err;
    ASSERT_TRUE(s.Record(StringCRC("w1"), "w1", RS({ Res("t1.alpha", 1.0), Res("t1.alpha", 2.0) }), Names(), false, err));
    EXPECT_EQ(s.EntryCount(), 1u);
    double out = 0;
    ASSERT_TRUE(s.Lookup(StringCRC("w1"), StringCRC("t1.alpha"), out));
    EXPECT_EQ(out, 1.0);
}

TEST(SimRunnerBaseline, NegativeZeroNormalisesToZeroAcrossRoundTrip)
{
    // Documented: jsoncpp reads "-0" back as integer 0, so the sign of a zero baseline is not preserved.
    // Compare uses fabs and absolute tolerance for small entries, so behaviour is unchanged.
    BaselineStore s;
    BaselineError err;
    ASSERT_TRUE(s.Record(StringCRC("w1"), "w1", RS({ Res("t1.alpha", -0.0) }), Names(), false, err));
    Json::Value v;
    ASSERT_TRUE(s.Serialize(v));
    Json::StreamWriterBuilder b;
    b["precisionType"] = "significant";
    b["precision"] = 17;
    const std::string text = Json::writeString(b, v);
    Json::CharReaderBuilder rb;
    Json::Value parsed;
    std::string errs;
    std::unique_ptr<Json::CharReader> reader(rb.newCharReader());
    ASSERT_TRUE(reader->parse(text.data(), text.data() + text.size(), &parsed, &errs)) << errs;
    BaselineStore loaded;
    ASSERT_TRUE(loaded.Load(parsed, err));
    double out = 1.0;
    ASSERT_TRUE(loaded.Lookup(StringCRC("w1"), StringCRC("t1.alpha"), out));
    EXPECT_EQ(out, 0.0);
    EXPECT_EQ(Cmp(loaded, 0.005) , CheckState::Pass);
}
