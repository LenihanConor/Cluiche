#ifdef DIA_DEBUG
#include <gtest/gtest.h>

#include <DiaCore/Json/external/json/json.h>
#include <DiaVisualDebugger/Domain/DebugSectionRegistry.h>
#include <Modules/DebugSectionBridge.h>

#include <string>

using Cluiche::AppFlow::BuildSection;
using Cluiche::AppFlow::RouteSectionCommand;
using Dia::Core::StringCRC;
using Dia::VisualDebugger::DebugSectionRegistry;
using Dia::VisualDebugger::ISection;

namespace
{
	class StubSection : public ISection
	{
	public:
		StubSection(const char* id, const char* name) : mId(id), mName(name) {}
		StringCRC GetId() const override { return StringCRC(mId.c_str()); }
		const char* GetDisplayName() const override { return mName.c_str(); }
		void GetJSONState(Json::Value& out) override { out = Json::Value(Json::objectValue); out["n"] = 7; }
		void OnCommand(StringCRC cmd, const Json::Value& args) override
		{
			++calls;
			lastCmd = cmd;
			lastArgs = args;
		}
		std::string mId;
		std::string mName;
		int calls = 0;
		StringCRC lastCmd;
		Json::Value lastArgs;
	};

}

TEST(DebugSectionBridge, BuiltInBuildSectionReportsConfig)
{
	BuildSection build;
	Json::Value state;
	build.GetJSONState(state);
	EXPECT_TRUE(state.isMember("config"));
	EXPECT_TRUE(state.isMember("app"));
	EXPECT_EQ(StringCRC("build"), build.GetId());
	EXPECT_STREQ("Build", build.GetDisplayName());
}

TEST(DebugSectionBridge, CrcOverloadReachesRegisteredSectionWithCmdAndArgs)
{
	DebugSectionRegistry registry;
	StubSection s("world", "World");
	registry.Register(s);

	EXPECT_TRUE(RouteSectionCommand(registry, StringCRC("world"), StringCRC("pause"), "{\"on\":true}"));
	EXPECT_EQ(1, s.calls);
	EXPECT_EQ(StringCRC("pause"), s.lastCmd);
	EXPECT_TRUE(s.lastArgs["on"].asBool());
}

TEST(DebugSectionBridge, CrcOverloadReturnsFalseForUnknownId)
{
	DebugSectionRegistry registry;
	StubSection s("world", "World");
	registry.Register(s);

	EXPECT_FALSE(RouteSectionCommand(registry, StringCRC("nope"), StringCRC("pause"), "{}"));
	EXPECT_EQ(0, s.calls);
}

TEST(DebugSectionBridge, CrcOverloadSurvivesMalformedAndNullArgs)
{
	DebugSectionRegistry registry;
	StubSection s("world", "World");
	registry.Register(s);

	EXPECT_TRUE(RouteSectionCommand(registry, StringCRC("world"), StringCRC("go"), "{not json"));
	EXPECT_TRUE(s.lastArgs.isObject());
	EXPECT_TRUE(RouteSectionCommand(registry, StringCRC("world"), StringCRC("go"), nullptr));
	EXPECT_TRUE(RouteSectionCommand(registry, StringCRC("world"), StringCRC("go"), ""));
	EXPECT_EQ(3, s.calls);
}

TEST(DebugSectionBridge, RouteReachesRegisteredSectionWithCmdAndArgs)
{
	DebugSectionRegistry registry;
	StubSection s("world", "World");
	registry.Register(s);

	EXPECT_TRUE(RouteSectionCommand(registry, "world", "pause", "{\"on\":true}"));
	EXPECT_EQ(1, s.calls);
	EXPECT_EQ(StringCRC("pause"), s.lastCmd);
	EXPECT_TRUE(s.lastArgs["on"].asBool());
}

TEST(DebugSectionBridge, RouteReturnsFalseForUnknownId)
{
	DebugSectionRegistry registry;
	StubSection s("world", "World");
	registry.Register(s);

	EXPECT_FALSE(RouteSectionCommand(registry, "nope", "pause", "{}"));
	EXPECT_EQ(0, s.calls);
}

TEST(DebugSectionBridge, RouteReturnsFalseAfterUnregister)
{
	DebugSectionRegistry registry;
	StubSection s("world", "World");
	registry.Register(s);
	registry.Unregister(StringCRC("world"));

	EXPECT_FALSE(RouteSectionCommand(registry, "world", "pause", "{}"));
	EXPECT_EQ(0, s.calls);
}

TEST(DebugSectionBridge, RouteAcceptsEmptyObjectArgs)
{
	DebugSectionRegistry registry;
	StubSection s("world", "World");
	registry.Register(s);

	EXPECT_TRUE(RouteSectionCommand(registry, "world", "go", "{}"));
	EXPECT_TRUE(s.lastArgs.isObject());
	EXPECT_EQ(0u, s.lastArgs.size());
}

TEST(DebugSectionBridge, RouteSurvivesMalformedAndNullArgs)
{
	DebugSectionRegistry registry;
	StubSection s("world", "World");
	registry.Register(s);

	EXPECT_TRUE(RouteSectionCommand(registry, "world", "go", "{not json"));
	EXPECT_TRUE(s.lastArgs.isObject());
	EXPECT_TRUE(RouteSectionCommand(registry, "world", "go", nullptr));
	EXPECT_TRUE(RouteSectionCommand(registry, "world", "go", ""));
	EXPECT_TRUE(RouteSectionCommand(registry, "world", "go", "[1,2]"));
	EXPECT_TRUE(s.lastArgs.isObject());
	EXPECT_EQ(4, s.calls);
}

TEST(DebugSectionBridge, RouteRejectsNullIdOrCommand)
{
	DebugSectionRegistry registry;
	StubSection s("world", "World");
	registry.Register(s);

	EXPECT_FALSE(RouteSectionCommand(registry, nullptr, "go", "{}"));
	EXPECT_FALSE(RouteSectionCommand(registry, "world", nullptr, "{}"));
	EXPECT_EQ(0, s.calls);
}

TEST(DebugSectionBridge, BuildSectionCommandIsANoOp)
{
	DebugSectionRegistry registry;
	BuildSection build;
	registry.Register(build);

	EXPECT_TRUE(RouteSectionCommand(registry, "build", "anything", "{}"));
}
#endif // DIA_DEBUG
