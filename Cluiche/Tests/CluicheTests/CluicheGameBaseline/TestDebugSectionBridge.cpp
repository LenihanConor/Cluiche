#include <gtest/gtest.h>

#include <DiaCore/Json/external/json/json.h>
#include <DiaVisualDebugger/Domain/DebugSectionRegistry.h>
#include <DiaVisualDebugger/Domain/ToolDescriptor.h>
#include <Modules/DebugSectionBridge.h>

#include <string>

using Cluiche::AppFlow::BuildSection;
using Cluiche::AppFlow::BuildSectionsPayload;
using Cluiche::AppFlow::PermissiveToolRefResolver;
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

	Json::Value Parse(const std::string& text)
	{
		Json::Value v;
		Json::Reader reader;
		EXPECT_TRUE(reader.parse(text, v)) << text;
		return v;
	}
}

TEST(DebugSectionBridge, EmptyRegistryPayloadHasEmptyArrays)
{
	DebugSectionRegistry registry;
	PermissiveToolRefResolver resolver;
	const Json::Value v = Parse(BuildSectionsPayload(registry, resolver));
	ASSERT_TRUE(v["sections"].isArray());
	ASSERT_TRUE(v["descriptors"].isArray());
	EXPECT_EQ(0u, v["sections"].size());
	EXPECT_EQ(0u, v["descriptors"].size());
}

TEST(DebugSectionBridge, PayloadHoldsSectionsInRegistrationOrderWithKeys)
{
	DebugSectionRegistry registry;
	StubSection b("beta", "Beta");
	StubSection a("alpha", "Alpha");
	registry.Register(b);
	registry.Register(a);
	PermissiveToolRefResolver resolver;

	const Json::Value v = Parse(BuildSectionsPayload(registry, resolver));
	ASSERT_EQ(2u, v["sections"].size());
	EXPECT_EQ("beta", v["sections"][0]["key"].asString());
	EXPECT_EQ("Beta", v["sections"][0]["name"].asString());
	EXPECT_EQ(7, v["sections"][0]["state"]["n"].asInt());
	EXPECT_EQ("alpha", v["sections"][1]["key"].asString());
}

TEST(DebugSectionBridge, PayloadHoldsDescriptors)
{
	DebugSectionRegistry registry;
	Dia::VisualDebugger::ToolDescriptor d;
	d.system = StringCRC("Weather");
	registry.RegisterDescriptor(d);
	PermissiveToolRefResolver resolver;

	const Json::Value v = Parse(BuildSectionsPayload(registry, resolver));
	ASSERT_EQ(1u, v["descriptors"].size());
	EXPECT_EQ("Weather", v["descriptors"][0]["systemName"].asString());
	EXPECT_TRUE(v["descriptors"][0]["unresolved"].isArray());
}

TEST(DebugSectionBridge, PayloadIsCompactAndDeterministic)
{
	DebugSectionRegistry registry;
	BuildSection build;
	registry.Register(build);
	PermissiveToolRefResolver resolver;

	const std::string first = BuildSectionsPayload(registry, resolver);
	EXPECT_EQ(first, BuildSectionsPayload(registry, resolver));
	EXPECT_EQ(std::string::npos, first.find('\n'));
}

TEST(DebugSectionBridge, BuiltInBuildSectionReportsConfig)
{
	DebugSectionRegistry registry;
	BuildSection build;
	registry.Register(build);
	PermissiveToolRefResolver resolver;

	const Json::Value v = Parse(BuildSectionsPayload(registry, resolver));
	ASSERT_EQ(1u, v["sections"].size());
	EXPECT_EQ("build", v["sections"][0]["key"].asString());
	EXPECT_EQ("Build", v["sections"][0]["name"].asString());
	EXPECT_TRUE(v["sections"][0]["state"].isMember("config"));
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
