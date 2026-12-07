#include <gtest/gtest.h>
#include <DraoiHexWorldSimRunner/AtomicWrite.h>
#include <DraoiHexWorldSimRunner/RunReport.h>

#include <cmath>
#include <filesystem>
#include <fstream>
#include <limits>
#include <memory>
#include <sstream>
#include <string>

using namespace Draoi::HexWorld::SimRunner;
using Dia::Core::StringCRC;

namespace
{
    namespace fs = std::filesystem;

    void AddCheck(RunReport& r, const char* name, CheckKind kind, CheckState state, double measured, const char* reopen = "")
    {
        ReportCheck c;
        c.name.SetText(name);
        c.result.id = StringCRC(name);
        c.result.test = 1;
        c.result.kind = kind;
        c.result.state = state;
        c.result.measured = measured;
        c.result.threshold = 0.5;
        c.result.detail.SetText("detail text");
        c.result.reopenSection.SetText(reopen);
        AppendTo(r.checks, c);
    }

    void Name(Dia::Core::Containers::DynamicArray<Dia::Core::Containers::String128>& list, const char* n)
    {
        AppendTo(list, Dia::Core::Containers::String128(n));
    }

    void FillEdgeCases(RunReport& r)
    {
        r.edgeCases.sim.SetText("weather");
        EdgeCaseEntry a;
        a.id.SetText("EC-01");
        a.covered = true;
        a.runs.Add(Dia::Core::Containers::String64("primary"));
        AppendTo(r.edgeCases.cases, a);
        EdgeCaseEntry b;
        b.id.SetText("EC-02");
        b.covered = false;
        b.reason.SetText("not run");
        AppendTo(r.edgeCases.cases, b);
    }

    void Fill(RunReport& r)
    {
        r.verdict = Verdict::HardFail;
        r.world.id.SetText("w1");
        r.world.preset.SetText("Small");
        r.world.seed = 123456789012ull;
        r.world.size = 64;
        r.world.revision.SetText("rev7");
        ReportRun run;
        run.id.SetText("primary");
        run.weeks = 52;
        run.executor.SetText("inline");
        run.elapsedMs = 12.5;
        AppendTo(r.runs, run);
        AddCheck(r, "t1.hard", CheckKind::Hard, CheckState::Fail, std::numeric_limits<double>::quiet_NaN(), "section 4");
        AddCheck(r, "t1.pass", CheckKind::Default, CheckState::Pass, 0.25);
        AddCheck(r, "t1.hardpass", CheckKind::Hard, CheckState::Pass, 1.0);
        Name(r.baseline.recorded, "t1.pass");
        Name(r.baseline.missed, "t1.miss");
        Name(r.baseline.unrecorded, "t1.new");
        FillEdgeCases(r);
        r.environment.build.SetText("Debug");
        r.environment.cores = 8;
        r.environment.workerCap = 4;
        r.environment.gitRevision.SetText("abc123");
    }

    std::string Bytes(const RunReport& r, bool env)
    {
        Dia::Core::Containers::DynamicArray<char> b;
        SerializeReport(r, env, b);
        return std::string(b.Size() ? &b[0] : "", b.Size());
    }

    std::string Text(const Json::Value& v)
    {
        Json::StreamWriterBuilder b;
        return Json::writeString(b, v);
    }

    const Json::Value* FindCheck(const Json::Value& root, const char* name)
    {
        for (const Json::Value& c : root["checks"])
        {
            if (c["name"].asString() == name)
            {
                return &c;
            }
        }
        return nullptr;
    }
}

TEST(SimRunnerReport, CarriesEverySection)
{
    RunReport r;
    Fill(r);
    r.hasPerformance = true;
    r.performance.maxStepMs = 3.0;
    r.performance.meanStepMs = 1.0;
    r.performance.p95StepMs = 2.0;
    r.performance.wallMs = 99.0;
    r.performance.label = PerformanceLabel::Over;
    r.hasSimBlock = true;
    r.simBlock = Json::Value(Json::objectValue);
    r.simBlock["custom"] = 5;
    Json::Value j;
    BuildReportJson(r, j);

    EXPECT_EQ(j["format"].asString(), "draoi.simrunner_report");
    EXPECT_EQ(j["version"].asInt(), 1);
    EXPECT_EQ(j["verdict"].asString(), "hardFail");
    EXPECT_EQ(j["world"]["id"].asString(), "w1");
    EXPECT_EQ(j["world"]["preset"].asString(), "Small");
    EXPECT_EQ(j["world"]["seed"].asUInt64(), 123456789012ull);
    EXPECT_EQ(j["world"]["size"].asUInt(), 64u);
    EXPECT_EQ(j["world"]["revision"].asString(), "rev7");
    ASSERT_EQ(j["runs"].size(), 1u);
    EXPECT_EQ(j["runs"][0u]["id"].asString(), "primary");
    EXPECT_EQ(j["runs"][0u]["weeks"].asUInt(), 52u);
    EXPECT_EQ(j["runs"][0u]["executor"].asString(), "inline");
    EXPECT_DOUBLE_EQ(j["runs"][0u]["elapsedMs"].asDouble(), 12.5);
    ASSERT_EQ(j["checks"].size(), 3u);
    EXPECT_EQ(j["baseline"]["recorded"][0u].asString(), "t1.pass");
    EXPECT_EQ(j["baseline"]["missed"][0u].asString(), "t1.miss");
    EXPECT_EQ(j["baseline"]["unrecorded"][0u].asString(), "t1.new");
    EXPECT_EQ(j["edgeCases"]["cases"].size(), 2u);
    EXPECT_EQ(j["performance"]["label"].asString(), "over");
    EXPECT_DOUBLE_EQ(j["performance"]["p95StepMs"].asDouble(), 2.0);
    EXPECT_EQ(j["sim"]["custom"].asInt(), 5);
    EXPECT_EQ(j["environment"]["build"].asString(), "Debug");
    EXPECT_EQ(j["environment"]["cores"].asUInt(), 8u);
    EXPECT_EQ(j["environment"]["workerCap"].asUInt(), 4u);
    EXPECT_EQ(j["environment"]["gitRevision"].asString(), "abc123");
}

TEST(SimRunnerReport, ChecksKeepGivenOrderAndFields)
{
    RunReport r;
    Fill(r);
    Json::Value j;
    BuildReportJson(r, j);
    EXPECT_EQ(j["checks"][0u]["name"].asString(), "t1.hard");
    EXPECT_EQ(j["checks"][1u]["name"].asString(), "t1.pass");
    EXPECT_EQ(j["checks"][2u]["name"].asString(), "t1.hardpass");
    EXPECT_EQ(j["checks"][1u]["state"].asString(), "pass");
    EXPECT_EQ(j["checks"][1u]["kind"].asString(), "default");
    EXPECT_DOUBLE_EQ(j["checks"][1u]["measured"].asDouble(), 0.25);
    EXPECT_DOUBLE_EQ(j["checks"][1u]["threshold"].asDouble(), 0.5);
    EXPECT_EQ(j["checks"][1u]["detail"].asString(), "detail text");
    EXPECT_EQ(j["checks"][0u]["state"].asString(), "fail");
    EXPECT_TRUE(j["checks"][0u]["measured"].isNull());   // NaN is not valid JSON
}

TEST(SimRunnerReport, HardFailCarriesReopenSectionPassDoesNot)
{
    RunReport r;
    Fill(r);
    Json::Value j;
    BuildReportJson(r, j);
    const Json::Value* fail = FindCheck(j, "t1.hard");
    const Json::Value* pass = FindCheck(j, "t1.pass");
    const Json::Value* hardPass = FindCheck(j, "t1.hardpass");
    ASSERT_TRUE(fail && pass && hardPass);
    ASSERT_TRUE(fail->isMember("reopenSection"));
    EXPECT_EQ((*fail)["reopenSection"].asString(), "section 4");
    EXPECT_FALSE(pass->isMember("reopenSection"));
    EXPECT_FALSE(hardPass->isMember("reopenSection"));
}

TEST(SimRunnerReport, PerformanceAndSimBlockAreOptional)
{
    RunReport r;
    Fill(r);
    Json::Value j;
    BuildReportJson(r, j);
    EXPECT_FALSE(j.isMember("performance"));
    EXPECT_FALSE(j.isMember("sim"));
}

TEST(SimRunnerReport, EmptyReportStillHasEverySection)
{
    RunReport r;
    Json::Value j;
    BuildReportJson(r, j);
    for (const char* k : { "format", "version", "verdict", "world", "runs", "checks", "baseline", "edgeCases", "environment" })
    {
        EXPECT_TRUE(j.isMember(k)) << k;
    }
    EXPECT_TRUE(j["runs"].isArray());
    EXPECT_TRUE(j["baseline"]["recorded"].isArray());
}

TEST(SimRunnerReport, VerdictNames)
{
    EXPECT_STREQ(VerdictName(Verdict::Pass), "pass");
    EXPECT_STREQ(VerdictName(Verdict::MagnitudeMisses), "magnitudeMisses");
    EXPECT_STREQ(VerdictName(Verdict::Incomplete), "incomplete");
    EXPECT_STREQ(VerdictName(Verdict::HardFail), "hardFail");
    EXPECT_STREQ(VerdictName(Verdict::InvalidWorld), "invalidWorld");
    EXPECT_STREQ(VerdictName(Verdict::Cancelled), "cancelled");
}

TEST(SimRunnerReport, ByteIdenticalOnRepeatIgnoringEnvironment)
{
    RunReport a;
    RunReport b;
    Fill(a);
    Fill(b);
    b.environment.build.SetText("Release");
    b.environment.cores = 64;
    b.environment.gitRevision.SetText("zzz");
    EXPECT_EQ(Bytes(a, false), Bytes(b, false));
    EXPECT_EQ(Bytes(a, true), Bytes(a, true));
    EXPECT_NE(Bytes(a, true), Bytes(b, true));
    EXPECT_EQ(Bytes(a, false).find("environment"), std::string::npos);
    EXPECT_NE(Bytes(a, true).find("environment"), std::string::npos);
}

TEST(SimRunnerReport, EmbeddedEdgeCasesReproduceTable)
{
    RunReport r;
    Fill(r);
    Json::Value j;
    BuildReportJson(r, j);
    Json::Value direct;
    r.edgeCases.ToJson(direct);
    EXPECT_EQ(Text(j["edgeCases"]), Text(direct));

    EdgeCaseTable back;
    EdgeCaseError err;
    ASSERT_TRUE(back.Parse(j["edgeCases"], err)) << err.message.AsCStr();
    EXPECT_EQ(back.cases.Size(), 2u);
}

TEST(SimRunnerReport, WrittenThroughAtomicWriteReadsBackEqual)
{
    RunReport r;
    Fill(r);
    const fs::path dir = fs::temp_directory_path() / "SimRunnerReport_atomic";
    std::error_code ec;
    fs::remove_all(dir, ec);
    fs::create_directories(dir);
    const std::string path = (dir / "report.json").string();

    Dia::Core::Containers::DynamicArray<char> bytes;
    SerializeReport(r, true, bytes);
    ASSERT_GT(bytes.Size(), 0u);
    AtomicWriteError err;
    ASSERT_TRUE(AtomicWrite(path.c_str(), &bytes[0], bytes.Size(), err, nullptr)) << err.message.AsCStr();

    std::ifstream in(path, std::ios::binary);
    std::stringstream ss;
    ss << in.rdbuf();
    EXPECT_EQ(ss.str(), Bytes(r, true));

    Json::Value parsed;
    Json::CharReaderBuilder rb;
    std::string errs;
    std::istringstream is(ss.str());
    ASSERT_TRUE(Json::parseFromStream(rb, is, &parsed, &errs)) << errs;
    Json::Value built;
    BuildReportJson(r, built);
    EXPECT_EQ(Text(parsed), Text(built));
    fs::remove_all(dir, ec);
}

// ---- Exhaustive pass (Feature 2 row 7) ----

TEST(SimRunnerReport, ZeroChecksAndZeroRunsRenderEmptyArrays)
{
    RunReport r;
    Fill(r);
    r.checks.RemoveAll();
    r.runs.RemoveAll();
    Json::Value j;
    BuildReportJson(r, j);
    EXPECT_TRUE(j["checks"].isArray());
    EXPECT_EQ(j["checks"].size(), 0u);
    EXPECT_TRUE(j["runs"].isArray());
    EXPECT_EQ(j["runs"].size(), 0u);
}

TEST(SimRunnerReport, NonFiniteNumbersRenderNullEverywhere)
{
    const double nan = std::numeric_limits<double>::quiet_NaN();
    const double inf = std::numeric_limits<double>::infinity();
    RunReport r;
    Fill(r);
    AddCheck(r, "t1.nan", CheckKind::Default, CheckState::MagnitudeMiss, nan);
    AddCheck(r, "t1.inf", CheckKind::Default, CheckState::MagnitudeMiss, -inf);
    r.checks[4].result.threshold = inf;
    r.runs[0].elapsedMs = nan;
    r.hasPerformance = true;
    r.performance.maxStepMs = inf;
    r.performance.meanStepMs = nan;
    r.performance.p95StepMs = 1.5;
    r.performance.wallMs = -inf;
    Json::Value j;
    BuildReportJson(r, j);
    EXPECT_TRUE((*FindCheck(j, "t1.nan"))["measured"].isNull());
    EXPECT_TRUE((*FindCheck(j, "t1.inf"))["measured"].isNull());
    EXPECT_TRUE((*FindCheck(j, "t1.inf"))["threshold"].isNull());
    EXPECT_TRUE(j["runs"][0u]["elapsedMs"].isNull());
    EXPECT_TRUE(j["performance"]["maxStepMs"].isNull());
    EXPECT_TRUE(j["performance"]["meanStepMs"].isNull());
    EXPECT_TRUE(j["performance"]["wallMs"].isNull());
    EXPECT_DOUBLE_EQ(j["performance"]["p95StepMs"].asDouble(), 1.5);
    const std::string bytes = Bytes(r, true);
    EXPECT_EQ(bytes.find("NaN"), std::string::npos);
    EXPECT_EQ(bytes.find("Infinity"), std::string::npos);
    EXPECT_EQ(bytes.find(": nan"), std::string::npos);
    EXPECT_EQ(bytes.find(": inf"), std::string::npos);
    EXPECT_EQ(bytes.find(": -inf"), std::string::npos);
}

TEST(SimRunnerReport, ReopenSectionOnlyOnHardFailEvenWhenStringSet)
{
    RunReport r;
    AddCheck(r, "hard.pass", CheckKind::Hard, CheckState::Pass, 1.0, "section 9");
    AddCheck(r, "hard.pending", CheckKind::Hard, CheckState::Pending, 1.0, "section 9");
    AddCheck(r, "hard.invalid", CheckKind::Hard, CheckState::InvalidWorld, 1.0, "section 9");
    AddCheck(r, "def.pass", CheckKind::Default, CheckState::Pass, 1.0, "section 9");
    AddCheck(r, "def.fail", CheckKind::Default, CheckState::Fail, 1.0, "section 9");
    AddCheck(r, "def.miss", CheckKind::Default, CheckState::MagnitudeMiss, 1.0, "section 9");
    AddCheck(r, "hard.fail", CheckKind::Hard, CheckState::Fail, 1.0, "section 9");
    Json::Value j;
    BuildReportJson(r, j);
    for (const char* n : { "hard.pass", "hard.pending", "hard.invalid", "def.pass", "def.fail", "def.miss" })
    {
        ASSERT_TRUE(FindCheck(j, n)) << n;
        EXPECT_FALSE(FindCheck(j, n)->isMember("reopenSection")) << n;
    }
    ASSERT_TRUE(FindCheck(j, "hard.fail")->isMember("reopenSection"));
    EXPECT_EQ((*FindCheck(j, "hard.fail"))["reopenSection"].asString(), "section 9");
}

TEST(SimRunnerReport, OverlongNamesTruncateWithoutBreakingJson)
{
    const std::string longText(500, 'n');
    RunReport r;
    Fill(r);
    r.world.id.SetText(longText.c_str());
    r.checks[0].name.SetText(longText.c_str());
    r.checks[0].result.detail.SetText(longText.c_str());
    Name(r.baseline.recorded, longText.c_str());
    r.edgeCases.sim.SetText(longText.c_str());
    const std::string bytes = Bytes(r, true);
    Json::CharReaderBuilder rb;
    Json::Value parsed;
    std::string errs;
    std::unique_ptr<Json::CharReader> reader(rb.newCharReader());
    ASSERT_TRUE(reader->parse(bytes.data(), bytes.data() + bytes.size(), &parsed, &errs)) << errs;
    EXPECT_LT(parsed["world"]["id"].asString().size(), 64u);
    EXPECT_LT(parsed["checks"][0u]["name"].asString().size(), 64u);
    EXPECT_LT(parsed["checks"][0u]["detail"].asString().size(), 256u);
}

TEST(SimRunnerReport, ManyEntriesBeyondInitialCapacity)
{
    RunReport r;
    for (int i = 0; i < 40; ++i)
    {
        AddCheck(r, ("t1.c" + std::to_string(i)).c_str(), CheckKind::Default, CheckState::Pass, i);
        Name(r.baseline.recorded, ("t1.c" + std::to_string(i)).c_str());
    }
    Json::Value j;
    BuildReportJson(r, j);
    ASSERT_EQ(j["checks"].size(), 40u);
    EXPECT_EQ(j["checks"][39u]["name"].asString(), "t1.c39");
    EXPECT_EQ(j["baseline"]["recorded"].size(), 40u);
}

TEST(SimRunnerReport, EnvironmentFlagOnlyChangesEnvironmentBlock)
{
    RunReport r;
    Fill(r);
    Json::Value with;
    Json::Value without;
    BuildReportJson(r, with, true);
    BuildReportJson(r, without, false);
    ASSERT_TRUE(with.isMember("environment"));
    EXPECT_FALSE(without.isMember("environment"));
    with.removeMember("environment");
    EXPECT_EQ(Text(with), Text(without));
}

TEST(SimRunnerReport, SerializedTextReparsesToEqualValue)
{
    RunReport r;
    Fill(r);
    r.hasPerformance = true;
    r.performance.maxStepMs = 0.1 + 0.2;
    r.performance.label = PerformanceLabel::Over;
    r.hasSimBlock = true;
    r.simBlock = Json::Value(Json::objectValue);
    r.simBlock["note"] = "free form";
    r.simBlock["n"] = 3;
    AddCheck(r, "t1.third", CheckKind::Default, CheckState::Pass, 1.0 / 3.0);
    Json::Value built;
    BuildReportJson(r, built);
    const std::string bytes = Bytes(r, true);
    Json::CharReaderBuilder rb;
    Json::Value parsed;
    std::string errs;
    std::unique_ptr<Json::CharReader> reader(rb.newCharReader());
    ASSERT_TRUE(reader->parse(bytes.data(), bytes.data() + bytes.size(), &parsed, &errs)) << errs;
    // Compare as text: jsoncpp keeps int and uint as different types, so == on a re-parsed tree is too strict.
    Json::StreamWriterBuilder wb;
    wb["indentation"] = "  ";
    wb["precisionType"] = "significant";
    wb["precision"] = 17;
    EXPECT_EQ(Json::writeString(wb, parsed) + "\n", bytes);
    EXPECT_EQ(Json::writeString(wb, built) + "\n", bytes);
    EXPECT_EQ(parsed["checks"][3u]["measured"].asDouble(), 1.0 / 3.0);
    EXPECT_EQ(bytes.back(), '\n');
}

TEST(SimRunnerReport, SerializeEmptyReportReparses)
{
    RunReport r;
    const std::string bytes = Bytes(r, false);
    Json::CharReaderBuilder rb;
    Json::Value parsed;
    std::string errs;
    std::unique_ptr<Json::CharReader> reader(rb.newCharReader());
    ASSERT_TRUE(reader->parse(bytes.data(), bytes.data() + bytes.size(), &parsed, &errs)) << errs;
    EXPECT_EQ(parsed["format"].asString(), "draoi.simrunner_report");
}

TEST(SimRunnerReport, LargeSeedKeepsAllSixtyFourBits)
{
    RunReport r;
    r.world.seed = 0xFFFFFFFFFFFFFFFFull;
    Json::Value j;
    BuildReportJson(r, j);
    EXPECT_EQ(j["world"]["seed"].asUInt64(), 0xFFFFFFFFFFFFFFFFull);
    const std::string bytes = Bytes(r, false);
    EXPECT_NE(bytes.find("18446744073709551615"), std::string::npos) << bytes;
}
