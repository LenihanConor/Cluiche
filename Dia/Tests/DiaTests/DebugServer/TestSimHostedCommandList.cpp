#include <gtest/gtest.h>

#include <DiaDebugServer/DebugServer.h>
#include <DiaDebugServer/ISimHostedCatalogue.h>
#include <DiaDebugServer/SimHelpInfo.h>
#include <DiaDebugServer/Testing/SimHelpTesting.h>
#include <DiaAPI/CommandRegistry/CommandRegistry.h>
#include <DiaCellLayers/Testing/LogCapture.h>
#include <DiaCore/CRC/StringCRC.h>

#include <memory>
#include <vector>
#include <string>

// Sim-Hosted Command Help, Task 4 (AC 5, 9): the DebugServer command list merges DiaAPI commands and the sim-hosted catalogue.

namespace Dia
{
	namespace DebugServer
	{
		struct DebugServerTestAccess
		{
			static void RegisterProtocolCommands(DebugServer& s) { s.RegisterProtocolCommands(); }
		};
	}
}

namespace
{
	using Dia::CellLayers::Testing::LogCapture;
	using Dia::Core::StringCRC;
	using Dia::DebugServer::BuildMergedCommandList;
	using Dia::DebugServer::CopyHelp;
	using Dia::DebugServer::DebugServer;
	using Dia::DebugServer::SimHelpInfo;
	using Dia::DebugServer::SimHelpStored;
	using Dia::DebugServer::SimKind;

	std::unique_ptr<DebugServer> NewServer() { return std::make_unique<DebugServer>(); }

	SimHelpStored RichHelp(const char* description)
	{
		static const Dia::API::ValueParam params[] = {
			{ "x", "int", true, "the column" },
			{ "mode", "enum", false, "how", nullptr, false, 0.0f, 0.0f, "a|b" },
		};
		SimHelpInfo info;
		info.meta.description = description;
		info.meta.category = "cells";
		info.meta.owner = "DiaCellLayers";
		info.meta.params = params;
		info.meta.paramCount = 2;
		SimHelpStored out;
		CopyHelp(info, out);
		return out;
	}

	const Json::Value* FindDetail(const Json::Value& list, const char* name)
	{
		const Json::Value& details = list["command_details"];
		for (Json::ArrayIndex i = 0; i < details.size(); ++i)
		{
			if (details[i]["name"].asString() == name) { return &details[i]; }
		}
		return nullptr;
	}

	unsigned CountDetail(const Json::Value& list, const char* name)
	{
		unsigned n = 0;
		const Json::Value& details = list["command_details"];
		for (Json::ArrayIndex i = 0; i < details.size(); ++i)
		{
			if (details[i]["name"].asString() == name) { ++n; }
		}
		return n;
	}

	unsigned CountName(const Json::Value& list, const char* name)
	{
		unsigned n = 0;
		const Json::Value& names = list["api_commands"];
		for (Json::ArrayIndex i = 0; i < names.size(); ++i)
		{
			if (names[i].asString() == name) { ++n; }
		}
		return n;
	}

	class SimHostedCommandListTest : public ::testing::Test
	{
	protected:
		void SetUp() override
		{
			if (!Dia::API::IsInitialized()) { Dia::API::Initialize(); mInitializedHere = true; }
		}
		void TearDown() override
		{
			Dia::API::UnregisterCommand(StringCRC("cmdlist.dup"));
			Dia::API::UnregisterCommand(StringCRC("cmdlist.api_only"));
			if (mInitializedHere) { Dia::API::Shutdown(); }
		}

		static bool RegisterApi(const char* name, const char* description)
		{
			Dia::API::CommandInfo info;
			info.name = StringCRC(name);
			info.meta.description = description;
			info.meta.category = "apicat";
			info.meta.owner = "TestSimHostedCommandList";
			info.version = "1.0.0";
			info.example = "";
			info.callback = [](const Dia::API::CommandArgs&) { return 0; };
			return Dia::API::RegisterCommand(info);
		}

		bool mInitializedHere = false;
	};
}

TEST_F(SimHostedCommandListTest, SimNamesAppearWithDescriptionCategoryOwnerAndParams)
{
	auto s = NewServer();
	ASSERT_TRUE(s->RegisterSimHosted(StringCRC("cmdlist.sim_cmd"), SimKind::Command, RichHelp("sim command help")));

	const Json::Value list = BuildMergedCommandList(s.get());
	EXPECT_EQ(1u, CountName(list, "cmdlist.sim_cmd"));
	const Json::Value* d = FindDetail(list, "cmdlist.sim_cmd");
	ASSERT_NE(nullptr, d);
	EXPECT_EQ("sim", (*d)["source"].asString());
	EXPECT_EQ("command", (*d)["kind"].asString());
	EXPECT_EQ("sim command help", (*d)["description"].asString());
	EXPECT_EQ("cells", (*d)["category"].asString());
	EXPECT_EQ("DiaCellLayers", (*d)["owner"].asString());
	ASSERT_EQ(2u, (*d)["params"].size());
	EXPECT_EQ("x", (*d)["params"][0]["name"].asString());
	EXPECT_EQ("int", (*d)["params"][0]["type"].asString());
	EXPECT_TRUE((*d)["params"][0]["required"].asBool());
	EXPECT_EQ("the column", (*d)["params"][0]["description"].asString());
	EXPECT_EQ("a|b", (*d)["params"][1]["enum"].asString());
}

TEST_F(SimHostedCommandListTest, SimQueryKindIsReported)
{
	auto s = NewServer();
	ASSERT_TRUE(s->RegisterSimHosted(StringCRC("cmdlist.sim_q"), SimKind::Query, RichHelp("a query")));
	const Json::Value list = BuildMergedCommandList(s.get());
	const Json::Value* d = FindDetail(list, "cmdlist.sim_q");
	ASSERT_NE(nullptr, d);
	EXPECT_EQ("query", (*d)["kind"].asString());
}

TEST_F(SimHostedCommandListTest, MergesWithDiaApiCommands)
{
	ASSERT_TRUE(RegisterApi("cmdlist.api_only", "api help"));
	auto s = NewServer();
	ASSERT_TRUE(s->RegisterSimHosted(StringCRC("cmdlist.sim_cmd"), SimKind::Command, RichHelp("sim help")));

	const Json::Value list = BuildMergedCommandList(s.get());
	const Json::Value* api = FindDetail(list, "cmdlist.api_only");
	const Json::Value* sim = FindDetail(list, "cmdlist.sim_cmd");
	ASSERT_NE(nullptr, api);
	ASSERT_NE(nullptr, sim);
	EXPECT_EQ("api", (*api)["source"].asString());
	EXPECT_EQ("api help", (*api)["description"].asString());
	EXPECT_EQ("apicat", (*api)["category"].asString());
	EXPECT_EQ("sim", (*sim)["source"].asString());
}

TEST_F(SimHostedCommandListTest, NameInBothIsReportedOnceFromTheMainHostedEntryWithAWarning)
{
	ASSERT_TRUE(RegisterApi("cmdlist.dup", "from the api"));
	auto s = NewServer();
	ASSERT_TRUE(s->RegisterSimHosted(StringCRC("cmdlist.dup"), SimKind::Command, RichHelp("from the sim")));

	LogCapture log("DebugServer");
	const Json::Value list = BuildMergedCommandList(s.get());
	EXPECT_EQ(1u, CountName(list, "cmdlist.dup"));
	EXPECT_EQ(1u, CountDetail(list, "cmdlist.dup"));
	const Json::Value* d = FindDetail(list, "cmdlist.dup");
	ASSERT_NE(nullptr, d);
	EXPECT_EQ("api", (*d)["source"].asString());
	EXPECT_EQ("from the api", (*d)["description"].asString());
	EXPECT_EQ(1u, log.Warnings("cmdlist.dup"));
}

TEST_F(SimHostedCommandListTest, ManyNamesInBothWarnForTheFirstFewThenOneSummary)
{
	auto s = NewServer();
	for (int i = 0; i < 8; ++i)
	{
		char name[48];
		sprintf_s(name, "cmdlist.many%d", i);
		ASSERT_TRUE(RegisterApi(name, "from the api"));
		ASSERT_TRUE(s->RegisterSimHosted(StringCRC(name), SimKind::Command, RichHelp("from the sim")));
	}

	LogCapture log("DebugServer");
	const Json::Value list = BuildMergedCommandList(s.get());
	for (int i = 0; i < 8; ++i)
	{
		char name[48];
		sprintf_s(name, "cmdlist.many%d", i);
		EXPECT_EQ(1u, CountName(list, name));       // reporting itself is unchanged
	}
	EXPECT_EQ(3u, log.Warnings("cmdlist.many"));    // named warnings stop at three
	EXPECT_EQ(1u, log.Warnings("5 more"));          // then one line counts the rest
	for (int i = 0; i < 8; ++i)
	{
		char name[48];
		sprintf_s(name, "cmdlist.many%d", i);
		Dia::API::UnregisterCommand(StringCRC(name));
	}
}

TEST_F(SimHostedCommandListTest, EmptyCatalogueAddsNothingAndNullCatalogueIsAccepted)
{
	ASSERT_TRUE(RegisterApi("cmdlist.api_only", "api help"));
	auto s = NewServer();
	const Json::Value withEmpty = BuildMergedCommandList(s.get());
	const Json::Value withNull = BuildMergedCommandList(nullptr);
	EXPECT_EQ(withNull["api_commands"].size(), withEmpty["api_commands"].size());
	EXPECT_EQ(withNull["command_details"].size(), withEmpty["command_details"].size());
	for (Json::ArrayIndex i = 0; i < withEmpty["command_details"].size(); ++i)
	{
		EXPECT_EQ("api", withEmpty["command_details"][i]["source"].asString());
	}
}

TEST_F(SimHostedCommandListTest, UnregisteredSimNameDisappears)
{
	auto s = NewServer();
	ASSERT_TRUE(s->RegisterSimHosted(StringCRC("cmdlist.sim_cmd"), SimKind::Command, RichHelp("sim help")));
	ASSERT_NE(nullptr, FindDetail(BuildMergedCommandList(s.get()), "cmdlist.sim_cmd"));
	s->UnregisterSimHosted(StringCRC("cmdlist.sim_cmd"));
	const Json::Value after = BuildMergedCommandList(s.get());
	EXPECT_EQ(nullptr, FindDetail(after, "cmdlist.sim_cmd"));
	EXPECT_EQ(0u, CountName(after, "cmdlist.sim_cmd"));
}

TEST_F(SimHostedCommandListTest, SimNamesStayOutOfTheDiaApiRegistry)
{
	auto s = NewServer();
	ASSERT_TRUE(s->RegisterSimHosted(StringCRC("cmdlist.sim_cmd"), SimKind::Command, RichHelp("sim help")));
	(void)BuildMergedCommandList(s.get());
	EXPECT_EQ(nullptr, Dia::API::GetCommand(StringCRC("cmdlist.sim_cmd")));
}

TEST_F(SimHostedCommandListTest, ListCommandsQueryServesTheMergedList)
{
	auto s = NewServer();
	Dia::DebugServer::DebugServerTestAccess::RegisterProtocolCommands(*s);
	ASSERT_TRUE(s->RegisterSimHosted(StringCRC("cmdlist.sim_cmd"), SimKind::Command, RichHelp("sim help")));
	const Json::Value r = s->GetQueryRegistry().Execute(StringCRC("list_commands"), Json::Value(Json::objectValue));
	EXPECT_EQ(1u, CountName(r, "cmdlist.sim_cmd"));
	EXPECT_NE(nullptr, FindDetail(r, "cmdlist.sim_cmd"));
	EXPECT_TRUE(r.isMember("query_commands"));
}

// ---- Exhaustive pass (Task 7) ----

namespace
{
	SimHelpStored SixteenParamHelp(const std::string& description, const std::vector<std::string>& names)
	{
		std::vector<Dia::API::ValueParam> params(16);
		for (int i = 0; i < 16; ++i)
			params[i] = { names[i].c_str(), "float", i % 2 == 0, "a parameter with a reasonably long description text", "m", true, -1.0f, 1.0f, nullptr };
		SimHelpInfo info;
		info.meta.description = description.c_str();
		info.meta.category = "cells";
		info.meta.owner = "DiaCellLayers";
		info.meta.params = params.data();
		info.meta.paramCount = 16;
		SimHelpStored out;
		EXPECT_EQ(CopyHelp(info, out), Dia::DebugServer::SimHelpResult::Ok);
		return out;
	}
}

TEST_F(SimHostedCommandListTest, SixtyFourSimNamesWithSixteenParamsEachAreAllListed)
{
	auto s = NewServer();
	std::vector<std::string> pnames;
	for (int i = 0; i < 16; ++i) pnames.push_back("p" + std::to_string(i));
	for (int i = 0; i < 64; ++i)
		ASSERT_TRUE(s->RegisterSimHosted(StringCRC(("cmdlist.big" + std::to_string(i)).c_str()), i % 2 ? SimKind::Command : SimKind::Query,
		                                 SixteenParamHelp("help " + std::to_string(i), pnames))) << i;
	const Json::Value list = BuildMergedCommandList(s.get());
	for (int i = 0; i < 64; ++i)
	{
		const std::string n = "cmdlist.big" + std::to_string(i);
		ASSERT_EQ(1u, CountName(list, n.c_str())) << n;
		const Json::Value* d = FindDetail(list, n.c_str());
		ASSERT_NE(nullptr, d) << n;
		EXPECT_EQ("help " + std::to_string(i), (*d)["description"].asString());
		ASSERT_EQ(16u, (*d)["params"].size()) << n;
		EXPECT_EQ("p15", (*d)["params"][15]["name"].asString());
		EXPECT_TRUE((*d)["params"][15]["hasRange"].asBool());
	}
}

TEST_F(SimHostedCommandListTest, TrickyTextSurvivesTheJsonDocumentRoundTrip)
{
	const std::string tricky = "say \"hi\" \\ back\\slash\nnew\tline caf\xC3\xA9 \xF0\x9F\x98\x80 <b>&</b> \x01";
	auto s = NewServer();
	SimHelpInfo info;
	info.meta.description = tricky.c_str();
	info.meta.category = "q\"c";
	info.meta.owner = "o\\o";
	SimHelpStored stored;
	ASSERT_EQ(CopyHelp(info, stored), Dia::DebugServer::SimHelpResult::Ok);
	ASSERT_TRUE(s->RegisterSimHosted(StringCRC("cmdlist.tricky"), SimKind::Command, stored));

	const Json::Value list = BuildMergedCommandList(s.get());
	Json::StreamWriterBuilder wb;
	const std::string text = Json::writeString(wb, list);
	Json::Value parsed;
	Json::CharReaderBuilder rb;
	std::string errs;
	std::unique_ptr<Json::CharReader> reader(rb.newCharReader());
	ASSERT_TRUE(reader->parse(text.data(), text.data() + text.size(), &parsed, &errs)) << errs;
	const Json::Value* d = FindDetail(parsed, "cmdlist.tricky");
	ASSERT_NE(nullptr, d);
	EXPECT_EQ(tricky, (*d)["description"].asString());
	EXPECT_EQ("q\"c", (*d)["category"].asString());
	EXPECT_EQ("o\\o", (*d)["owner"].asString());
}

TEST_F(SimHostedCommandListTest, ListedJsonStaysValidWhenTheCatalogueMutatesAfterwards)
{
	auto s = NewServer();
	ASSERT_TRUE(s->RegisterSimHosted(StringCRC("cmdlist.snap"), SimKind::Command, RichHelp("held")));
	const Json::Value list = BuildMergedCommandList(s.get());
	s->UnregisterSimHosted(StringCRC("cmdlist.snap"));
	ASSERT_TRUE(s->RegisterSimHosted(StringCRC("cmdlist.other"), SimKind::Command, RichHelp("replacement")));
	const Json::Value* d = FindDetail(list, "cmdlist.snap");
	ASSERT_NE(nullptr, d);
	EXPECT_EQ("held", (*d)["description"].asString());
	EXPECT_EQ(2u, (*d)["params"].size());
	EXPECT_EQ(nullptr, FindDetail(list, "cmdlist.other"));
}

TEST_F(SimHostedCommandListTest, NameAlsoRegisteredAsAJsonCommandIsReportedOnceWithAWarning)
{
	Dia::API::CommandInfoJson info;
	info.name = StringCRC("cmdlist.dup");
	info.meta.description = "from the json api";
	info.meta.category = "apicat";
	info.meta.owner = "TestSimHostedCommandList";
	info.callback = [](const Json::Value&) { return Json::Value(Json::objectValue); };
	ASSERT_TRUE(Dia::API::RegisterCommandJson(info));
	auto s = NewServer();
	ASSERT_TRUE(s->RegisterSimHosted(StringCRC("cmdlist.dup"), SimKind::Command, RichHelp("from the sim")));

	LogCapture log("DebugServer");
	const Json::Value list = BuildMergedCommandList(s.get());
	Dia::API::UnregisterCommandJson(StringCRC("cmdlist.dup"));
	EXPECT_EQ(1u, CountName(list, "cmdlist.dup"));
	EXPECT_EQ(1u, CountDetail(list, "cmdlist.dup"));
	const Json::Value* d = FindDetail(list, "cmdlist.dup");
	ASSERT_NE(nullptr, d);
	EXPECT_EQ("api", (*d)["source"].asString());
	EXPECT_EQ("from the json api", (*d)["description"].asString());
	EXPECT_EQ(1u, log.Warnings("cmdlist.dup"));
}

TEST_F(SimHostedCommandListTest, EmptyOptionalFieldsListAsEmptyStringsForNullAndEmptyAlike)
{
	SimHelpInfo a; a.meta.description = "d";
	SimHelpInfo b; b.meta.description = "d"; b.meta.category = ""; b.meta.owner = "";
	SimHelpStored sa, sb;
	ASSERT_EQ(CopyHelp(a, sa), Dia::DebugServer::SimHelpResult::Ok);
	ASSERT_EQ(CopyHelp(b, sb), Dia::DebugServer::SimHelpResult::Ok);
	auto s = NewServer();
	ASSERT_TRUE(s->RegisterSimHosted(StringCRC("cmdlist.null"), SimKind::Query, sa));
	ASSERT_TRUE(s->RegisterSimHosted(StringCRC("cmdlist.empty"), SimKind::Query, sb));
	const Json::Value list = BuildMergedCommandList(s.get());
	const Json::Value* n = FindDetail(list, "cmdlist.null");
	const Json::Value* e = FindDetail(list, "cmdlist.empty");
	ASSERT_TRUE(n != nullptr && e != nullptr);
	EXPECT_EQ((*n)["category"], (*e)["category"]);
	EXPECT_EQ("", (*n)["category"].asString());
	EXPECT_EQ((*n)["owner"], (*e)["owner"]);
	EXPECT_EQ((*n)["params"].size(), (*e)["params"].size());
}

TEST_F(SimHostedCommandListTest, EntriesCarryEffectAndHasRiskCheck)
{
	ASSERT_TRUE(RegisterApi("cmdlist.api_only", "api help"));
	auto s = NewServer();
	SimHelpStored ctl = RichHelp("sim control");
	ctl.effect = Dia::API::CommandEffect::kControl;
	ASSERT_TRUE(s->RegisterSimHosted(StringCRC("cmdlist.sim_cmd"), SimKind::Command, ctl));
	SimHelpStored q = RichHelp("sim query");
	q.effect = Dia::API::CommandEffect::kDestructive;   // a query is always reported as observe
	ASSERT_TRUE(s->RegisterSimHosted(StringCRC("cmdlist.sim_q"), SimKind::Query, q));

	const Json::Value list = BuildMergedCommandList(s.get());
	const Json::Value* api = FindDetail(list, "cmdlist.api_only");
	const Json::Value* sc = FindDetail(list, "cmdlist.sim_cmd");
	const Json::Value* sq = FindDetail(list, "cmdlist.sim_q");
	ASSERT_NE(nullptr, api);
	ASSERT_NE(nullptr, sc);
	ASSERT_NE(nullptr, sq);
	EXPECT_EQ("unspecified", (*api)["effect"].asString());
	ASSERT_TRUE((*api).isMember("hasRiskCheck"));
	EXPECT_FALSE((*api)["hasRiskCheck"].asBool());
	EXPECT_EQ("control", (*sc)["effect"].asString());
	EXPECT_EQ("observe", (*sq)["effect"].asString());
}

TEST_F(SimHostedCommandListTest, HasRiskCheckTrueOnlyForCommandsWithAHook)
{
	Dia::API::CommandInfo cli;
	cli.name = StringCRC("cmdlist.risk_cli");
	cli.meta.description = "cli with hook";
	cli.meta.category = "apicat";
	cli.meta.owner = "TestSimHostedCommandList";
	cli.version = "1.0.0";
	cli.example = "";
	cli.callback = [](const Dia::API::CommandArgs&) { return 0; };
	cli.riskCheck = [](const Json::Value&) { return Dia::API::CommandRisk(); };
	ASSERT_TRUE(Dia::API::RegisterCommand(cli));

	Dia::API::CommandInfoJson js;
	js.name = StringCRC("cmdlist.risk_json");
	js.meta.description = "json with hook";
	js.meta.category = "apicat";
	js.meta.owner = "TestSimHostedCommandList";
	js.callback = [](const Json::Value&) { return Json::Value(Json::objectValue); };
	js.riskCheck = [](const Json::Value&) { return Dia::API::CommandRisk(); };
	ASSERT_TRUE(Dia::API::RegisterCommandJson(js));

	ASSERT_TRUE(RegisterApi("cmdlist.risk_none", "no hook"));

	const Json::Value list = BuildMergedCommandList(nullptr);
	const Json::Value* c = FindDetail(list, "cmdlist.risk_cli");
	const Json::Value* j = FindDetail(list, "cmdlist.risk_json");
	const Json::Value* n = FindDetail(list, "cmdlist.risk_none");
	ASSERT_TRUE(c != nullptr && j != nullptr && n != nullptr);
	EXPECT_TRUE((*c)["hasRiskCheck"].asBool());
	EXPECT_TRUE((*j)["hasRiskCheck"].asBool());
	EXPECT_FALSE((*n)["hasRiskCheck"].asBool());
}

TEST_F(SimHostedCommandListTest, ApiEffectIsTheRegisteredTag)
{
	Dia::API::CommandInfo info;
	info.name = StringCRC("cmdlist.api_only");
	info.meta.description = "tagged";
	info.meta.category = "apicat";
	info.meta.owner = "TestSimHostedCommandList";
	info.meta.effect = Dia::API::CommandEffect::kDestructive;
	info.version = "1.0.0";
	info.example = "";
	info.callback = [](const Dia::API::CommandArgs&) { return 0; };
	ASSERT_TRUE(Dia::API::RegisterCommand(info));
	const Json::Value list = BuildMergedCommandList(nullptr);
	const Json::Value* d = FindDetail(list, "cmdlist.api_only");
	ASSERT_NE(nullptr, d);
	EXPECT_EQ("destructive", (*d)["effect"].asString());
}
