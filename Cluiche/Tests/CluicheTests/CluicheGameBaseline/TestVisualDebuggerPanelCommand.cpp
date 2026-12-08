#include <gtest/gtest.h>

#ifdef DIA_DEBUG

#include <Modules/VisualDebuggerModule.h>
#include <DiaCore/CRC/StringCRC.h>
#include <DiaCore/Json/external/json/json.h>
#include <DiaVisualDebugger/Domain/IDebugDomain.h>
#include <DiaVisualDebugger/Domain/ISection.h>
#include <DiaVisualDebugger/Domain/DebugSectionRegistry.h>
#include <DiaVisualDebugger/Console/DomainStateSnapshot.h>
#include <DiaVisualDebugger/Console/DomainStateQuery.h>
#include <DiaVisualDebugger/Domain/ToolDescriptor.h>
#include <DiaObservation/Perf/LatencyProbe.h>

#include <memory>
#include <string>
#include <vector>

// debug.panel_command: VisualDebuggerModule::HandlePanelCommand validates and enqueues into the same queue the panel's
// DebugPanelCommand stream feeds; DrainPendingCommands (run each tick) dispatches to the domain's OnCommand.

namespace
{
	using Cluiche::AppFlow::VisualDebuggerModule;
	using Dia::Core::StringCRC;
	using Dia::VisualDebugger::IDebugDomain;

	class RecordingDomain : public IDebugDomain
	{
	public:
		StringCRC GetDomainId() const override { return StringCRC("PanelCmdTest"); }
		const char* GetDisplayName() const override { return "PanelCmdTest"; }
		const char* GetDescription() const override { return "fake"; }
		StringCRC GetGroup() const override { return StringCRC("Test"); }
		Dia::Core::RGBA GetAccentColour() const override { return Dia::Core::RGBA(); }
		bool HasWorldDrawers() const override { return false; }
		void GetJSONState(Json::Value& out) override { out = Json::Value(Json::objectValue); }
		void OnCommand(StringCRC cmd, const Json::Value& args) override
		{
			cmds.push_back(cmd);
			argList.push_back(args);
		}
		std::vector<StringCRC> cmds;
		std::vector<Json::Value> argList;
	};

	class TestableVisualDebugger : public VisualDebuggerModule
	{
	public:
		TestableVisualDebugger() : VisualDebuggerModule(StringCRC("VDTest")) {}
		using VisualDebuggerModule::DrainPendingCommands;
		using VisualDebuggerModule::kCommandQueueCapacity;
	};

	Json::Value Req(const char* domain, const char* cmd, const Json::Value* args = nullptr)
	{
		Json::Value v(Json::objectValue);
		if (domain) v["domain"] = domain;
		if (cmd) v["cmd"] = cmd;
		if (args) v["args"] = *args;
		return v;
	}

	struct PanelCommandFixture : ::testing::Test
	{
		TestableVisualDebugger vd;
		RecordingDomain domain;
		void SetUp() override { vd.RegisterDomain(domain); }
		void TearDown() override { vd.UnregisterDomain(domain); }
	};
}

TEST_F(PanelCommandFixture, AcceptedCommandIsDispatchedToDomainOnNextDrainWithArgs)
{
	Json::Value a(Json::objectValue);
	a["key"] = "landFraction";
	a["value"] = 0.5;
	const Json::Value r = vd.HandlePanelCommand(Req("PanelCmdTest", "setScale", &a));
	EXPECT_TRUE(r["success"].asBool());
	EXPECT_TRUE(r["queued"].asBool());
	EXPECT_TRUE(domain.cmds.empty());   // queued, not applied inline

	vd.DrainPendingCommands();
	ASSERT_EQ(domain.cmds.size(), 1u);
	EXPECT_EQ(domain.cmds[0], StringCRC("setScale"));
	EXPECT_EQ(domain.argList[0]["key"].asString(), "landFraction");
	EXPECT_DOUBLE_EQ(domain.argList[0]["value"].asDouble(), 0.5);

	vd.DrainPendingCommands();
	EXPECT_EQ(domain.cmds.size(), 1u);   // drained once
}

TEST_F(PanelCommandFixture, ArgsAreOptionalAndNullArgsAccepted)
{
	EXPECT_TRUE(vd.HandlePanelCommand(Req("PanelCmdTest", "clearCell"))["success"].asBool());
	const Json::Value nul;
	EXPECT_TRUE(vd.HandlePanelCommand(Req("PanelCmdTest", "clearCell", &nul))["success"].asBool());
	vd.DrainPendingCommands();
	ASSERT_EQ(domain.cmds.size(), 2u);
	EXPECT_TRUE(domain.argList[0].isObject() && domain.argList[0].empty());
}

TEST_F(PanelCommandFixture, UnknownDomainRejectedAndNothingQueued)
{
	const Json::Value r = vd.HandlePanelCommand(Req("NoSuchDomain", "setScale"));
	EXPECT_FALSE(r["success"].asBool());
	EXPECT_TRUE(r.isMember("error"));
	vd.DrainPendingCommands();
	EXPECT_TRUE(domain.cmds.empty());
}

TEST_F(PanelCommandFixture, MissingOrWrongTypedFieldsRejected)
{
	EXPECT_FALSE(vd.HandlePanelCommand(Req("PanelCmdTest", nullptr))["success"].asBool());
	EXPECT_FALSE(vd.HandlePanelCommand(Req("PanelCmdTest", ""))["success"].asBool());
	EXPECT_FALSE(vd.HandlePanelCommand(Req(nullptr, "setScale"))["success"].asBool());
	EXPECT_FALSE(vd.HandlePanelCommand(Req("", "setScale"))["success"].asBool());
	EXPECT_FALSE(vd.HandlePanelCommand(Json::Value(Json::nullValue))["success"].asBool());

	Json::Value wrong = Req("PanelCmdTest", "setScale");
	wrong["cmd"] = 5;
	EXPECT_FALSE(vd.HandlePanelCommand(wrong)["success"].asBool());
	wrong = Req("PanelCmdTest", "setScale");
	wrong["domain"] = 7;
	EXPECT_FALSE(vd.HandlePanelCommand(wrong)["success"].asBool());
	const Json::Value badArgs("not an object");
	EXPECT_FALSE(vd.HandlePanelCommand(Req("PanelCmdTest", "setScale", &badArgs))["success"].asBool());

	vd.DrainPendingCommands();
	EXPECT_TRUE(domain.cmds.empty());
}

TEST_F(PanelCommandFixture, OversizedArgsRejected)
{
	Json::Value a(Json::objectValue);
	a["blob"] = std::string(600, 'x');
	const Json::Value r = vd.HandlePanelCommand(Req("PanelCmdTest", "setScale", &a));
	EXPECT_FALSE(r["success"].asBool());
	vd.DrainPendingCommands();
	EXPECT_TRUE(domain.cmds.empty());
}

TEST_F(PanelCommandFixture, QueueFullRejectsExtraThenAcceptsAgainAfterDrain)
{
	const int cap = TestableVisualDebugger::kCommandQueueCapacity;
	for (int i = 0; i < cap; ++i)
		ASSERT_TRUE(vd.HandlePanelCommand(Req("PanelCmdTest", "setScale"))["success"].asBool()) << i;

	const Json::Value full = vd.HandlePanelCommand(Req("PanelCmdTest", "setScale"));
	EXPECT_FALSE(full["success"].asBool());
	EXPECT_TRUE(full.isMember("error"));

	vd.DrainPendingCommands();
	EXPECT_EQ(static_cast<int>(domain.cmds.size()), cap);   // the rejected one was never queued
	EXPECT_TRUE(vd.HandlePanelCommand(Req("PanelCmdTest", "setScale"))["success"].asBool());
}

TEST_F(PanelCommandFixture, WithoutSimQueryHostNothingRegistersAndModuleStillWorks)
{
	EXPECT_FALSE(vd.PanelCommandRegistered());
	EXPECT_TRUE(vd.HandlePanelCommand(Req("PanelCmdTest", "x"))["success"].asBool());
}

namespace
{
	class RecordingSection : public Dia::VisualDebugger::ISection
	{
	public:
		explicit RecordingSection(const char* id) : mId(id) {}
		StringCRC GetId() const override { return StringCRC(mId.c_str()); }
		const char* GetDisplayName() const override { return "Rec"; }
		void GetJSONState(Json::Value& out) override { out = Json::Value(Json::objectValue); }
		void OnCommand(StringCRC cmd, const Json::Value& args) override
		{
			cmds.push_back(cmd);
			argList.push_back(args);
		}
		std::string mId;
		std::vector<StringCRC> cmds;
		std::vector<Json::Value> argList;
	};
}

TEST_F(PanelCommandFixture, BuildSectionIsRegisteredByConstructor)
{
	EXPECT_NE(nullptr, vd.GetSectionRegistry().Find(StringCRC("build")));
}

TEST_F(PanelCommandFixture, SectionCommandIsRoutedToSectionNotDomain)
{
	RecordingSection section("PanelCmdTest");   // same id as the domain: the section must win
	vd.GetSectionRegistry().Register(section);

	Json::Value a(Json::objectValue);
	a["on"] = true;
	ASSERT_TRUE(vd.HandlePanelCommand(Req("PanelCmdTest", "pause", &a))["success"].asBool());
	vd.DrainPendingCommands();

	ASSERT_EQ(section.cmds.size(), 1u);
	EXPECT_EQ(section.cmds[0], StringCRC("pause"));
	EXPECT_TRUE(section.argList[0]["on"].asBool());
	EXPECT_TRUE(domain.cmds.empty());
	vd.GetSectionRegistry().Unregister(StringCRC("PanelCmdTest"));
}

TEST_F(PanelCommandFixture, SectionOnlyIdIsAcceptedByHandlePanelCommand)
{
	RecordingSection section("world");
	vd.GetSectionRegistry().Register(section);

	EXPECT_TRUE(vd.HandlePanelCommand(Req("world", "go"))["success"].asBool());
	vd.DrainPendingCommands();
	EXPECT_EQ(section.cmds.size(), 1u);
	vd.GetSectionRegistry().Unregister(StringCRC("world"));
}

TEST_F(PanelCommandFixture, UnknownSectionIdFallsThroughToDomain)
{
	RecordingSection section("world");
	vd.GetSectionRegistry().Register(section);

	ASSERT_TRUE(vd.HandlePanelCommand(Req("PanelCmdTest", "setScale"))["success"].asBool());
	vd.DrainPendingCommands();
	EXPECT_EQ(domain.cmds.size(), 1u);
	EXPECT_TRUE(section.cmds.empty());
	vd.GetSectionRegistry().Unregister(StringCRC("world"));
}

TEST_F(PanelCommandFixture, SetToolRefResolverAcceptsNullAndCustom)
{
	vd.SetToolRefResolver(nullptr);   // null selects the permissive default
	EXPECT_NE(nullptr, vd.GetSectionRegistry().Find(StringCRC("build")));
}

namespace
{
	class RejectIds : public Dia::VisualDebugger::IToolRefResolver
	{
	public:
		explicit RejectIds(StringCRC dead) : mDead(dead) {}
		bool IsResolved(Dia::VisualDebugger::ToolRefKind, StringCRC id) const override { return !(id == mDead); }
	private:
		StringCRC mDead;
	};

	// Packs exactly as the publisher does and returns the descriptor for "tooltest".
	Json::Value PackedDescriptor(TestableVisualDebugger& vd)
	{
		auto snap = std::make_unique<Dia::VisualDebugger::Console::DomainStateSnapshot>();
		Dia::VisualDebugger::Console::PackDomainStates(vd.GetDomainRegistry(), nullptr, 1, *snap,
			Dia::VisualDebugger::Console::kMaxSnapshotBytes, nullptr, nullptr, &vd.GetSectionRegistry(), &vd.GetPublishedToolRefResolver());
		const char* data = nullptr; uint32_t bytes = 0;
		EXPECT_TRUE(Dia::VisualDebugger::Console::ReadSnapshotSections(*snap, data, bytes));
		Json::Value block; Json::Reader reader;
		EXPECT_TRUE(reader.parse(data, data + bytes, block));
		for (const Json::Value& d : block["descriptors"])
			if (d["systemName"].asString() == "tooltest") return d;
		return Json::Value();
	}
}

TEST_F(PanelCommandFixture, CustomToolRefResolverReachesPackedDescriptorUnresolved)
{
	RecordingSection section("tooltest");
	vd.GetSectionRegistry().Register(section);
	Dia::VisualDebugger::ToolDescriptor desc;
	desc.system = StringCRC("tooltest");
	desc.commands.push_back({ StringCRC("good.cmd"), "Good" });
	desc.commands.push_back({ StringCRC("dead.cmd"), "Dead" });
	ASSERT_TRUE(vd.GetSectionRegistry().RegisterDescriptor(desc));

	// Default (permissive): nothing unresolved.
	Json::Value d = PackedDescriptor(vd);
	ASSERT_TRUE(d.isObject());
	EXPECT_EQ(0u, d["unresolved"].size());

	// Custom resolver takes effect at once (no republish) and lands in the packed descriptor.
	RejectIds custom(StringCRC("dead.cmd"));
	vd.SetToolRefResolver(&custom);
	d = PackedDescriptor(vd);
	ASSERT_EQ(1u, d["unresolved"].size());
	EXPECT_EQ("Dead", d["unresolved"][0]["label"].asString());
	EXPECT_EQ(1u, d["commands"].size());

	// Null restores the permissive default.
	vd.SetToolRefResolver(nullptr);
	d = PackedDescriptor(vd);
	EXPECT_EQ(0u, d["unresolved"].size());
	vd.GetSectionRegistry().Unregister(StringCRC("tooltest"));
}

#ifdef _DEBUG
namespace
{
	class ArmedVisualDebugger : public TestableVisualDebugger
	{
	public:
		bool armed = true;
	protected:
		bool IsSnapshotArmed() const override { return armed; }
	};

	struct LatencyFixture : ::testing::Test
	{
		ArmedVisualDebugger vd;
		RecordingDomain domain;
		Dia::Observation::Perf::LatencyVisibleMatcher matcher{ vd.GetLatencyProbe() };
		void SetUp() override { vd.RegisterDomain(domain); vd.SetLatencyMatcher(&matcher); }
		void TearDown() override { vd.UnregisterDomain(domain); }
	};
}

TEST_F(LatencyFixture, TaggedCommandCompletesAfterApplyAndSnapshotAndDomainNeverSeesLat)
{
	Json::Value a(Json::objectValue);
	a["key"] = "k";
	ASSERT_TRUE(vd.HandlePanelCommand(Req("PanelCmdTest", "setScale", &a))["success"].asBool());
	vd.DrainPendingCommands();
	ASSERT_EQ(domain.argList.size(), 1u);
	EXPECT_FALSE(domain.argList[0].isMember("_lat"));
	EXPECT_EQ(domain.argList[0]["key"].asString(), "k");

	EXPECT_EQ(matcher.OnSnapshot(10), 1u);   // applied at tick 0 (<= 10): visible

	const Json::Value r = vd.HandleLatencyQuery(Json::Value(Json::objectValue));
	ASSERT_TRUE(r["actions"].isMember("PanelCmdTest.setScale"));
	EXPECT_EQ(r["actions"]["PanelCmdTest.setScale"]["count"].asUInt(), 1u);
	EXPECT_GE(r["actions"]["PanelCmdTest.setScale"]["p95Ms"].asDouble(), 0.0);
	EXPECT_TRUE(r["counters"].isMember("tableFull"));
}

TEST_F(LatencyFixture, NoProbeWhenSnapshotsAreNotArmed)
{
	vd.armed = false;
	ASSERT_TRUE(vd.HandlePanelCommand(Req("PanelCmdTest", "setScale"))["success"].asBool());
	vd.DrainPendingCommands();
	EXPECT_EQ(matcher.OnSnapshot(10), 0u);
	EXPECT_TRUE(vd.HandleLatencyQuery(Json::Value(Json::objectValue))["actions"].empty());
}

TEST_F(LatencyFixture, ActionFilterAndUnknownActionReportZero)
{
	ASSERT_TRUE(vd.HandlePanelCommand(Req("PanelCmdTest", "a"))["success"].asBool());
	vd.DrainPendingCommands();
	matcher.OnSnapshot(10);
	Json::Value q(Json::objectValue);
	q["action"] = "PanelCmdTest.a";
	EXPECT_EQ(vd.HandleLatencyQuery(q)["actions"]["PanelCmdTest.a"]["count"].asUInt(), 1u);
	q["action"] = "nope";
	const Json::Value r = vd.HandleLatencyQuery(q);
	EXPECT_EQ(r["actions"]["nope"]["count"].asUInt(), 0u);
	EXPECT_EQ(r["actions"].size(), 1u);
}

TEST_F(LatencyFixture, QueueFullDoesNotLeakProbeSlots)
{
	const int cap = ArmedVisualDebugger::kCommandQueueCapacity;
	for (int i = 0; i < cap + 100; ++i)
		vd.HandlePanelCommand(Req("PanelCmdTest", "x"));   // the overflow ones are rejected and their probe closed
	const Json::Value r = vd.HandleLatencyQuery(Json::Value(Json::objectValue));
	EXPECT_EQ(r["counters"]["tableFull"].asUInt64(), 0u);
}
#endif

#endif // DIA_DEBUG
