#include <gtest/gtest.h>
#include <DraoiHexWorldAssetBundle/BundleHandOut.h>
#include <DraoiHexWorldAssetBundle/BundleResolver.h>
#include <DraoiHexWorldAssetBundle/CheckBundle.h>
#include <DraoiHexWorldAssetBundle/ParticipantRegistry.h>
#include <DraoiHexWorldAssetBundle/Testing/FakeBundleFileSource.h>
#include <DraoiHexWorldAssetBundle/Testing/FakeParticipant.h>
#include <DiaAttribute/AssetEnvelope.h>
#include <DiaCore/Json/external/json/json.h>

#include <cstdint>
#include <stdexcept>
#include <string>

using namespace Draoi::HexWorld::AssetBundle;
using Draoi::HexWorld::AssetBundle::Testing::FakeBundleFileSource;
using Draoi::HexWorld::AssetBundle::Testing::FakeParticipant;

namespace
{
    class ThrowingParticipant : public FakeParticipant
    {
    public:
        enum class What { StdException, Other };
        ThrowingParticipant(const char* kind, What what) : FakeParticipant(kind), mWhat(what) {}
        bool Apply(const Json::Value&, ApplyReport&) override
        {
            if (mWhat == What::StdException) throw std::runtime_error("boom");
            throw 42;
        }
        Json::Value Capture() const override { throw std::runtime_error("capture boom"); }
    private:
        What mWhat;
    };

    class SilentRefuser : public FakeParticipant
    {
    public:
        explicit SilentRefuser(const char* kind) : FakeParticipant(kind) {}
        bool Apply(const Json::Value&, ApplyReport&) override { return false; }
    };

    BundleParseResult P(const std::string& body)
    {
        return ParseWorldBundle("{\"format\":\"cow.world_bundle\",\"version\":1,\"displayName\":\"Isle\"," + body + "}");
    }

    struct CheckFixture
    {
        FakeBundleFileSource files;
        FakeParticipant terrain{ "t" };
        FakeParticipant weather{ "w", "pack.w" };
        FakeParticipant ecology{ "e", "pack.e" };
        FakeParticipant hydro{ "h", "pack.h" };
        FakeParticipant start{ "s" };
        ParticipantRegistry registry;
        PartKinds kinds;

        CheckFixture()
        {
            registry.Register(&terrain);
            registry.Register(&weather);
            registry.Register(&ecology);
            registry.Register(&hydro);
            registry.Register(&start);
            kinds.terrain = "t";
            kinds.weather = "w";
            kinds.ecology = "e";
            kinds.hydro = "h";
            kinds.startState = "s";
        }

        CheckBundleResult Run(const std::string& body)
        {
            files.Add("Worlds/self.cowworld", "{\"format\":\"cow.world_bundle\",\"version\":1," + body + "}");
            return CheckBundle(files, "self", registry, kinds, "Worlds");
        }
    };
}

TEST(TestBundleEdgeCases, SafeApplyTurnsAStdExceptionIntoARefusalWithItsText)
{
    ThrowingParticipant p("x", ThrowingParticipant::What::StdException);
    ApplyReport report;
    EXPECT_FALSE(SafeApply(p, Json::Value(), report));
    EXPECT_NE(std::string::npos, report.mError.find("boom"));
}

TEST(TestBundleEdgeCases, SafeApplyTurnsANonStdThrowIntoARefusal)
{
    ThrowingParticipant p("x", ThrowingParticipant::What::Other);
    ApplyReport report;
    EXPECT_FALSE(SafeApply(p, Json::Value(), report));
    EXPECT_FALSE(report.mError.empty());
}

TEST(TestBundleEdgeCases, SafeApplyPassesThroughSuccessAndWarnings)
{
    FakeParticipant p("x");
    ApplyReport report;
    Json::Value part(Json::objectValue);
    part["k"] = 1;
    EXPECT_TRUE(SafeApply(p, part, report));
    EXPECT_TRUE(report.mError.empty());
    ASSERT_EQ(1u, p.mCalls.size());
    EXPECT_EQ(1, p.mCalls[0].mPart["k"].asInt());
}

TEST(TestBundleEdgeCases, SafeCaptureOfAThrowingParticipantIsNull)
{
    ThrowingParticipant p("x", ThrowingParticipant::What::StdException);
    EXPECT_TRUE(SafeCapture(p).isNull());
}

TEST(TestBundleEdgeCases, SafeCaptureOfNullCaptureIsNull)
{
    FakeParticipant p("x");
    EXPECT_TRUE(SafeCapture(p).isNull());
}

TEST(TestBundleEdgeCases, ApplyEntryWithAThrowingParticipantReturnsFalse)
{
    ThrowingParticipant p("x", ThrowingParticipant::What::StdException);
    HandOutEntry e;
    e.participant = &p;
    ApplyReport report;
    EXPECT_FALSE(ApplyEntry(e, report));
    EXPECT_FALSE(report.mError.empty());
}

TEST(TestBundleEdgeCases, ApplyEntryReturningFalseWithNoMessageLeavesTheErrorEmptyForTheCallerToWord)
{
    SilentRefuser p("x");
    HandOutEntry e;
    e.participant = &p;
    ApplyReport report;
    EXPECT_FALSE(ApplyEntry(e, report));
    EXPECT_TRUE(report.mError.empty());
}

TEST(TestBundleEdgeCases, ApplyEntryWithNoParticipantIsFalse)
{
    HandOutEntry e;
    ApplyReport report;
    EXPECT_FALSE(ApplyEntry(e, report));
}

TEST(TestBundleEdgeCases, DuplicateKindRegistrationKeepsTheFirstEvenWithADifferentPackFormat)
{
    FakeParticipant first("w", "pack.w");
    FakeParticipant second("w", "pack.other");
    ParticipantRegistry registry;
    ASSERT_TRUE(registry.Register(&first));
    EXPECT_FALSE(registry.Register(&second));
    EXPECT_EQ(&first, registry.Find(Dia::Core::StringCRC("w")));
}

TEST(TestBundleEdgeCases, EveryPartNamingTheBundleItselfIsAnError)
{
    const char* bodies[] = {
        "\"terrain\":{\"baked\":\"Worlds/self.cowworld\"}",
        "\"terrain\":{\"preset\":\"p\",\"seed\":1,\"size\":\"Small\"},\"weather\":\"Worlds/self.cowworld\"",
        "\"terrain\":{\"preset\":\"p\",\"seed\":1,\"size\":\"Small\"},\"ecology\":\"Worlds/self.cowworld\"",
        "\"terrain\":{\"preset\":\"p\",\"seed\":1,\"size\":\"Small\"},\"hydro\":\"Worlds/self.cowworld\"",
        "\"terrain\":{\"preset\":\"p\",\"seed\":1,\"size\":\"Small\"},\"startState\":\"Worlds/self.cowworld\"",
    };
    for (const char* body : bodies)
    {
        CheckFixture f;
        const CheckBundleResult r = f.Run(body);
        EXPECT_FALSE(r.ok) << body;
        ASSERT_FALSE(r.errors.empty()) << body;
        EXPECT_NE(std::string::npos, r.errors[0].find("itself")) << body << " / " << r.errors[0];
    }
}

TEST(TestBundleEdgeCases, CheckBundleIdsWithSeparatorsOrEmptyNeverTouchTheFileSource)
{
    CheckFixture f;
    for (const char* id : { "", "a/b", "a\\b", "../x", "x/.." })
    {
        const CheckBundleResult r = CheckBundle(f.files, id, f.registry, f.kinds, "Worlds");
        EXPECT_FALSE(r.ok) << id;
        ASSERT_EQ(1u, r.errors.size()) << id;
        EXPECT_NE(std::string::npos, r.errors[0].find("invalid bundle id")) << id;
    }
}

TEST(TestBundleEdgeCases, SeedBoundariesRoundTripThroughParseToJsonAndSerialiseStable)
{
    const uint64_t seeds[] = { 0ull, 1ull, 9007199254740991ull, 9007199254740992ull, 9007199254740993ull,
                               9223372036854775807ull, 9223372036854775808ull, 18446744073709551615ull };
    for (const uint64_t seed : seeds)
    {
        const auto r = P("\"terrain\":{\"preset\":\"p\",\"seed\":" + std::to_string(seed) + ",\"size\":\"Small\"}");
        ASSERT_TRUE(r.ok) << seed << ": " << r.error;
        EXPECT_EQ(seed, r.spec.terrain.seed);

        const Json::Value json = ToJson(r.spec);
        EXPECT_TRUE(json["terrain"]["seed"].isUInt64()) << seed;
        EXPECT_EQ(seed, json["terrain"]["seed"].asUInt64());

        const std::string text = Dia::Attribute::SerialiseStable(json);
        EXPECT_NE(std::string::npos, text.find(std::to_string(seed))) << text;
        const auto again = ParseWorldBundle(text);
        ASSERT_TRUE(again.ok) << seed << ": " << again.error;
        EXPECT_EQ(seed, again.spec.terrain.seed);
        EXPECT_EQ(text, Dia::Attribute::SerialiseStable(ToJson(again.spec)));
    }
}

TEST(TestBundleEdgeCases, SeedThatDoesNotFitSixtyFourBitsOrIsAFloatIsRejected)
{
    EXPECT_FALSE(P("\"terrain\":{\"preset\":\"p\",\"seed\":18446744073709551616,\"size\":\"Small\"}").ok);
    EXPECT_FALSE(P("\"terrain\":{\"preset\":\"p\",\"seed\":1e19,\"size\":\"Small\"}").ok);
    EXPECT_FALSE(P("\"terrain\":{\"preset\":\"p\",\"seed\":5.0,\"size\":\"Small\"}").ok);
    EXPECT_FALSE(P("\"terrain\":{\"preset\":\"p\",\"seed\":null,\"size\":\"Small\"}").ok);
    EXPECT_FALSE(P("\"terrain\":{\"preset\":\"p\",\"seed\":true,\"size\":\"Small\"}").ok);
}

TEST(TestBundleEdgeCases, LargeSeedReachesTheTerrainParticipantUnchanged)
{
    FakeParticipant terrain("t");
    ParticipantRegistry registry;
    registry.Register(&terrain);
    PartKinds kinds;
    kinds.terrain = "t";
    CheckBundleResult checked;
    checked.ok = true;
    checked.spec.terrain.isPreset = true;
    checked.spec.terrain.preset = "isle";
    checked.spec.terrain.seed = 18446744073709551615ull;
    checked.spec.terrain.size = WorldSize::Large;
    const BundleHandOutPlan plan = BuildHandOutPlan(checked, registry, kinds);
    ASSERT_TRUE(plan.ok);
    ASSERT_EQ(1u, plan.entries.size());
    EXPECT_EQ(18446744073709551615ull, plan.entries[0].Get()["seed"].asUInt64());
}
