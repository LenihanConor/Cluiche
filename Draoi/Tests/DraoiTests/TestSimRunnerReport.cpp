#include <gtest/gtest.h>
#include <DraoiHexWorldSimRunner/AtomicWrite.h>
#include <DraoiHexWorldSimRunner/RunReport.h>

#include <cmath>
#include <filesystem>
#include <fstream>
#include <limits>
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
