#include <gtest/gtest.h>

#include <ApplicationFlow/EditorLaunchOptions.h>
#include <ApplicationFlow/EditorReadiness.h>
#include <DiaCore/Json/external/json/json.h>

#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

// Readiness line (automation-launch.md, task 5): DIA_READY / DIA_FAILED builders, sinks and the once-only reporter.

namespace
{
	using namespace Cluiche::Editor;

	class RecordingSink : public IReadinessSink
	{
	public:
		bool WriteLine(const std::string& line) override { lines.push_back(line); return true; }
		std::vector<std::string> lines;
	};

	Json::Value PayloadOf(const std::string& line, const std::string& prefix)
	{
		EXPECT_EQ(0u, line.find(prefix + " ")) << line;
		Json::Value v;
		Json::Reader r;
		EXPECT_TRUE(r.parse(line.substr(prefix.size() + 1), v)) << line;
		return v;
	}

	ReadinessInfo Info()
	{
		ReadinessInfo i;
		i.app = "CluicheEditor";
		i.pid = 1234;
		i.gatewayPort = 19003;
		i.devtoolsPort = 19222;
		i.session = "20261215-101500-ab12cd34";
		return i;
	}
}

TEST(EditorReadiness, ReadyLineIsPrefixedSingleLineJson)
{
	const std::string line = BuildReadyLine(Info());
	EXPECT_EQ(std::string::npos, line.find('\n'));
	const Json::Value v = PayloadOf(line, "DIA_READY");
	EXPECT_EQ("CluicheEditor", v["app"].asString());
	EXPECT_EQ(1234, v["pid"].asInt());
	EXPECT_EQ(19003, v["gateway_port"].asInt());
	EXPECT_EQ(19222, v["devtools_port"].asInt());
	EXPECT_EQ("20261215-101500-ab12cd34", v["session"].asString());
}

TEST(EditorReadiness, FailedLineEscapesReason)
{
	const std::string line = BuildFailedLine("CluicheEditor", "bad \"port\"\nline2");
	EXPECT_EQ(std::string::npos, line.find('\n'));
	const Json::Value v = PayloadOf(line, "DIA_FAILED");
	EXPECT_EQ("CluicheEditor", v["app"].asString());
	EXPECT_EQ("bad \"port\"\nline2", v["reason"].asString());
}

TEST(EditorReadiness, NullReasonAndSessionAreEmptyStrings)
{
	EXPECT_EQ("", PayloadOf(BuildFailedLine("CluicheEditor", nullptr), "DIA_FAILED")["reason"].asString());
	ReadinessInfo i = Info();
	i.session = nullptr;
	EXPECT_EQ("", PayloadOf(BuildReadyLine(i), "DIA_READY")["session"].asString());
}

TEST(EditorReadiness, NoLineUntilBothGatewayAndShellAreReady)
{
	RecordingSink sink;
	ReadinessReporter r(true);
	r.AddSink(&sink);
	r.SetInfo(Info());
	EXPECT_FALSE(r.Update(false, false));
	EXPECT_FALSE(r.Update(true, false));
	EXPECT_FALSE(r.Update(false, true));
	EXPECT_TRUE(sink.lines.empty());
	EXPECT_TRUE(r.Update(true, true));
	ASSERT_EQ(1u, sink.lines.size());
	EXPECT_EQ(0u, sink.lines[0].find("DIA_READY "));
}

TEST(EditorReadiness, ReadyIsPrintedExactlyOnce)
{
	RecordingSink sink;
	ReadinessReporter r(true);
	r.AddSink(&sink);
	r.SetInfo(Info());
	EXPECT_TRUE(r.Update(true, true));
	EXPECT_FALSE(r.Update(true, true));
	EXPECT_FALSE(r.Update(true, true));
	EXPECT_EQ(1u, sink.lines.size());
	EXPECT_TRUE(r.Done());
	EXPECT_FALSE(r.Failed());
}

TEST(EditorReadiness, DisabledReporterNeverPrints)
{
	RecordingSink sink;
	ReadinessReporter r(false);
	r.AddSink(&sink);
	r.SetInfo(Info());
	EXPECT_FALSE(r.Update(true, true));
	EXPECT_FALSE(r.Fail("boom"));
	EXPECT_TRUE(sink.lines.empty());
}

TEST(EditorReadiness, FailurePrintsOnceAndSuppressesReady)
{
	RecordingSink sink;
	ReadinessReporter r(true);
	r.AddSink(&sink);
	r.SetInfo(Info());
	EXPECT_TRUE(r.Fail("gateway failed to listen"));
	EXPECT_FALSE(r.Fail("second"));
	EXPECT_FALSE(r.Update(true, true));
	ASSERT_EQ(1u, sink.lines.size());
	EXPECT_EQ("gateway failed to listen", PayloadOf(sink.lines[0], "DIA_FAILED")["reason"].asString());
	EXPECT_TRUE(r.Failed());
}

TEST(EditorReadiness, FailureAfterReadyIsIgnored)
{
	RecordingSink sink;
	ReadinessReporter r(true);
	r.AddSink(&sink);
	r.SetInfo(Info());
	EXPECT_TRUE(r.Update(true, true));
	EXPECT_FALSE(r.Fail("late"));
	EXPECT_EQ(1u, sink.lines.size());
	EXPECT_FALSE(r.Failed());
}

TEST(EditorReadiness, EverySinkReceivesTheLine)
{
	RecordingSink a, b;
	ReadinessReporter r(true);
	r.AddSink(&a);
	r.AddSink(&b);
	r.AddSink(nullptr);   // ignored
	r.SetInfo(Info());
	EXPECT_TRUE(r.Update(true, true));
	EXPECT_EQ(1u, a.lines.size());
	EXPECT_EQ(a.lines, b.lines);
}

TEST(EditorReadiness, FileSinkWritesTheLine)
{
	const std::filesystem::path p = std::filesystem::temp_directory_path() / "cluiche_ready_sink_test.txt";
	std::error_code ec;
	std::filesystem::remove(p, ec);
	{
		FileReadinessSink sink(p.string());
		EXPECT_TRUE(sink.WriteLine("DIA_READY {}"));
	}
	std::ifstream in(p);
	std::stringstream ss;
	ss << in.rdbuf();
	EXPECT_EQ("DIA_READY {}\n", ss.str());
	std::filesystem::remove(p, ec);
}

TEST(EditorReadiness, FileSinkReportsFailureOnBadPath)
{
	FileReadinessSink sink("Z:/definitely/not/a/dir/ready.txt");
	EXPECT_FALSE(sink.WriteLine("DIA_READY {}"));
}

TEST(EditorLaunchOptionsReady, ReadyFileHonouredOnlyWithAutomation)
{
	const std::vector<const char*> withAuto  = { "x", "--automation", "--ready-file=C:/t/r.txt" };
	const std::vector<const char*> withoutAuto = { "x", "--ready-file=C:/t/r.txt" };
	const EditorLaunchOptions a = EditorLaunchOptions::Parse(3, withAuto.data());
	const EditorLaunchOptions b = EditorLaunchOptions::Parse(2, withoutAuto.data());
	EXPECT_EQ("C:/t/r.txt", a.EffectiveReadyFile());
	EXPECT_EQ("", b.EffectiveReadyFile());
	EXPECT_EQ("C:/t/r.txt", b.ReadyFile());
}

namespace
{
	class FailingSink : public IReadinessSink
	{
	public:
		bool WriteLine(const std::string&) override { return false; }
	};
}

TEST(EditorReadiness, FailedSinkWriteIsCountedAndOtherSinksStillGetTheLine)
{
	FailingSink bad;
	RecordingSink good;
	ReadinessReporter r(true);
	r.AddSink(&bad);
	r.AddSink(&good);
	r.SetInfo(Info());
	EXPECT_TRUE(r.Update(true, true));
	EXPECT_EQ(1u, r.FailedSinkWrites());
	EXPECT_EQ(1u, good.lines.size());
}

TEST(EditorReadiness, ReporterKeepsItsOwnCopyOfInfoStrings)
{
	RecordingSink sink;
	ReadinessReporter r(true);
	r.AddSink(&sink);
	{
		std::string session = "temp-session";
		ReadinessInfo i = Info();
		i.session = session.c_str();
		r.SetInfo(i);
		session.assign(session.size(), 'x');   // caller's buffer changes after SetInfo
	}
	EXPECT_TRUE(r.Update(true, true));
	EXPECT_EQ("temp-session", PayloadOf(sink.lines[0], "DIA_READY")["session"].asString());
}

TEST(EditorReadiness, ReporterWithNoSinksStillCompletes)
{
	ReadinessReporter r(true);
	r.SetInfo(Info());
	EXPECT_TRUE(r.Update(true, true));
	EXPECT_TRUE(r.Done());
	EXPECT_FALSE(r.Update(true, true));
}

TEST(EditorLaunchOptionsReady, EmptyAndRepeatedReadyFile)
{
	const std::vector<const char*> empty = { "x", "--automation", "--ready-file=" };
	const std::vector<const char*> twice = { "x", "--automation", "--ready-file=a.txt", "--ready-file=b.txt" };
	EXPECT_EQ("", EditorLaunchOptions::Parse(3, empty.data()).EffectiveReadyFile());
	EXPECT_EQ("b.txt", EditorLaunchOptions::Parse(4, twice.data()).EffectiveReadyFile());
}

TEST(EditorLaunchOptionsReady, ReadyFileDoesNotBecomeTheProjectArgument)
{
	const std::vector<const char*> args = { "x", "--automation", "--ready-file=a.txt", "editor.cluicheproj" };
	const EditorLaunchOptions o = EditorLaunchOptions::Parse(4, args.data());
	EXPECT_EQ("editor.cluicheproj", o.ProjectPath());
}
