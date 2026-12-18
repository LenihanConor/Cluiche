#include <gtest/gtest.h>

#include <ApplicationFlow/EditorLaunchOptions.h>

#include <string>
#include <vector>

// EditorLaunchOptions: the single CluicheEditor command-line parser. Pure Parse(argc, argv); no Windows state.

namespace
{
	using Cluiche::Editor::EditorLaunchOptions;

	EditorLaunchOptions ParseArgs(const std::vector<const char*>& args)
	{
		return EditorLaunchOptions::Parse(static_cast<int>(args.size()), args.data());
	}
}

TEST(EditorLaunchOptions, DefaultsWithNoArguments)
{
	const EditorLaunchOptions o = ParseArgs({ "CluicheEditor.exe" });
	EXPECT_FALSE(o.Automation());
	EXPECT_EQ(9003, o.EffectiveGatewayPort());
	EXPECT_EQ(9222, o.EffectiveDevtoolsPort());
	EXPECT_EQ("", o.EffectiveCefCache());
	EXPECT_FALSE(o.GatewayPortInvalid());
	EXPECT_FALSE(o.DevtoolsPortInvalid());
	EXPECT_TRUE(o.ProjectPath().empty());
	EXPECT_TRUE(o.DiagamePath().empty());
}

TEST(EditorLaunchOptions, NullArgvIsDefaults)
{
	const EditorLaunchOptions o = EditorLaunchOptions::Parse(0, nullptr);
	EXPECT_FALSE(o.Automation());
	EXPECT_EQ(9003, o.EffectiveGatewayPort());
}

TEST(EditorLaunchOptions, AutomationFlag)
{
	EXPECT_TRUE(ParseArgs({ "x", "--automation" }).Automation());
}

TEST(EditorLaunchOptions, Argv0IsNeverAFlag)
{
	EXPECT_FALSE(ParseArgs({ "--automation" }).Automation());
}

TEST(EditorLaunchOptions, GatewayPortHonouredWithAutomation)
{
	const EditorLaunchOptions o = ParseArgs({ "x", "--automation", "--gateway-port=9100" });
	EXPECT_EQ(9100, o.EffectiveGatewayPort());
	EXPECT_FALSE(o.GatewayPortInvalid());
	EXPECT_EQ(9222, o.EffectiveDevtoolsPort());
}

TEST(EditorLaunchOptions, DevtoolsPortHonouredWithAutomation)
{
	const EditorLaunchOptions o = ParseArgs({ "x", "--automation", "--devtools-port=9333" });
	EXPECT_EQ(9333, o.EffectiveDevtoolsPort());
	EXPECT_FALSE(o.DevtoolsPortInvalid());
	EXPECT_EQ(9003, o.EffectiveGatewayPort());
}

TEST(EditorLaunchOptions, CefCacheHonouredWithAutomation)
{
	const EditorLaunchOptions o = ParseArgs({ "x", "--automation", "--cef-cache=C:/tmp/cache" });
	EXPECT_EQ("C:/tmp/cache", o.EffectiveCefCache());
}

TEST(EditorLaunchOptions, PortsAndCacheIgnoredWithoutAutomation)
{
	const EditorLaunchOptions o = ParseArgs({ "x", "--gateway-port=9100", "--devtools-port=9333", "--cef-cache=C:/tmp/cache" });
	EXPECT_FALSE(o.Automation());
	EXPECT_EQ(9003, o.EffectiveGatewayPort());
	EXPECT_EQ(9222, o.EffectiveDevtoolsPort());
	EXPECT_EQ("", o.EffectiveCefCache());
}

TEST(EditorLaunchOptions, FlagOrderDoesNotMatter)
{
	const EditorLaunchOptions o = ParseArgs({ "x", "--gateway-port=9100", "--cef-cache=d", "--automation" });
	EXPECT_EQ(9100, o.EffectiveGatewayPort());
	EXPECT_EQ("d", o.EffectiveCefCache());
}

TEST(EditorLaunchOptions, InvalidPortsAreFlaggedAndDefaultKept)
{
	const char* cases[] = { "=", "=abc", "=0", "=65536", "=12x" };
	for (const char* c : cases)
	{
		const std::string gw  = std::string("--gateway-port") + c;
		const std::string dev = std::string("--devtools-port") + c;
		const EditorLaunchOptions o = ParseArgs({ "x", "--automation", gw.c_str(), dev.c_str() });
		EXPECT_TRUE(o.GatewayPortInvalid()) << c;
		EXPECT_TRUE(o.DevtoolsPortInvalid()) << c;
		EXPECT_EQ(9003, o.EffectiveGatewayPort()) << c;
		EXPECT_EQ(9222, o.EffectiveDevtoolsPort()) << c;
	}
}

TEST(EditorLaunchOptions, EmptyPortValueIsInvalid)
{
	const EditorLaunchOptions o = ParseArgs({ "x", "--automation", "--gateway-port=", "--devtools-port=" });
	EXPECT_TRUE(o.GatewayPortInvalid());
	EXPECT_TRUE(o.DevtoolsPortInvalid());
}

TEST(EditorLaunchOptions, PortBoundaries)
{
	const EditorLaunchOptions lo = ParseArgs({ "x", "--automation", "--gateway-port=1", "--devtools-port=1" });
	EXPECT_EQ(1, lo.EffectiveGatewayPort());
	EXPECT_EQ(1, lo.EffectiveDevtoolsPort());
	const EditorLaunchOptions hi = ParseArgs({ "x", "--automation", "--gateway-port=65535", "--devtools-port=65535" });
	EXPECT_EQ(65535, hi.EffectiveGatewayPort());
	EXPECT_EQ(65535, hi.EffectiveDevtoolsPort());
}

TEST(EditorLaunchOptions, ProjectFlagAndBarePath)
{
	const EditorLaunchOptions o = ParseArgs({ "x", "editor.cluicheproj", "--project=foo.diagame", "second.cluicheproj" });
	EXPECT_EQ("editor.cluicheproj", o.ProjectPath());
	EXPECT_EQ("foo.diagame", o.DiagamePath());
}

TEST(EditorLaunchOptions, ProjectPathsWorkWithoutAutomation)
{
	const EditorLaunchOptions o = ParseArgs({ "x", "--project=foo.diagame" });
	EXPECT_EQ("foo.diagame", o.DiagamePath());
	EXPECT_TRUE(o.ProjectPath().empty());
}

TEST(EditorLaunchOptions, FlagsAreNotBarePaths)
{
	const EditorLaunchOptions o = ParseArgs({ "x", "--automation", "--unknown", "-v" });
	EXPECT_TRUE(o.ProjectPath().empty());
}

TEST(EditorLaunchOptions, UnknownArgsIgnored)
{
	const EditorLaunchOptions o = ParseArgs({ "x", "--bogus=1", "--automation", "-z" });
	EXPECT_TRUE(o.Automation());
	EXPECT_EQ(9003, o.EffectiveGatewayPort());
}

TEST(EditorLaunchOptions, QuotedPathsWithSpaces)
{
	const EditorLaunchOptions o = EditorLaunchOptions::ParseCommandLineW(
		L"\"C:\\Program Files\\Editor\\CluicheEditor.exe\" \"C:\\My Projects\\editor.cluicheproj\" "
		L"\"--project=C:\\My Games\\a b.diagame\" --automation");
	EXPECT_EQ("C:\\My Projects\\editor.cluicheproj", o.ProjectPath());
	EXPECT_EQ("C:\\My Games\\a b.diagame", o.DiagamePath());
	EXPECT_TRUE(o.Automation());
}

TEST(EditorLaunchOptions, CommandLineWideBasics)
{
	const EditorLaunchOptions o = EditorLaunchOptions::ParseCommandLineW(
		L"CluicheEditor.exe  proj.cluicheproj\t--project=g.diagame --automation --gateway-port=9100");
	EXPECT_EQ("proj.cluicheproj", o.ProjectPath());
	EXPECT_EQ("g.diagame", o.DiagamePath());
	EXPECT_EQ(9100, o.EffectiveGatewayPort());
}

TEST(EditorLaunchOptions, CommandLineWideEmptyAndNull)
{
	EXPECT_TRUE(EditorLaunchOptions::ParseCommandLineW(nullptr).ProjectPath().empty());
	EXPECT_TRUE(EditorLaunchOptions::ParseCommandLineW(L"").ProjectPath().empty());
	EXPECT_TRUE(EditorLaunchOptions::ParseCommandLineW(L"\"C:\\a b\\x.exe\"").ProjectPath().empty());
}

TEST(EditorLaunchOptions, CommandLineWideCapsArgumentsAt511Chars)
{
	const std::wstring longPath(600, L'a');
	const EditorLaunchOptions o = EditorLaunchOptions::ParseCommandLineW((L"x.exe " + longPath).c_str());
	EXPECT_EQ(511u, o.ProjectPath().size());
}
