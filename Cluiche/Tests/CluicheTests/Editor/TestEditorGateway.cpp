#include <gtest/gtest.h>

#include <ApplicationFlow/Modules/EditorGateway.h>

#include <DiaDebugServer/DebugServer.h>
#include <DiaDebugServer/SimHostedTypes.h>
#include <DiaDebugProtocol/DiaDebugProtocol.h>
#include <DiaProtobuf/ProtoStructConverter.h>
#include <DiaEditor/EditorActions/EditorActionRegistry.h>
#include <DiaCore/CRC/StringCRC.h>
#include <DiaCore/Json/external/json/json.h>

#include <cstring>
#include <stdexcept>
#include <string>
#include <vector>

// Editor Command Gateway, Task 3 (AC8, AC11): the deferred dispatch of editor actions through an in-memory
// DebugServer. The "fake client" is DebugServerTestAccess::HandleCommand plus the DebugServer send hook, so no
// socket is opened.

namespace Dia
{
	namespace DebugServer
	{
		// Friend of DebugServer. Must stay token-identical to the definition in TestSimHostedDispatch.cpp (ODR).
		struct DebugServerTestAccess
		{
			static void HandleCommand(DebugServer& s, int connId, const dia::debug::DebugMessage& m) { s.HandleCommand(connId, m); }
			static void HandleConnection(DebugServer& s, int connId, bool connected) { s.HandleConnection(connId, connected); }
			static void Sweep(DebugServer& s) { s.SweepSimTimeouts(); }
		};
	}
}

namespace
{
	using Cluiche::Editor::EditorGateway;
	using Cluiche::Editor::GatewayOptions;
	using Cluiche::Editor::ParseGatewayArgs;
	using Dia::Core::StringCRC;
	using Dia::DebugServer::DebugServerTestAccess;
	using Dia::DebugServer::SimKind;
	using Dia::DebugServer::SimReplyEvent;
	using Dia::DebugServer::SimReplyStatus;
	using Dia::DebugServer::SimRequestEvent;
	using Dia::Editor::DispatchThread;
	using Dia::Editor::EditorActionDescriptor;
	using Dia::Editor::EditorActionEntry;

	const char* kOwner = "EditorGatewayTest";

	struct Sent
	{
		int connId;
		dia::debug::DebugMessage msg;
	};

	void CaptureSend(void* ctx, int connId, const dia::debug::DebugMessage& msg)
	{
		static_cast<std::vector<Sent>*>(ctx)->push_back(Sent{ connId, msg });
	}

	dia::debug::DebugMessage MakeCommand(const char* name, const Json::Value* args = nullptr)
	{
		dia::debug::DebugMessage m;
		m.set_type(dia::debug::MESSAGE_TYPE_COMMAND_REQUEST);
		auto* c = m.mutable_command_request();
		c->set_command(name);
		if (args)
			Dia::Proto::JsonValueToProtoStruct(*args, c->mutable_payload());
		return m;
	}

	SimRequestEvent MakeRequest(uint32_t id, const char* name, const char* json = "{}")
	{
		SimRequestEvent r;
		std::memset(&r, 0, sizeof(r));
		r.requestId = id;
		r.nameCrc   = StringCRC(name).Value();
		r.kind      = static_cast<uint32_t>(SimKind::Command);
		std::strncpy(r.json, json, sizeof(r.json) - 1);
		return r;
	}
}

class EditorGatewayTest : public ::testing::Test
{
protected:
	void SetUp() override
	{
		mRegistry.Initialize();
		mServer.SetSendHook(&CaptureSend, &mSent);
		mServer.SetSimRequestSink(&mGateway);
	}

	void TearDown() override
	{
		mServer.SetSimRequestSink(nullptr);
		mRegistry.DeregisterActionsForOwner(StringCRC(kOwner));
		mRegistry.Shutdown();
	}

	void Register(const char* name, Dia::API::CommandEffect effect, Dia::Editor::ActionHandler handler,
	              DispatchThread thread = DispatchThread::kMainThread)
	{
		EditorActionDescriptor d;
		d.name             = StringCRC(name);
		d.meta.description = "gateway test action";
		d.meta.category    = "gwtest";
		d.meta.owner       = kOwner;
		d.meta.effect      = effect;
		d.dispatchThread   = thread;
		d.handler          = std::move(handler);
		ASSERT_TRUE(mRegistry.RegisterAction(d));
	}

	void Send(const char* name, const Json::Value* args = nullptr, int conn = 1)
	{
		DebugServerTestAccess::HandleCommand(mServer, conn, MakeCommand(name, args));
	}

	const dia::debug::CommandResponse& Response(size_t i) const { return mSent[i].msg.command_response(); }
	Json::Value PayloadOf(size_t i) const { return Dia::Proto::ProtoStructToJsonValue(Response(i).payload()); }

	Dia::Editor::EditorActionRegistry mRegistry;
	Dia::DebugServer::DebugServer     mServer;
	EditorGateway                     mGateway{ mServer, &mRegistry };
	std::vector<Sent>                 mSent;
};

// --- AC11: request, then same-frame reply -----------------------------------------------------------------------

TEST_F(EditorGatewayTest, AnnouncedActionIsDeferredThenAnsweredByDrain)
{
	Register("gwtest.echo", Dia::API::CommandEffect::kControl, [](const Json::Value& p)
	{
		Json::Value out;
		out["echo"] = p["x"];
		return out;
	});
	ASSERT_EQ(1u, mGateway.RebuildAnnouncements());

	Json::Value args;
	args["x"] = 7;
	Send("gwtest.echo", &args);

	// Deferred: nothing sent until the drain, the request waits in the gateway queue.
	EXPECT_EQ(0u, mSent.size());
	EXPECT_EQ(1u, mGateway.PendingCount());

	EXPECT_EQ(1u, mGateway.Drain());
	EXPECT_EQ(0u, mGateway.PendingCount());
	ASSERT_EQ(1u, mSent.size());
	EXPECT_EQ(1, mSent[0].connId);
	EXPECT_EQ(dia::debug::MESSAGE_TYPE_COMMAND_RESPONSE, mSent[0].msg.type());
	EXPECT_EQ("gwtest.echo", Response(0).command());
	EXPECT_TRUE(Response(0).success());
	EXPECT_EQ(7, PayloadOf(0)["echo"].asInt());
}

TEST_F(EditorGatewayTest, DrainAnswersSeveralRequestsInArrivalOrder)
{
	Register("gwtest.id", Dia::API::CommandEffect::kControl, [](const Json::Value& p)
	{
		Json::Value out;
		out["n"] = p["n"];
		return out;
	});
	ASSERT_EQ(1u, mGateway.RebuildAnnouncements());

	for (int i = 0; i < 3; ++i)
	{
		Json::Value a;
		a["n"] = i;
		Send("gwtest.id", &a, 10 + i);
	}
	EXPECT_EQ(3u, mGateway.PendingCount());
	EXPECT_EQ(3u, mGateway.Drain());
	ASSERT_EQ(3u, mSent.size());
	for (int i = 0; i < 3; ++i)
	{
		EXPECT_EQ(10 + i, mSent[i].connId);
		EXPECT_EQ(i, PayloadOf(i)["n"].asInt());
	}
}

TEST_F(EditorGatewayTest, DrainWithNothingQueuedSendsNothing)
{
	EXPECT_EQ(0u, mGateway.Drain());
	EXPECT_EQ(0u, mSent.size());
}

// --- AC8: unknown or failing action -> success:false with a message, not a hang ---------------------------------

TEST_F(EditorGatewayTest, FailingActionAnswersSuccessFalseWithMessage)
{
	Register("gwtest.fail", Dia::API::CommandEffect::kControl, [](const Json::Value&)
	{
		Json::Value out;
		out["success"] = false;
		out["error"]   = "boom";
		return out;
	});
	ASSERT_EQ(1u, mGateway.RebuildAnnouncements());

	Send("gwtest.fail");
	EXPECT_EQ(1u, mGateway.Drain());
	ASSERT_EQ(1u, mSent.size());
	EXPECT_FALSE(Response(0).success());
	EXPECT_EQ("boom", Response(0).message());   // the action's own error reaches the client
}

TEST_F(EditorGatewayTest, ThrowingActionAnswersSuccessFalse)
{
	Register("gwtest.throw", Dia::API::CommandEffect::kControl, [](const Json::Value&) -> Json::Value
	{
		throw std::runtime_error("handler blew up");
	});
	ASSERT_EQ(1u, mGateway.RebuildAnnouncements());

	Send("gwtest.throw");
	EXPECT_EQ(1u, mGateway.Drain());
	ASSERT_EQ(1u, mSent.size());
	EXPECT_FALSE(Response(0).success());
	EXPECT_EQ("handler threw", Response(0).message());
}

TEST_F(EditorGatewayTest, ActionGoneAfterAnnounceAnswersUnknownName)
{
	Register("gwtest.gone", Dia::API::CommandEffect::kControl, [](const Json::Value&) { return Json::Value(Json::objectValue); });
	ASSERT_EQ(1u, mGateway.RebuildAnnouncements());

	Send("gwtest.gone");
	mRegistry.DeregisterActionsForOwner(StringCRC(kOwner));   // unloaded between request and drain

	EXPECT_EQ(1u, mGateway.Drain());
	ASSERT_EQ(1u, mSent.size());
	EXPECT_FALSE(Response(0).success());
	EXPECT_EQ("unknown name", Response(0).message());
}

TEST_F(EditorGatewayTest, NameThatIsNotAnEditorActionIsNotDeferred)
{
	ASSERT_EQ(0u, mGateway.RebuildAnnouncements());
	Send("gwtest.no_such_action");
	EXPECT_EQ(0u, mGateway.PendingCount());   // went down the DiaAPI fallback, not the gateway
	ASSERT_EQ(1u, mSent.size());
	EXPECT_FALSE(Response(0).success());
	EXPECT_FALSE(Response(0).message().empty());
}

TEST_F(EditorGatewayTest, OversizedResultAnswersReplyTooLarge)
{
	Register("gwtest.big", Dia::API::CommandEffect::kObserve, [](const Json::Value&)
	{
		Json::Value out;
		out["blob"] = std::string(Dia::DebugServer::kSimPayloadBytes + 10, 'x');
		return out;
	});
	ASSERT_EQ(1u, mGateway.RebuildAnnouncements());

	Send("gwtest.big");
	EXPECT_EQ(1u, mGateway.Drain());
	ASSERT_EQ(1u, mSent.size());
	EXPECT_FALSE(Response(0).success());
	EXPECT_EQ("reply too large", Response(0).message());
}

TEST_F(EditorGatewayTest, FullQueueRefusesPostAndClientGetsSimBusy)
{
	Register("gwtest.slow", Dia::API::CommandEffect::kControl, [](const Json::Value&) { return Json::Value(Json::objectValue); });
	ASSERT_EQ(1u, mGateway.RebuildAnnouncements());

	for (unsigned int i = 0; i < EditorGateway::kMaxPending; ++i)
		Send("gwtest.slow");
	EXPECT_EQ(EditorGateway::kMaxPending, mGateway.PendingCount());
	EXPECT_EQ(0u, mSent.size());

	Send("gwtest.slow");   // one too many
	ASSERT_EQ(1u, mSent.size());
	EXPECT_FALSE(Response(0).success());
	EXPECT_EQ("sim busy", Response(0).message());

	EXPECT_EQ(EditorGateway::kMaxPending, mGateway.Drain());
	EXPECT_EQ(1u + EditorGateway::kMaxPending, mSent.size());
}

TEST_F(EditorGatewayTest, PostRequestCopiesTheRequest)
{
	Register("gwtest.copy", Dia::API::CommandEffect::kControl, [](const Json::Value& p)
	{
		Json::Value out;
		out["v"] = p["v"];
		return out;
	});
	ASSERT_EQ(1u, mGateway.RebuildAnnouncements());

	// Pending entry 77 is not known to the DebugServer, so the reply is dropped as late; the point is the copy.
	SimRequestEvent* req = new SimRequestEvent(MakeRequest(77, "gwtest.copy", "{\"v\":3}"));
	EXPECT_TRUE(mGateway.PostRequest(*req));
	std::memset(req, 0, sizeof(*req));
	delete req;
	EXPECT_EQ(1u, mGateway.PendingCount());
	EXPECT_EQ(1u, mGateway.Drain());
	EXPECT_EQ(0u, mSent.size());
}

// --- Announcement: kind by effect tag, help from CommandMeta ----------------------------------------------------

TEST_F(EditorGatewayTest, ObserveActionsAnnouncedAsQueryOthersAsCommand)
{
	auto empty = [](const Json::Value&) { return Json::Value(Json::objectValue); };
	Register("gwtest.read",    Dia::API::CommandEffect::kObserve,     empty);
	Register("gwtest.inline",  Dia::API::CommandEffect::kObserve,     empty, DispatchThread::kCallerThread);
	Register("gwtest.write",   Dia::API::CommandEffect::kControl,     empty);
	Register("gwtest.nuke",    Dia::API::CommandEffect::kDestructive, empty);
	Register("gwtest.untagged", Dia::API::CommandEffect::kUnspecified, empty);
	ASSERT_EQ(5u, mGateway.RebuildAnnouncements());

	auto kindOf = [this](const char* name) -> int
	{
		for (uint32_t i = 0; i < mServer.SimHostedCount(); ++i)
		{
			Dia::DebugServer::SimHostedEntryView v;
			if (mServer.GetSimHostedEntry(i, v) && v.name == StringCRC(name))
				return static_cast<int>(v.kind);
		}
		return -1;
	};
	EXPECT_EQ(static_cast<int>(SimKind::Query),   kindOf("gwtest.read"));
	EXPECT_EQ(static_cast<int>(SimKind::Query),   kindOf("gwtest.inline"));
	EXPECT_EQ(static_cast<int>(SimKind::Command), kindOf("gwtest.write"));
	EXPECT_EQ(static_cast<int>(SimKind::Command), kindOf("gwtest.nuke"));
	EXPECT_EQ(static_cast<int>(SimKind::Command), kindOf("gwtest.untagged"));
}

TEST_F(EditorGatewayTest, AnnouncedHelpComesFromCommandMeta)
{
	static const Dia::API::ValueParam kParams[] = { { "path", "string", true, "Where to look" } };
	EditorActionDescriptor d;
	d.name             = StringCRC("gwtest.help");
	d.meta.description = "Look something up";
	d.meta.category    = "gwtest";
	d.meta.owner       = kOwner;
	d.meta.effect      = Dia::API::CommandEffect::kObserve;
	d.meta.params      = kParams;
	d.meta.paramCount  = 1;
	d.handler          = [](const Json::Value&) { return Json::Value(Json::objectValue); };
	ASSERT_TRUE(mRegistry.RegisterAction(d));
	ASSERT_EQ(1u, mGateway.RebuildAnnouncements());

	const Dia::DebugServer::SimHelpStored* help = mServer.FindSimHostedHelp(StringCRC("gwtest.help"));
	ASSERT_NE(nullptr, help);
	EXPECT_STREQ("Look something up", help->description);
	EXPECT_STREQ("gwtest", help->category);
	EXPECT_STREQ(kOwner, help->owner);
	EXPECT_EQ(Dia::API::CommandEffect::kObserve, help->effect);
	ASSERT_EQ(1u, help->paramCount);
	EXPECT_STREQ("path", help->params[0].name);
}

TEST_F(EditorGatewayTest, OverlongDescriptionIsCutNotReplacedAndKeepsItsParams)
{
	static const Dia::API::ValueParam kParams[] = { { "typeId", "string", true, "Plugin type" } };
	const std::string longText(400, 'd');
	EditorActionDescriptor d;
	d.name             = StringCRC("gwtest.longdesc");
	d.meta.description = longText.c_str();
	d.meta.category    = "gwtest";
	d.meta.owner       = kOwner;
	d.meta.effect      = Dia::API::CommandEffect::kControl;
	d.meta.params      = kParams;
	d.meta.paramCount  = 1;
	d.handler          = [](const Json::Value&) { return Json::Value(Json::objectValue); };
	ASSERT_TRUE(mRegistry.RegisterAction(d));
	ASSERT_EQ(1u, mGateway.RebuildAnnouncements());

	const Dia::DebugServer::SimHelpStored* help = mServer.FindSimHostedHelp(StringCRC("gwtest.longdesc"));
	ASSERT_NE(nullptr, help);
	const std::string text = help->description;
	EXPECT_GT(text.size(), 100u);                       // still the real description, not the action name
	EXPECT_LE(text.size(), 256u);
	EXPECT_EQ(0u, text.find("dddd"));
	EXPECT_EQ("...", text.substr(text.size() - 3));
	ASSERT_EQ(1u, help->paramCount);                    // the params were not thrown away
	EXPECT_STREQ("typeId", help->params[0].name);
}

TEST_F(EditorGatewayTest, ActionWithoutDescriptionIsStillAnnounced)
{
	EditorActionDescriptor d;
	d.name        = StringCRC("gwtest.nodesc");
	d.meta.owner  = kOwner;
	d.meta.effect = Dia::API::CommandEffect::kControl;
	d.handler     = [](const Json::Value&) { return Json::Value(Json::objectValue); };
	ASSERT_TRUE(mRegistry.RegisterAction(d));
	ASSERT_EQ(1u, mGateway.RebuildAnnouncements());

	const Dia::DebugServer::SimHelpStored* help = mServer.FindSimHostedHelp(StringCRC("gwtest.nodesc"));
	ASSERT_NE(nullptr, help);
	EXPECT_STRNE("", help->description);
}

TEST_F(EditorGatewayTest, RebuildReplacesTheWholeTable)
{
	auto empty = [](const Json::Value&) { return Json::Value(Json::objectValue); };
	Register("gwtest.a", Dia::API::CommandEffect::kControl, empty);
	ASSERT_EQ(1u, mGateway.RebuildAnnouncements());
	mRegistry.DeregisterActionsForOwner(StringCRC(kOwner));
	Register("gwtest.b", Dia::API::CommandEffect::kControl, empty);
	ASSERT_EQ(1u, mGateway.RebuildAnnouncements());

	EXPECT_EQ(nullptr, mServer.FindSimHostedHelp(StringCRC("gwtest.a")));
	EXPECT_NE(nullptr, mServer.FindSimHostedHelp(StringCRC("gwtest.b")));
}

// --- AC11: announce table follows register / deregister ---------------------------------------------------------

TEST_F(EditorGatewayTest, RefreshAnnouncesNewlyRegisteredAction)
{
	auto empty = [](const Json::Value&) { return Json::Value(Json::objectValue); };
	ASSERT_EQ(0u, mGateway.RebuildAnnouncements());
	Register("gwtest.late", Dia::API::CommandEffect::kControl, empty);
	EXPECT_EQ(nullptr, mServer.FindSimHostedHelp(StringCRC("gwtest.late")));

	EXPECT_TRUE(mGateway.RefreshAnnouncementsIfChanged());
	EXPECT_NE(nullptr, mServer.FindSimHostedHelp(StringCRC("gwtest.late")));
}

TEST_F(EditorGatewayTest, RefreshDropsDeregisteredActions)
{
	auto empty = [](const Json::Value&) { return Json::Value(Json::objectValue); };
	Register("gwtest.old", Dia::API::CommandEffect::kControl, empty);
	ASSERT_EQ(1u, mGateway.RebuildAnnouncements());

	mRegistry.DeregisterActionsForOwner(StringCRC(kOwner));
	EXPECT_TRUE(mGateway.RefreshAnnouncementsIfChanged());
	EXPECT_EQ(nullptr, mServer.FindSimHostedHelp(StringCRC("gwtest.old")));
	EXPECT_EQ(0u, mServer.SimHostedCount());

	Register("gwtest.old", Dia::API::CommandEffect::kControl, empty);   // load again re-registers
	EXPECT_TRUE(mGateway.RefreshAnnouncementsIfChanged());
	EXPECT_NE(nullptr, mServer.FindSimHostedHelp(StringCRC("gwtest.old")));
}

TEST_F(EditorGatewayTest, RefreshWithNoChangeDoesNotRebuild)
{
	Register("gwtest.same", Dia::API::CommandEffect::kControl, [](const Json::Value&) { return Json::Value(Json::objectValue); });
	ASSERT_EQ(1u, mGateway.RebuildAnnouncements());
	EXPECT_FALSE(mGateway.RefreshAnnouncementsIfChanged());
	EXPECT_FALSE(mGateway.RefreshAnnouncementsIfChanged());
}

TEST_F(EditorGatewayTest, NullRegistryClearsTheTable)
{
	Register("gwtest.c", Dia::API::CommandEffect::kControl, [](const Json::Value&) { return Json::Value(Json::objectValue); });
	ASSERT_EQ(1u, mGateway.RebuildAnnouncements());
	mGateway.SetRegistry(nullptr);
	EXPECT_EQ(0u, mGateway.RebuildAnnouncements());
	EXPECT_EQ(0u, mServer.SimHostedCount());
	mGateway.SetRegistry(&mRegistry);
}

// --- Pure helpers -----------------------------------------------------------------------------------------------

TEST(EditorGatewayHelpers, KindForUsesTheEffectTag)
{
	EditorActionEntry e;
	e.meta.effect = Dia::API::CommandEffect::kObserve;
	EXPECT_EQ(SimKind::Query, EditorGateway::KindFor(e));
	e.meta.effect = Dia::API::CommandEffect::kControl;
	EXPECT_EQ(SimKind::Command, EditorGateway::KindFor(e));
	e.meta.effect = Dia::API::CommandEffect::kUnspecified;
	EXPECT_EQ(SimKind::Command, EditorGateway::KindFor(e));
}

TEST(EditorGatewayHelpers, EnvelopeFollowsTheDiaApiRule)
{
	Json::Value ok;
	ok["value"] = 1;
	Json::Value env = EditorGateway::MakeEnvelope(ok);
	EXPECT_TRUE(env["success"].asBool());
	EXPECT_EQ(1, env["data"]["value"].asInt());

	Json::Value bad;
	bad["error"] = "unknown_action";
	env = EditorGateway::MakeEnvelope(bad);
	EXPECT_FALSE(env["success"].asBool());
	EXPECT_EQ("unknown_action", env["error"].asString());
	EXPECT_FALSE(env.isMember("data"));

	env = EditorGateway::MakeEnvelope(Json::Value());
	EXPECT_TRUE(env["success"].asBool());
}

TEST(EditorGatewayHelpers, EnvelopeToReplyMapsStatusAndData)
{
	std::unique_ptr<SimReplyEvent> r(new SimReplyEvent());

	Json::Value env;
	env["success"]       = true;
	env["data"]["value"] = 5;
	EditorGateway::EnvelopeToReply(9, env, *r);
	EXPECT_EQ(9u, r->requestId);
	EXPECT_EQ(static_cast<uint32_t>(SimReplyStatus::Ok), r->status);
	Json::Value parsed;
	ASSERT_TRUE(Json::Reader().parse(r->json, parsed));
	EXPECT_EQ(5, parsed["value"].asInt());

	Json::Value scalar;
	scalar["success"] = true;
	scalar["data"]    = 42;
	EditorGateway::EnvelopeToReply(10, scalar, *r);
	EXPECT_EQ(static_cast<uint32_t>(SimReplyStatus::Ok), r->status);
	ASSERT_TRUE(Json::Reader().parse(r->json, parsed));
	EXPECT_TRUE(parsed.isObject());

	Json::Value fail;
	fail["success"] = false;
	fail["error"]   = "boom";
	EditorGateway::EnvelopeToReply(11, fail, *r);
	EXPECT_EQ(static_cast<uint32_t>(SimReplyStatus::HandlerFailed), r->status);
	ASSERT_TRUE(Json::Reader().parse(r->json, parsed));          // failure text travels in the reply JSON
	EXPECT_FALSE(parsed["success"].asBool());
	EXPECT_EQ("boom", parsed["error"].asString());

	Json::Value quoted;
	quoted["success"] = false;
	quoted["error"]   = std::string("bad \"x\"\n") + std::string(1000, 'z');   // quotes, newline, over-long
	EditorGateway::EnvelopeToReply(13, quoted, *r);
	ASSERT_TRUE(Json::Reader().parse(r->json, parsed));
	EXPECT_EQ(0u, parsed["error"].asString().find("bad \"x\"\n"));
	EXPECT_LE(parsed["error"].asString().size(), 256u);

	Json::Value noText;
	noText["success"] = false;
	EditorGateway::EnvelopeToReply(14, noText, *r);
	ASSERT_TRUE(Json::Reader().parse(r->json, parsed));
	EXPECT_EQ("handler failed", parsed["error"].asString());

	Json::Value big;
	big["success"]      = true;
	big["data"]["blob"] = std::string(Dia::DebugServer::kSimPayloadBytes, 'y');
	EditorGateway::EnvelopeToReply(12, big, *r);
	EXPECT_EQ(static_cast<uint32_t>(SimReplyStatus::TooLarge), r->status);
}

// --- Command line ------------------------------------------------------------------------------------------------

TEST(EditorGatewayArgs, NoFlagsMeansInert)
{
	const char* argv[] = { "CluicheEditor.exe", "editor.cluicheproj", "--project=foo.diagame" };
	GatewayOptions o;
	ParseGatewayArgs(3, argv, o);
	EXPECT_FALSE(o.automation);
	EXPECT_FALSE(o.hasPortOverride);
}

TEST(EditorGatewayArgs, AutomationAndPortOverride)
{
	const char* argv[] = { "CluicheEditor.exe", "--automation", "--gateway-port=9100" };
	GatewayOptions o;
	ParseGatewayArgs(3, argv, o);
	EXPECT_TRUE(o.automation);
	EXPECT_TRUE(o.hasPortOverride);
	EXPECT_FALSE(o.portInvalid);
	EXPECT_EQ(9100, o.port);
}

TEST(EditorGatewayArgs, Argv0IsNeverAFlag)
{
	const char* argv[] = { "--automation" };
	GatewayOptions o;
	ParseGatewayArgs(1, argv, o);
	EXPECT_FALSE(o.automation);
}

TEST(EditorGatewayArgs, InvalidPortsAreFlaggedAndIgnored)
{
	const char* cases[] = { "--gateway-port=", "--gateway-port=abc", "--gateway-port=0", "--gateway-port=65536", "--gateway-port=12x" };
	for (const char* c : cases)
	{
		const char* argv[] = { "CluicheEditor.exe", "--automation", c };
		GatewayOptions o;
		ParseGatewayArgs(3, argv, o);
		EXPECT_TRUE(o.automation) << c;
		EXPECT_FALSE(o.hasPortOverride) << c;
		EXPECT_TRUE(o.portInvalid) << c;
	}
}

TEST(EditorGatewayArgs, PortBoundaries)
{
	const char* argv1[] = { "x", "--gateway-port=1" };
	GatewayOptions o1;
	ParseGatewayArgs(2, argv1, o1);
	EXPECT_TRUE(o1.hasPortOverride);
	EXPECT_EQ(1, o1.port);

	const char* argv2[] = { "x", "--gateway-port=65535" };
	GatewayOptions o2;
	ParseGatewayArgs(2, argv2, o2);
	EXPECT_TRUE(o2.hasPortOverride);
	EXPECT_EQ(65535, o2.port);
}
