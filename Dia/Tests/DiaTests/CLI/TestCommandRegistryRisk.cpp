////////////////////////////////////////////////////////////////////////////////
// Filename: TestCommandRegistryRisk.cpp
// GoogleTest suite - DiaAPI per-call risk check (Command Effect Tags, AC-3)
////////////////////////////////////////////////////////////////////////////////
#include <gtest/gtest.h>
#include <DiaAPI/CommandRegistry/CommandRegistry.h>
#include <DiaCore/Json/external/json/json.h>
#include <DiaCore/CRC/StringCRC.h>
#include <cstring>
#include <stdexcept>

using namespace Dia::API;
using Dia::Core::StringCRC;

class CommandRegistryRiskTest : public ::testing::Test
{
protected:
    void SetUp() override
    {
        if (IsInitialized())
            Shutdown();
        Initialize();
    }

    void TearDown() override
    {
        if (IsInitialized())
            Shutdown();
    }

    static CommandInfo MakeCli(const char* name, CommandRiskCheck check)
    {
        CommandInfo info;
        info.name = StringCRC(name);
        info.meta.description = "risk test";
        info.meta.category = "test";
        info.meta.owner = "Test";
        info.version = "1.0.0";
        info.example = "";
        info.callback = [](const CommandArgs&) { return 0; };
        info.riskCheck = check;
        return info;
    }

    static CommandInfoJson MakeJson(const char* name, CommandRiskCheck check)
    {
        CommandInfoJson info;
        info.name = StringCRC(name);
        info.meta.description = "risk test";
        info.meta.category = "test";
        info.meta.owner = "Test";
        info.callback = [](const Json::Value&) -> Json::Value { return Json::Value(Json::objectValue); };
        info.riskCheck = check;
        return info;
    }

    static CommandRisk Risky(const char* text)
    {
        CommandRisk r;
        r.risky = true;
        std::strncpy(r.description, text, sizeof(r.description) - 1);
        return r;
    }
};

TEST_F(CommandRegistryRiskTest, UnknownCommand_NotRisky)
{
    const CommandRisk r = CheckCommandRisk(StringCRC("risk.nope"), Json::Value(Json::objectValue));
    EXPECT_FALSE(r.risky);
    EXPECT_STREQ("", r.description);
}

TEST_F(CommandRegistryRiskTest, CliWithoutCheck_NotRisky)
{
    ASSERT_TRUE(RegisterCommand(MakeCli("risk-plain", CommandRiskCheck())));
    EXPECT_FALSE(CheckCommandRisk(StringCRC("risk-plain"), Json::Value(Json::objectValue)).risky);
}

TEST_F(CommandRegistryRiskTest, JsonWithoutCheck_NotRisky)
{
    ASSERT_TRUE(RegisterCommandJson(MakeJson("risk-plain-json", CommandRiskCheck())));
    EXPECT_FALSE(CheckCommandRisk(StringCRC("risk-plain-json"), Json::Value(Json::objectValue)).risky);
}

TEST_F(CommandRegistryRiskTest, CliWithCheck_ReturnsHookResultAndPassesParams)
{
    Json::Value seen;
    ASSERT_TRUE(RegisterCommand(MakeCli("risk-cli", [&seen](const Json::Value& p) { seen = p; return Risky("wipes the world"); })));
    Json::Value params(Json::objectValue);
    params["count"] = 7;
    const CommandRisk r = CheckCommandRisk(StringCRC("risk-cli"), params);
    EXPECT_TRUE(r.risky);
    EXPECT_STREQ("wipes the world", r.description);
    EXPECT_EQ(7, seen["count"].asInt());
}

TEST_F(CommandRegistryRiskTest, JsonWithCheck_ReturnsHookResultAndPassesParams)
{
    Json::Value seen;
    ASSERT_TRUE(RegisterCommandJson(MakeJson("risk-json", [&seen](const Json::Value& p) { seen = p; return Risky("big change"); })));
    Json::Value params(Json::objectValue);
    params["name"] = "abc";
    const CommandRisk r = CheckCommandRisk(StringCRC("risk-json"), params);
    EXPECT_TRUE(r.risky);
    EXPECT_STREQ("big change", r.description);
    EXPECT_EQ("abc", seen["name"].asString());
}

TEST_F(CommandRegistryRiskTest, HookDecidesPerCall)
{
    ASSERT_TRUE(RegisterCommandJson(MakeJson("risk-percall", [](const Json::Value& p) {
        return p.get("force", false).asBool() ? Risky("forced") : CommandRisk();
    })));
    Json::Value safe(Json::objectValue);
    Json::Value forced(Json::objectValue);
    forced["force"] = true;
    EXPECT_FALSE(CheckCommandRisk(StringCRC("risk-percall"), safe).risky);
    EXPECT_TRUE(CheckCommandRisk(StringCRC("risk-percall"), forced).risky);
}

TEST_F(CommandRegistryRiskTest, ThrowingHook_TreatedAsRisky)
{
    ASSERT_TRUE(RegisterCommandJson(MakeJson("risk-throw", [](const Json::Value&) -> CommandRisk { throw std::runtime_error("boom"); })));
    ASSERT_TRUE(RegisterCommand(MakeCli("risk-throw-cli", [](const Json::Value&) -> CommandRisk { throw 42; })));
    const CommandRisk a = CheckCommandRisk(StringCRC("risk-throw"), Json::Value(Json::objectValue));
    EXPECT_TRUE(a.risky);
    EXPECT_STREQ("risk check failed", a.description);
    const CommandRisk b = CheckCommandRisk(StringCRC("risk-throw-cli"), Json::Value(Json::objectValue));
    EXPECT_TRUE(b.risky);
    EXPECT_STREQ("risk check failed", b.description);
}

TEST_F(CommandRegistryRiskTest, UnterminatedDescription_IsTerminated)
{
    ASSERT_TRUE(RegisterCommandJson(MakeJson("risk-long", [](const Json::Value&) {
        CommandRisk r;
        r.risky = true;
        std::memset(r.description, 'x', sizeof(r.description));
        return r;
    })));
    const CommandRisk r = CheckCommandRisk(StringCRC("risk-long"), Json::Value(Json::objectValue));
    EXPECT_TRUE(r.risky);
    EXPECT_EQ(sizeof(r.description) - 1, std::strlen(r.description));
}

TEST_F(CommandRegistryRiskTest, AfterUnregister_NotRisky)
{
    ASSERT_TRUE(RegisterCommand(MakeCli("risk-gone", [](const Json::Value&) { return Risky("x"); })));
    ASSERT_TRUE(RegisterCommandJson(MakeJson("risk-gone-json", [](const Json::Value&) { return Risky("x"); })));
    EXPECT_TRUE(UnregisterCommand(StringCRC("risk-gone")));
    EXPECT_TRUE(UnregisterCommandJson(StringCRC("risk-gone-json")));
    EXPECT_FALSE(CheckCommandRisk(StringCRC("risk-gone"), Json::Value(Json::objectValue)).risky);
    EXPECT_FALSE(CheckCommandRisk(StringCRC("risk-gone-json"), Json::Value(Json::objectValue)).risky);
}

TEST_F(CommandRegistryRiskTest, CopyCommandInfo_KeepsHook)
{
    ASSERT_TRUE(RegisterCommand(MakeCli("risk-copy", [](const Json::Value&) { return Risky("x"); })));
    CommandInfo out;
    ASSERT_TRUE(CopyCommandInfo(StringCRC("risk-copy"), out));
    EXPECT_TRUE(static_cast<bool>(out.riskCheck));
}

TEST_F(CommandRegistryRiskTest, NullAndEmptyParams_HookStillRuns)
{
    ASSERT_TRUE(RegisterCommandJson(MakeJson("risk-null", [](const Json::Value& p) { return p.empty() ? Risky("empty") : CommandRisk(); })));
    EXPECT_TRUE(CheckCommandRisk(StringCRC("risk-null"), Json::Value()).risky);
    EXPECT_TRUE(CheckCommandRisk(StringCRC("risk-null"), Json::Value(Json::objectValue)).risky);
    Json::Value full(Json::objectValue);
    full["a"] = 1;
    EXPECT_FALSE(CheckCommandRisk(StringCRC("risk-null"), full).risky);
}

TEST_F(CommandRegistryRiskTest, NullParams_UnknownAndNoCheck_NotRisky)
{
    ASSERT_TRUE(RegisterCommand(MakeCli("risk-plain-null", CommandRiskCheck())));
    EXPECT_FALSE(CheckCommandRisk(StringCRC("risk-plain-null"), Json::Value()).risky);
    EXPECT_FALSE(CheckCommandRisk(StringCRC("risk-never-registered"), Json::Value()).risky);
}
