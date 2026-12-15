#include <gtest/gtest.h>
#include <DiaEditor/EditorActions/EditorActionRegistry.h>
#include <DiaEditor/EditorActions/EditorActionDescriptor.h>
#include <DiaCore/CRC/StringCRC.h>
#include <DiaCore/Json/external/json/json.h>
#include <DiaAPI/CommandRegistry/CommandRegistry.h>
#include <cstring>

using namespace Dia::Editor;
using namespace Dia::Core;

namespace
{
	// Build a minimal descriptor with a simple echo handler
	EditorActionDescriptor MakeDescriptor(
		const char* name,
		const char* owner = "TestOwner",
		DispatchThread thread = DispatchThread::kMainThread)
	{
		EditorActionDescriptor d;
		d.name           = StringCRC(name);
		d.meta.description    = "test description";
		d.meta.category       = "test";
		d.meta.owner          = owner;
		d.dispatchThread = thread;
		d.handler        = [](const Json::Value& /*p*/) {
			Json::Value r;
			r["success"] = true;
			return r;
		};
		return d;
	}
}

// ---------------------------------------------------------------------------
// Register
// ---------------------------------------------------------------------------

TEST(EditorActionRegistry, RegisterAction_ReturnsTrue)
{
	EditorActionRegistry reg;
	reg.Initialize();

	EXPECT_TRUE(reg.RegisterAction(MakeDescriptor("editor.test_action")));

	reg.Shutdown();
}

TEST(EditorActionRegistry, RegisterAction_EmptyName_ReturnsFalse)
{
	EditorActionRegistry reg;
	reg.Initialize();

	EditorActionDescriptor d = MakeDescriptor("placeholder");
	d.name = StringCRC();   // deliberately empty
	EXPECT_FALSE(reg.RegisterAction(d));

	reg.Shutdown();
}

TEST(EditorActionRegistry, RegisterAction_DuplicateName_ReturnsFalse)
{
	EditorActionRegistry reg;
	reg.Initialize();

	reg.RegisterAction(MakeDescriptor("editor.dup"));
	EXPECT_FALSE(reg.RegisterAction(MakeDescriptor("editor.dup")));

	reg.Shutdown();
}

TEST(EditorActionRegistry, GetManifest_ReflectsRegistrations)
{
	EditorActionRegistry reg;
	reg.Initialize();

	reg.RegisterAction(MakeDescriptor("editor.alpha"));
	reg.RegisterAction(MakeDescriptor("editor.beta"));

	EXPECT_EQ(reg.GetManifest().GetCount(), 2u);

	reg.Shutdown();
}

// ---------------------------------------------------------------------------
// Deregister
// ---------------------------------------------------------------------------

TEST(EditorActionRegistry, DeregisterActionsForOwner_RemovesMatchingEntries)
{
	EditorActionRegistry reg;
	reg.Initialize();

	reg.RegisterAction(MakeDescriptor("editor.owned_a", "OwnerA"));
	reg.RegisterAction(MakeDescriptor("editor.owned_b", "OwnerA"));
	reg.RegisterAction(MakeDescriptor("editor.other",   "OwnerB"));

	reg.DeregisterActionsForOwner(StringCRC("OwnerA"));

	EXPECT_EQ(reg.GetManifest().GetCount(), 1u);
	EXPECT_NE(reg.GetManifest().FindByName(StringCRC("editor.other")), nullptr);

	reg.Shutdown();
}

TEST(EditorActionRegistry, DeregisterActionsForOwner_AfterRemoval_ExecuteReturnsUnknown)
{
	EditorActionRegistry reg;
	reg.Initialize();

	reg.RegisterAction(MakeDescriptor("editor.removable", "TempOwner"));
	reg.DeregisterActionsForOwner(StringCRC("TempOwner"));

	Json::Value result = reg.ExecuteAction(StringCRC("editor.removable"), Json::Value{});

	EXPECT_FALSE(result["success"].asBool());
	EXPECT_STREQ(result["reason"].asCString(), "unknown_action");

	reg.Shutdown();
}

// ---------------------------------------------------------------------------
// Execute
// ---------------------------------------------------------------------------

TEST(EditorActionRegistry, ExecuteAction_KnownAction_CallsHandler)
{
	EditorActionRegistry reg;
	reg.Initialize();

	reg.RegisterAction(MakeDescriptor("editor.exec_me"));

	Json::Value result = reg.ExecuteAction(StringCRC("editor.exec_me"), Json::Value{});

	EXPECT_TRUE(result["success"].asBool());

	reg.Shutdown();
}

TEST(EditorActionRegistry, ExecuteAction_UnknownName_ReturnsUnknownAction)
{
	EditorActionRegistry reg;
	reg.Initialize();

	Json::Value result = reg.ExecuteAction(StringCRC("editor.does_not_exist"), Json::Value{});

	EXPECT_FALSE(result["success"].asBool());
	EXPECT_STREQ(result["reason"].asCString(), "unknown_action");

	reg.Shutdown();
}

TEST(EditorActionRegistry, ExecuteAction_UnknownName_ReportsErrorAndReason)
{
	EditorActionRegistry reg;
	reg.Initialize();

	Json::Value result = reg.ExecuteAction(StringCRC("editor.does_not_exist"), Json::Value{});

	EXPECT_FALSE(result["success"].asBool());
	ASSERT_TRUE(result["error"].isString());
	EXPECT_FALSE(result["error"].asString().empty());
	ASSERT_TRUE(result["reason"].isString());
	EXPECT_FALSE(result["reason"].asString().empty());

	reg.Shutdown();
}

namespace
{
	bool HasJsonCommand(const char* name)
	{
		static Dia::Core::Containers::DynamicArrayC<Dia::API::CommandInfoJson, 256> infos;
		infos.RemoveAll();
		Dia::API::ListJsonCommandInfos(infos);
		for (unsigned int i = 0; i < infos.Size(); ++i)
		{
			if (infos[i].name == StringCRC(name))
				return true;
		}
		return false;
	}
}

TEST(EditorActionRegistry, DeregisterActionsForOwner_UnregistersFromDiaAPI_AndAllowsReRegister)
{
	EditorActionRegistry reg;
	reg.Initialize();

	ASSERT_TRUE(reg.RegisterAction(MakeDescriptor("editor.dereg_api_a", "DeregApiOwner")));
	ASSERT_TRUE(reg.RegisterAction(MakeDescriptor("editor.dereg_api_b", "DeregApiOwner")));
	ASSERT_TRUE(HasJsonCommand("editor.dereg_api_a"));
	ASSERT_TRUE(HasJsonCommand("editor.dereg_api_b"));

	reg.DeregisterActionsForOwner(StringCRC("DeregApiOwner"));

	EXPECT_EQ(Dia::API::GetCommand(StringCRC("editor.dereg_api_a")), nullptr);
	EXPECT_EQ(Dia::API::GetCommand(StringCRC("editor.dereg_api_b")), nullptr);
	EXPECT_FALSE(HasJsonCommand("editor.dereg_api_a"));
	EXPECT_FALSE(HasJsonCommand("editor.dereg_api_b"));

	EXPECT_TRUE(reg.RegisterAction(MakeDescriptor("editor.dereg_api_a", "DeregApiOwner")));
	EXPECT_TRUE(HasJsonCommand("editor.dereg_api_a"));

	reg.DeregisterActionsForOwner(StringCRC("DeregApiOwner"));
	reg.Shutdown();
}

namespace
{
	bool FindJsonInfo(const char* name, Dia::API::CommandInfoJson& out)
	{
		static Dia::Core::Containers::DynamicArrayC<Dia::API::CommandInfoJson, 256> infos;
		infos.RemoveAll();
		Dia::API::ListJsonCommandInfos(infos);
		for (unsigned int i = 0; i < infos.Size(); ++i)
		{
			if (infos[i].name == StringCRC(name))
			{
				out = infos[i];
				return true;
			}
		}
		return false;
	}
}

TEST(EditorActionRegistry, RegisterAction_ParamsReachDiaAPI_EvenAfterCallerArrayIsGone)
{
	EditorActionRegistry reg;
	reg.Initialize();

	{
		Dia::API::ValueParam local[2];
		local[0].name = "typeId";   local[0].type = "string"; local[0].required = true;  local[0].description = "Plugin type";
		local[1].name = "force";    local[1].type = "bool";   local[1].required = false; local[1].description = "Force it";
		EditorActionDescriptor d = MakeDescriptor("editor.params_api", "ParamsApiOwner");
		d.meta.params     = local;
		d.meta.paramCount = 2;
		ASSERT_TRUE(reg.RegisterAction(d));
		local[0].name = "clobbered";   // the caller's array is reused after registration
	}

	Dia::API::CommandInfoJson info;
	ASSERT_TRUE(FindJsonInfo("editor.params_api", info));
	ASSERT_EQ(2u, info.meta.paramCount);
	ASSERT_NE(nullptr, info.meta.params);
	EXPECT_STREQ("typeId", info.meta.params[0].name);
	EXPECT_TRUE(info.meta.params[0].required);
	EXPECT_STREQ("force", info.meta.params[1].name);

	reg.DeregisterActionsForOwner(StringCRC("ParamsApiOwner"));
	reg.Shutdown();
}

TEST(EditorActionRegistry, Shutdown_UnregistersEveryActionFromDiaAPI)
{
	EditorActionRegistry reg;
	reg.Initialize();
	Dia::API::ValueParam p[1];
	p[0].name = "x"; p[0].type = "int"; p[0].required = true; p[0].description = "x";
	EditorActionDescriptor d = MakeDescriptor("editor.shutdown_api", "ShutdownApiOwner");
	d.meta.params = p; d.meta.paramCount = 1;
	ASSERT_TRUE(reg.RegisterAction(d));
	ASSERT_TRUE(HasJsonCommand("editor.shutdown_api"));

	reg.Shutdown();

	EXPECT_FALSE(HasJsonCommand("editor.shutdown_api"));   // would dangle into the freed param copy
}

TEST(EditorActionRegistry, RegisterAction_ParamsSurviveOtherRegistrationsAndRemovals)
{
	EditorActionRegistry reg;
	reg.Initialize();

	Dia::API::ValueParam p[1];
	p[0].name = "x"; p[0].type = "int"; p[0].required = true; p[0].description = "x";
	EditorActionDescriptor keep = MakeDescriptor("editor.params_keep", "ParamsKeepOwner");
	keep.meta.params = p; keep.meta.paramCount = 1;
	ASSERT_TRUE(reg.RegisterAction(keep));

	for (int i = 0; i < 20; ++i)   // churn: register and remove other owners' actions around it
	{
		char name[64];
		sprintf_s(name, "editor.params_churn_%d", i);
		ASSERT_TRUE(reg.RegisterAction(MakeDescriptor(name, "ParamsChurnOwner")));
	}
	reg.DeregisterActionsForOwner(StringCRC("ParamsChurnOwner"));

	Dia::API::CommandInfoJson info;
	ASSERT_TRUE(FindJsonInfo("editor.params_keep", info));
	ASSERT_EQ(1u, info.meta.paramCount);
	EXPECT_STREQ("x", info.meta.params[0].name);

	reg.DeregisterActionsForOwner(StringCRC("ParamsKeepOwner"));
	reg.Shutdown();
}

TEST(EditorActionRegistry, ExecuteAction_ParamsPassedToHandler)
{
	EditorActionRegistry reg;
	reg.Initialize();

	EditorActionDescriptor d = MakeDescriptor("editor.echo");
	d.handler = [](const Json::Value& p) { return p; };
	reg.RegisterAction(d);

	Json::Value params;
	params["x"] = 42;
	Json::Value result = reg.ExecuteAction(StringCRC("editor.echo"), params);

	EXPECT_EQ(result["x"].asInt(), 42);

	reg.Shutdown();
}

// ---------------------------------------------------------------------------
// Manifest content
// ---------------------------------------------------------------------------

TEST(EditorActionRegistry, Manifest_ContainsCorrectMetadata)
{
	EditorActionRegistry reg;
	reg.Initialize();

	EditorActionDescriptor d = MakeDescriptor("editor.meta_check", "MetaOwner");
	d.meta.description    = "A rich description for AI tools.";
	d.meta.category       = "editor";
	d.dispatchThread = DispatchThread::kMainThread;
	reg.RegisterAction(d);

	const EditorActionEntry* entry = reg.GetManifest().FindByName(StringCRC("editor.meta_check"));
	ASSERT_NE(entry, nullptr);
	EXPECT_STREQ(entry->meta.description, "A rich description for AI tools.");
	EXPECT_STREQ(entry->meta.category, "editor");
	EXPECT_STREQ(entry->meta.owner, "MetaOwner");
	EXPECT_EQ(entry->dispatchThread, DispatchThread::kMainThread);

	reg.Shutdown();
}

// ---------------------------------------------------------------------------
// Command effect tags + caller-thread rule
// ---------------------------------------------------------------------------

TEST(EditorActionRegistry, Descriptor_EffectDefaultsToUnspecified)
{
	EditorActionDescriptor d;
	EXPECT_EQ(d.meta.effect, Dia::API::CommandEffect::kUnspecified);
}

TEST(EditorActionRegistry, CallerThread_Control_Rejected)
{
	EditorActionRegistry reg;
	reg.Initialize();

	EditorActionDescriptor d = MakeDescriptor("editor.caller_control", "TestOwner", DispatchThread::kCallerThread);
	d.meta.effect = Dia::API::CommandEffect::kControl;
	EXPECT_FALSE(reg.RegisterAction(d));
	EXPECT_EQ(reg.GetManifest().GetCount(), 0u);
	EXPECT_EQ(reg.GetManifest().FindByName(StringCRC("editor.caller_control")), nullptr);

	reg.Shutdown();
}

TEST(EditorActionRegistry, CallerThread_Destructive_Rejected)
{
	EditorActionRegistry reg;
	reg.Initialize();

	EditorActionDescriptor d = MakeDescriptor("editor.caller_destructive", "TestOwner", DispatchThread::kCallerThread);
	d.meta.effect = Dia::API::CommandEffect::kDestructive;
	EXPECT_FALSE(reg.RegisterAction(d));
	EXPECT_EQ(reg.GetManifest().GetCount(), 0u);

	reg.Shutdown();
}

TEST(EditorActionRegistry, CallerThread_Unspecified_Rejected)
{
	EditorActionRegistry reg;
	reg.Initialize();

	EditorActionDescriptor d = MakeDescriptor("editor.caller_unspecified", "TestOwner", DispatchThread::kCallerThread);
	EXPECT_EQ(d.meta.effect, Dia::API::CommandEffect::kUnspecified);
	EXPECT_FALSE(reg.RegisterAction(d));
	EXPECT_EQ(reg.GetManifest().GetCount(), 0u);

	reg.Shutdown();
}

TEST(EditorActionRegistry, CallerThread_Observe_Accepted)
{
	EditorActionRegistry reg;
	reg.Initialize();

	EditorActionDescriptor d = MakeDescriptor("editor.caller_observe", "TestOwner", DispatchThread::kCallerThread);
	d.meta.effect = Dia::API::CommandEffect::kObserve;
	EXPECT_TRUE(reg.RegisterAction(d));
	EXPECT_EQ(reg.GetManifest().GetCount(), 1u);

	reg.Shutdown();
}

TEST(EditorActionRegistry, MainThread_AnyEffect_Accepted)
{
	EditorActionRegistry reg;
	reg.Initialize();

	const Dia::API::CommandEffect effects[] = {
		Dia::API::CommandEffect::kUnspecified, Dia::API::CommandEffect::kObserve,
		Dia::API::CommandEffect::kControl,     Dia::API::CommandEffect::kDestructive };
	const char* names[] = { "editor.main_u", "editor.main_o", "editor.main_c", "editor.main_d" };
	for (int i = 0; i < 4; ++i)
	{
		EditorActionDescriptor d = MakeDescriptor(names[i]);
		d.meta.effect = effects[i];
		EXPECT_TRUE(reg.RegisterAction(d)) << names[i];
	}
	EXPECT_EQ(reg.GetManifest().GetCount(), 4u);

	reg.Shutdown();
}

TEST(EditorActionRegistry, Effect_VisibleOnManifestEntry)
{
	EditorActionRegistry reg;
	reg.Initialize();

	EditorActionDescriptor d = MakeDescriptor("editor.effect_visible");
	d.meta.effect = Dia::API::CommandEffect::kDestructive;
	ASSERT_TRUE(reg.RegisterAction(d));

	const EditorActionEntry* entry = reg.GetManifest().FindByName(StringCRC("editor.effect_visible"));
	ASSERT_NE(entry, nullptr);
	EXPECT_EQ(entry->meta.effect, Dia::API::CommandEffect::kDestructive);
	EXPECT_EQ(entry->GetMeta().effect, Dia::API::CommandEffect::kDestructive);

	reg.Shutdown();
}

TEST(EditorActionRegistry, Params_CopiedIntoEntry_NotAliasedToCaller)
{
	EditorActionRegistry reg;
	reg.Initialize();

	{
		EditorActionParam params[2];
		params[0].name = "a"; params[0].type = "string"; params[0].required = true;
		params[1].name = "b"; params[1].type = "int";    params[1].required = false;
		EditorActionDescriptor d = MakeDescriptor("editor.with_params");
		d.meta.params     = params;
		d.meta.paramCount = 2;
		ASSERT_TRUE(reg.RegisterAction(d));
	}   // caller's array is gone

	const EditorActionEntry* entry = reg.GetManifest().FindByName(StringCRC("editor.with_params"));
	ASSERT_NE(entry, nullptr);
	const CommandMeta m = entry->GetMeta();
	ASSERT_EQ(m.paramCount, 2u);
	EXPECT_STREQ(m.params[0].name, "a");
	EXPECT_STREQ(m.params[1].name, "b");
	EXPECT_EQ(m.params, &entry->params.params[0u]);

	reg.Shutdown();
}

TEST(EditorActionRegistry, TooManyParams_Rejected)
{
	EditorActionRegistry reg;
	reg.Initialize();

	EditorActionParam params[EditorActionParamSchema::kMaxParams + 1];
	for (auto& p : params) { p.name = "p"; p.type = "string"; }
	EditorActionDescriptor d = MakeDescriptor("editor.too_many");
	d.meta.params     = params;
	d.meta.paramCount = EditorActionParamSchema::kMaxParams + 1;
	EXPECT_FALSE(reg.RegisterAction(d));
	EXPECT_EQ(reg.GetManifest().GetCount(), 0u);

	reg.Shutdown();
}

// ---------------------------------------------------------------------------
// Risk check (Command Effect Tags task 8)
// ---------------------------------------------------------------------------

namespace
{
	Dia::API::CommandRisk MakeRisk(bool risky, const char* text)
	{
		Dia::API::CommandRisk r;
		r.risky = risky;
		std::strncpy(r.description, text, sizeof(r.description) - 1);
		return r;
	}
}

TEST(EditorActionRegistry, CheckActionRisk_UnknownAction_NotRisky)
{
	EditorActionRegistry reg;
	reg.Initialize();
	const Dia::API::CommandRisk r = reg.CheckActionRisk(StringCRC("no.such"), Json::Value());
	EXPECT_FALSE(r.risky);
	EXPECT_STREQ(r.description, "");
	reg.Shutdown();
}

TEST(EditorActionRegistry, CheckActionRisk_NoCheck_NotRisky)
{
	EditorActionRegistry reg;
	reg.Initialize();
	ASSERT_TRUE(reg.RegisterAction(MakeDescriptor("risk.none")));
	EXPECT_FALSE(reg.CheckActionRisk(StringCRC("risk.none"), Json::Value()).risky);
	reg.Shutdown();
}

TEST(EditorActionRegistry, CheckActionRisk_WithCheck_ReturnsHookResultAndSeesParams)
{
	EditorActionRegistry reg;
	reg.Initialize();
	EditorActionDescriptor d = MakeDescriptor("risk.hook");
	d.riskCheck = [](const Json::Value& p) {
		return MakeRisk(p["n"].asInt() > 3, "too many");
	};
	ASSERT_TRUE(reg.RegisterAction(d));

	Json::Value hi; hi["n"] = 9;
	Json::Value lo; lo["n"] = 1;
	const Dia::API::CommandRisk a = reg.CheckActionRisk(StringCRC("risk.hook"), hi);
	EXPECT_TRUE(a.risky);
	EXPECT_STREQ(a.description, "too many");
	EXPECT_FALSE(reg.CheckActionRisk(StringCRC("risk.hook"), lo).risky);
	reg.Shutdown();
}

TEST(EditorActionRegistry, CheckActionRisk_ThrowingHook_Risky)
{
	EditorActionRegistry reg;
	reg.Initialize();
	EditorActionDescriptor d = MakeDescriptor("risk.throws");
	d.riskCheck = [](const Json::Value&) -> Dia::API::CommandRisk { throw 1; };
	ASSERT_TRUE(reg.RegisterAction(d));
	const Dia::API::CommandRisk r = reg.CheckActionRisk(StringCRC("risk.throws"), Json::Value());
	EXPECT_TRUE(r.risky);
	EXPECT_STREQ(r.description, "risk check failed");
	reg.Shutdown();
}

TEST(EditorActionRegistry, CheckActionRisk_DeregisteredAction_NotRisky)
{
	EditorActionRegistry reg;
	reg.Initialize();
	EditorActionDescriptor d = MakeDescriptor("risk.gone", "GoneOwner");
	d.riskCheck = [](const Json::Value&) { return MakeRisk(true, "x"); };
	ASSERT_TRUE(reg.RegisterAction(d));
	EXPECT_TRUE(reg.CheckActionRisk(StringCRC("risk.gone"), Json::Value()).risky);
	reg.DeregisterActionsForOwner(StringCRC("GoneOwner"));
	EXPECT_FALSE(reg.CheckActionRisk(StringCRC("risk.gone"), Json::Value()).risky);
	reg.Shutdown();
}

TEST(EditorActionRegistry, ManifestJson_HasRiskCheckOnlyForHookedAction)
{
	EditorActionRegistry reg;
	reg.Initialize();
	EditorActionDescriptor withHook = MakeDescriptor("risk.with");
	withHook.riskCheck = [](const Json::Value&) { return MakeRisk(false, ""); };
	ASSERT_TRUE(reg.RegisterAction(withHook));
	ASSERT_TRUE(reg.RegisterAction(MakeDescriptor("risk.without")));

	const EditorActionEntry* a = reg.GetManifest().FindByName(StringCRC("risk.with"));
	const EditorActionEntry* b = reg.GetManifest().FindByName(StringCRC("risk.without"));
	ASSERT_NE(a, nullptr);
	ASSERT_NE(b, nullptr);
	EXPECT_TRUE(EditorActionEntryToJson(*a)["hasRiskCheck"].asBool());
	EXPECT_FALSE(EditorActionEntryToJson(*b)["hasRiskCheck"].asBool());
	reg.Shutdown();
}

TEST(EditorActionRegistry, ChecksRiskAction_ExecutesThroughExecuteAction)
{
	EditorActionRegistry reg;
	reg.Initialize();
	reg.RegisterBuiltinActions();
	EditorActionDescriptor d = MakeDescriptor("risk.target");
	d.riskCheck = [](const Json::Value& p) {
		return MakeRisk(p["force"].asBool(), "forced");
	};
	ASSERT_TRUE(reg.RegisterAction(d));

	const EditorActionEntry* e = reg.GetManifest().FindByName(StringCRC("actions.check_risk"));
	ASSERT_NE(e, nullptr);
	EXPECT_EQ(e->dispatchThread, DispatchThread::kCallerThread);
	EXPECT_EQ(e->meta.effect, Dia::API::CommandEffect::kObserve);

	Json::Value args;
	args["action"] = "risk.target";
	args["params"]["force"] = true;
	Json::Value out = reg.ExecuteAction(StringCRC("actions.check_risk"), args);
	EXPECT_TRUE(out["risky"].asBool());
	EXPECT_EQ(out["description"].asString(), "forced");

	args["params"]["force"] = false;
	out = reg.ExecuteAction(StringCRC("actions.check_risk"), args);
	EXPECT_FALSE(out["risky"].asBool());

	Json::Value unknown;
	unknown["action"] = "no.such";
	out = reg.ExecuteAction(StringCRC("actions.check_risk"), unknown);
	EXPECT_FALSE(out["risky"].asBool());
	EXPECT_EQ(out["description"].asString(), "");
	reg.Shutdown();
}

TEST(EditorActionRegistry, CheckActionRisk_NullAndEmptyParams_HookStillRuns)
{
	EditorActionRegistry reg;
	reg.Initialize();
	EditorActionDescriptor d = MakeDescriptor("risk.nullparams");
	d.riskCheck = [](const Json::Value& p) { return MakeRisk(p.isNull() || p.empty(), "no params"); };
	ASSERT_TRUE(reg.RegisterAction(d));
	EXPECT_TRUE(reg.CheckActionRisk(StringCRC("risk.nullparams"), Json::Value()).risky);
	EXPECT_TRUE(reg.CheckActionRisk(StringCRC("risk.nullparams"), Json::Value(Json::objectValue)).risky);
	Json::Value full(Json::objectValue);
	full["a"] = 1;
	EXPECT_FALSE(reg.CheckActionRisk(StringCRC("risk.nullparams"), full).risky);
	reg.Shutdown();
}

TEST(EditorActionRegistry, ChecksRiskAction_MissingActionParam_NotRisky)
{
	EditorActionRegistry reg;
	reg.Initialize();
	reg.RegisterBuiltinActions();
	const Json::Value out = reg.ExecuteAction(StringCRC("actions.check_risk"), Json::Value(Json::objectValue));
	EXPECT_FALSE(out["risky"].asBool());
	EXPECT_EQ(out["description"].asString(), "");
	reg.Shutdown();
}

TEST(EditorActionRegistry, ChecksRiskAction_MalformedArgs_CleanNotRiskyAnswer)
{
	EditorActionRegistry reg;
	reg.Initialize();
	reg.RegisterBuiltinActions();
	EditorActionDescriptor d = MakeDescriptor("risk.target2");
	d.riskCheck = [](const Json::Value&) { return MakeRisk(true, "always"); };
	ASSERT_TRUE(reg.RegisterAction(d));

	Json::Value badArgs[4];
	badArgs[0] = Json::Value();                          // null
	badArgs[1] = Json::Value(Json::arrayValue);          // array
	badArgs[2] = Json::Value("risk.target2");            // bare string
	badArgs[3] = Json::Value(Json::objectValue);         // "action" is not a string
	badArgs[3]["action"] = Json::Value(Json::objectValue);
	for (const Json::Value& args : badArgs)
	{
		const Json::Value out = reg.ExecuteAction(StringCRC("actions.check_risk"), args);
		EXPECT_TRUE(out.isMember("risky")) << args.toStyledString();
		EXPECT_FALSE(out["risky"].asBool()) << args.toStyledString();
	}

	// A non-object "params" is passed through to the hook untouched.
	Json::Value scalarParams(Json::objectValue);
	scalarParams["action"] = "risk.target2";
	scalarParams["params"] = 5;
	EXPECT_TRUE(reg.ExecuteAction(StringCRC("actions.check_risk"), scalarParams)["risky"].asBool());
	reg.Shutdown();
}

TEST(EditorActionRegistry, ManifestJson_EffectForEveryValue)
{
	EditorActionRegistry reg;
	reg.Initialize();
	const struct { const char* name; Dia::API::CommandEffect effect; const char* text; } kCases[] = {
		{ "eff.unspec",  Dia::API::CommandEffect::kUnspecified, "unspecified" },
		{ "eff.observe", Dia::API::CommandEffect::kObserve,     "observe" },
		{ "eff.control", Dia::API::CommandEffect::kControl,     "control" },
		{ "eff.destroy", Dia::API::CommandEffect::kDestructive, "destructive" },
	};
	for (const auto& c : kCases)
	{
		EditorActionDescriptor d = MakeDescriptor(c.name);
		d.meta.effect = c.effect;
		ASSERT_TRUE(reg.RegisterAction(d)) << c.name;
	}
	for (const auto& c : kCases)
	{
		const EditorActionEntry* e = reg.GetManifest().FindByName(StringCRC(c.name));
		ASSERT_NE(e, nullptr) << c.name;
		EXPECT_EQ(EditorActionEntryToJson(*e)["effect"].asString(), c.text) << c.name;
	}
	reg.Shutdown();
}
