#include <gtest/gtest.h>
#include <DraoiHexWorldSimRunner/EdgeCaseTable.h>

#include <string>

using namespace Draoi::HexWorld::SimRunner;

namespace
{
    const char* const kIds[] = { "EC-01", "EC-02", "EC-03" };
    const char* const kRuns[] = { "primary", "comparison" };

    NameList Ids() { return NameList{ kIds, 3 }; }
    NameList Runs() { return NameList{ kRuns, 2 }; }

    Json::Value Covered(const char* id, const char* run)
    {
        Json::Value c(Json::objectValue);
        c["id"] = id;
        c["status"] = "covered";
        c["runs"] = Json::Value(Json::arrayValue);
        c["runs"].append(run);
        return c;
    }

    Json::Value Untested(const char* id, const char* reason)
    {
        Json::Value c(Json::objectValue);
        c["id"] = id;
        c["status"] = "untested";
        if (reason)
        {
            c["reason"] = reason;
        }
        return c;
    }

    Json::Value Good()
    {
        Json::Value v(Json::objectValue);
        v["format"] = "draoi.simrunner_edge_cases";
        v["version"] = 1;
        v["sim"] = "weather";
        v["cases"] = Json::Value(Json::arrayValue);
        v["cases"].append(Covered("EC-01", "primary"));
        v["cases"].append(Untested("EC-02", "needs a 3 year run"));
        v["cases"].append(Covered("EC-03", "comparison"));
        return v;
    }

    bool ParseAndValidate(const Json::Value& v, std::string& msg)
    {
        EdgeCaseTable t;
        EdgeCaseError err;
        if (!t.Parse(v, err) || !t.Validate(Ids(), Runs(), err))
        {
            msg = err.message.AsCStr();
            return false;
        }
        return true;
    }

    std::string Text(const Json::Value& v)
    {
        Json::StreamWriterBuilder b;
        return Json::writeString(b, v);
    }
}

TEST(SimRunnerEdgeCases, CorrectTablePasses)
{
    std::string msg;
    EXPECT_TRUE(ParseAndValidate(Good(), msg)) << msg;
}

TEST(SimRunnerEdgeCases, ParseFillsModel)
{
    EdgeCaseTable t;
    EdgeCaseError err;
    ASSERT_TRUE(t.Parse(Good(), err));
    EXPECT_STREQ(t.sim.AsCStr(), "weather");
    ASSERT_EQ(t.cases.Size(), 3u);
    EXPECT_STREQ(t.cases[0].id.AsCStr(), "EC-01");
    EXPECT_TRUE(t.cases[0].covered);
    ASSERT_EQ(t.cases[0].runs.Size(), 1u);
    EXPECT_STREQ(t.cases[0].runs[0].AsCStr(), "primary");
    EXPECT_FALSE(t.cases[1].covered);
    EXPECT_STREQ(t.cases[1].reason.AsCStr(), "needs a 3 year run");
}

TEST(SimRunnerEdgeCases, RejectsMissingId)
{
    Json::Value v = Good();
    Json::Value cases(Json::arrayValue);
    cases.append(v["cases"][0u]);
    cases.append(v["cases"][1u]);
    v["cases"] = cases;
    std::string msg;
    EXPECT_FALSE(ParseAndValidate(v, msg));
    EXPECT_NE(msg.find("EC-03"), std::string::npos) << msg;
}

TEST(SimRunnerEdgeCases, RejectsExtraId)
{
    Json::Value v = Good();
    v["cases"].append(Untested("EC-99", "n/a"));
    std::string msg;
    EXPECT_FALSE(ParseAndValidate(v, msg));
    EXPECT_NE(msg.find("EC-99"), std::string::npos) << msg;
}

TEST(SimRunnerEdgeCases, RejectsDuplicateId)
{
    Json::Value v = Good();
    v["cases"][2u] = Untested("EC-01", "dup");
    std::string msg;
    EXPECT_FALSE(ParseAndValidate(v, msg));
    EXPECT_NE(msg.find("EC-01"), std::string::npos) << msg;
}

TEST(SimRunnerEdgeCases, RejectsUntestedWithoutReason)
{
    Json::Value v = Good();
    v["cases"][1u] = Untested("EC-02", nullptr);
    std::string msg;
    EXPECT_FALSE(ParseAndValidate(v, msg));
    EXPECT_NE(msg.find("EC-02"), std::string::npos) << msg;
}

TEST(SimRunnerEdgeCases, RejectsUntestedWithEmptyReason)
{
    Json::Value v = Good();
    v["cases"][1u] = Untested("EC-02", "");
    std::string msg;
    EXPECT_FALSE(ParseAndValidate(v, msg));
}

TEST(SimRunnerEdgeCases, RejectsCoveredWithoutRuns)
{
    Json::Value v = Good();
    v["cases"][0u].removeMember("runs");
    std::string msg;
    EXPECT_FALSE(ParseAndValidate(v, msg));
    EXPECT_NE(msg.find("EC-01"), std::string::npos) << msg;
}

TEST(SimRunnerEdgeCases, RejectsCoveredWithEmptyRunsArray)
{
    Json::Value v = Good();
    v["cases"][0u]["runs"] = Json::Value(Json::arrayValue);
    std::string msg;
    EXPECT_FALSE(ParseAndValidate(v, msg));
}

TEST(SimRunnerEdgeCases, RejectsUnknownRunId)
{
    Json::Value v = Good();
    v["cases"][0u] = Covered("EC-01", "ghost");
    std::string msg;
    EXPECT_FALSE(ParseAndValidate(v, msg));
    EXPECT_NE(msg.find("ghost"), std::string::npos) << msg;
}

TEST(SimRunnerEdgeCases, RejectsWrongFormat)
{
    Json::Value v = Good();
    v["format"] = "other";
    std::string msg;
    EXPECT_FALSE(ParseAndValidate(v, msg));
}

TEST(SimRunnerEdgeCases, RejectsWrongVersion)
{
    Json::Value v = Good();
    v["version"] = 2;
    std::string msg;
    EXPECT_FALSE(ParseAndValidate(v, msg));
}

TEST(SimRunnerEdgeCases, RejectsUnknownKeys)
{
    std::string msg;
    Json::Value v = Good();
    v["extra"] = 1;
    EXPECT_FALSE(ParseAndValidate(v, msg));
    v = Good();
    v["cases"][0u]["bogus"] = true;
    EXPECT_FALSE(ParseAndValidate(v, msg));
}

TEST(SimRunnerEdgeCases, RejectsNonObjectNodes)
{
    std::string msg;
    EXPECT_FALSE(ParseAndValidate(Json::Value(5), msg));
    Json::Value v = Good();
    v["cases"] = "nope";
    EXPECT_FALSE(ParseAndValidate(v, msg));
    v = Good();
    v["cases"][1u] = 7;
    EXPECT_FALSE(ParseAndValidate(v, msg));
    v = Good();
    v["cases"][0u]["runs"] = "primary";
    EXPECT_FALSE(ParseAndValidate(v, msg));
    v = Good();
    v["cases"][0u]["runs"][0u] = 3;
    EXPECT_FALSE(ParseAndValidate(v, msg));
}

TEST(SimRunnerEdgeCases, RejectsBadStatusAndMissingFields)
{
    std::string msg;
    Json::Value v = Good();
    v["cases"][0u]["status"] = "maybe";
    EXPECT_FALSE(ParseAndValidate(v, msg));
    v = Good();
    v["cases"][0u].removeMember("id");
    EXPECT_FALSE(ParseAndValidate(v, msg));
    v = Good();
    v.removeMember("sim");
    EXPECT_FALSE(ParseAndValidate(v, msg));
}

TEST(SimRunnerEdgeCases, FailedParseLeavesTableUnchanged)
{
    EdgeCaseTable t;
    EdgeCaseError err;
    ASSERT_TRUE(t.Parse(Good(), err));
    Json::Value before;
    t.ToJson(before);

    Json::Value bad = Good();
    bad["cases"][2u]["status"] = "maybe";
    EXPECT_FALSE(t.Parse(bad, err));
    Json::Value after;
    t.ToJson(after);
    EXPECT_EQ(Text(before), Text(after));
}

TEST(SimRunnerEdgeCases, ParseThenToJsonReproducesInput)
{
    EdgeCaseTable t;
    EdgeCaseError err;
    ASSERT_TRUE(t.Parse(Good(), err));
    Json::Value out;
    t.ToJson(out);
    EXPECT_EQ(Text(Good()), Text(out));
}

TEST(SimRunnerEdgeCases, EmptyExpectedListAcceptsEmptyTable)
{
    Json::Value v = Good();
    v["cases"] = Json::Value(Json::arrayValue);
    EdgeCaseTable t;
    EdgeCaseError err;
    ASSERT_TRUE(t.Parse(v, err));
    EXPECT_TRUE(t.Validate(NameList{}, Runs(), err));
}

TEST(SimRunnerEdgeCases, RejectsMoreRunsThanCapacity)
{
    Json::Value v = Good();
    for (int i = 0; i < 9; ++i)
    {
        v["cases"][0u]["runs"].append("primary");
    }
    std::string msg;
    EXPECT_FALSE(ParseAndValidate(v, msg));
}

// ---- Exhaustive pass (Feature 2 row 7) ----

TEST(SimRunnerEdgeCases, EmptyCasesWithEmptyExpectedPassesAndRoundTrips)
{
    Json::Value v = Good();
    v["cases"] = Json::Value(Json::arrayValue);
    EdgeCaseTable t;
    EdgeCaseError err;
    ASSERT_TRUE(t.Parse(v, err));
    EXPECT_EQ(t.cases.Size(), 0u);
    EXPECT_TRUE(t.Validate(NameList{}, NameList{}, err));
    Json::Value out;
    t.ToJson(out);
    EXPECT_EQ(Text(out), Text(v));
}

TEST(SimRunnerEdgeCases, EmptyCasesAgainstNonEmptyExpectedReportsMissing)
{
    Json::Value v = Good();
    v["cases"] = Json::Value(Json::arrayValue);
    std::string msg;
    EXPECT_FALSE(ParseAndValidate(v, msg));
    EXPECT_NE(msg.find("EC-01"), std::string::npos) << msg;
}

TEST(SimRunnerEdgeCases, IdDifferingOnlyInCaseIsADifferentId)
{
    Json::Value v = Good();
    v["cases"][0u]["id"] = "ec-01";
    std::string msg;
    EXPECT_FALSE(ParseAndValidate(v, msg));   // "ec-01" is extra and "EC-01" is missing
    EXPECT_NE(msg.find("ec-01"), std::string::npos) << msg;

    // Both casings present: not a duplicate; each is judged on its own against the expected list.
    Json::Value both = Good();
    both["cases"].append(Covered("ec-01", "primary"));
    EXPECT_FALSE(ParseAndValidate(both, msg));
    EXPECT_NE(msg.find("extra"), std::string::npos) << msg;
}

TEST(SimRunnerEdgeCases, RunsAtCapacityParse)
{
    Json::Value v = Good();
    for (int i = 0; i < 7; ++i)   // already one run; 8 total
    {
        v["cases"][0u]["runs"].append("primary");
    }
    EdgeCaseTable t;
    EdgeCaseError err;
    ASSERT_TRUE(t.Parse(v, err)) << err.message.AsCStr();
    EXPECT_EQ(t.cases[0].runs.Size(), 8u);
    EXPECT_TRUE(t.Validate(Ids(), Runs(), err));
}

TEST(SimRunnerEdgeCases, RunsOverCapacityRejectedWithoutDamage)
{
    EdgeCaseTable t;
    EdgeCaseError err;
    ASSERT_TRUE(t.Parse(Good(), err));
    Json::Value before;
    t.ToJson(before);
    Json::Value v = Good();
    for (int i = 0; i < 8; ++i)   // 9 total
    {
        v["cases"][0u]["runs"].append("primary");
    }
    EXPECT_FALSE(t.Parse(v, err));
    Json::Value after;
    t.ToJson(after);
    EXPECT_EQ(Text(before), Text(after));
}

TEST(SimRunnerEdgeCases, UnknownTopLevelKeyRejected)
{
    Json::Value v = Good();
    v["extra"] = 1;
    EdgeCaseTable t;
    EdgeCaseError err;
    EXPECT_FALSE(t.Parse(v, err));
    EXPECT_NE(std::string(err.message.AsCStr()).find("extra"), std::string::npos) << err.message.AsCStr();
}

TEST(SimRunnerEdgeCases, ParseIntoNonEmptyTableReplacesOnSuccess)
{
    EdgeCaseTable t;
    EdgeCaseError err;
    ASSERT_TRUE(t.Parse(Good(), err));
    Json::Value v = Good();
    v["sim"] = "other";
    v["cases"] = Json::Value(Json::arrayValue);
    v["cases"].append(Untested("EC-09", "later"));
    ASSERT_TRUE(t.Parse(v, err));
    EXPECT_EQ(t.cases.Size(), 1u);
    EXPECT_STREQ(t.sim.AsCStr(), "other");
    EXPECT_STREQ(t.cases[0].id.AsCStr(), "EC-09");
    EXPECT_TRUE(t.cases[0].runs.Size() == 0);
}

TEST(SimRunnerEdgeCases, ParseIntoNonEmptyTableFailureIsAtomicEvenLateInDocument)
{
    EdgeCaseTable t;
    EdgeCaseError err;
    ASSERT_TRUE(t.Parse(Good(), err));
    Json::Value before;
    t.ToJson(before);
    Json::Value bad = Good();
    bad["sim"] = "changed";                              // valid change, must not leak
    bad["cases"][0u]["id"] = "EC-77";                    // valid change, must not leak
    bad["cases"][2u]["runs"] = 5;                        // failure on the last case
    EXPECT_FALSE(t.Parse(bad, err));
    Json::Value after;
    t.ToJson(after);
    EXPECT_EQ(Text(before), Text(after));
}

TEST(SimRunnerEdgeCases, OverlongIdAndSimRejected)
{
    Json::Value v = Good();
    v["cases"][0u]["id"] = std::string(64, 'x');
    EdgeCaseTable t;
    EdgeCaseError err;
    EXPECT_FALSE(t.Parse(v, err));
    Json::Value w = Good();
    w["sim"] = std::string(64, 's');
    EXPECT_FALSE(t.Parse(w, err));
    Json::Value r = Good();
    r["cases"][1u]["reason"] = std::string(256, 'r');
    EXPECT_FALSE(t.Parse(r, err));
}

TEST(SimRunnerEdgeCases, RunsOnUntestedEntryIsAllowedAndKept)
{
    // Documented: Parse/Validate do not reject runs on an untested entry; they are carried unchanged.
    Json::Value v = Good();
    v["cases"][1u]["runs"] = Json::Value(Json::arrayValue);
    v["cases"][1u]["runs"].append("primary");
    EdgeCaseTable t;
    EdgeCaseError err;
    ASSERT_TRUE(t.Parse(v, err));
    EXPECT_TRUE(t.Validate(Ids(), Runs(), err));
    Json::Value out;
    t.ToJson(out);
    EXPECT_EQ(Text(out), Text(v));
}
