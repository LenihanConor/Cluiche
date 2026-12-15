#include <gtest/gtest.h>
#include <DiaAPI/CommandRegistry/CommandEffect.h>
#include <DiaAPI/CommandRegistry/CommandMeta.h>
#include <DiaAPI/CommandRegistry/CommandRegistry.h>
#include <DiaCore/Json/external/json/json.h>
#include <cmath>
#include <cstring>
#include <limits>
#include <string>

using namespace Dia::API;

TEST(CommandEffect, ToString_AllValues)
{
	EXPECT_STREQ(CommandEffectToString(CommandEffect::kUnspecified), "unspecified");
	EXPECT_STREQ(CommandEffectToString(CommandEffect::kObserve), "observe");
	EXPECT_STREQ(CommandEffectToString(CommandEffect::kControl), "control");
	EXPECT_STREQ(CommandEffectToString(CommandEffect::kDestructive), "destructive");
}

TEST(CommandEffect, ToString_OutOfRangeIsUnspecified)
{
	EXPECT_STREQ(CommandEffectToString(static_cast<CommandEffect>(200)), "unspecified");
}

TEST(CommandEffect, UnspecifiedIsZero)
{
	EXPECT_EQ(static_cast<unsigned>(CommandEffect::kUnspecified), 0u);
}

TEST(CommandMeta, Defaults)
{
	CommandMeta m;
	EXPECT_EQ(m.description, nullptr);
	EXPECT_EQ(m.category, nullptr);
	EXPECT_EQ(m.owner, nullptr);
	EXPECT_EQ(m.params, nullptr);
	EXPECT_EQ(m.paramCount, 0u);
	EXPECT_FALSE(m.noArgs);
	EXPECT_EQ(m.effect, CommandEffect::kUnspecified);
}

TEST(CommandRisk, Defaults)
{
	CommandRisk r;
	EXPECT_FALSE(r.risky);
	EXPECT_EQ(r.description[0], '\0');
	EXPECT_EQ(r.description[255], '\0');
}

TEST(CommandRisk, CheckCallableStoredInFunction)
{
	CommandRiskCheck check = [](const Json::Value& params)
	{
		CommandRisk r;
		if (params.isMember("big"))
		{
			r.risky = true;
			std::strncpy(r.description, "big change", sizeof(r.description) - 1);
		}
		return r;
	};
	Json::Value p(Json::objectValue);
	EXPECT_FALSE(check(p).risky);
	p["big"] = true;
	CommandRisk r = check(p);
	EXPECT_TRUE(r.risky);
	EXPECT_STREQ(r.description, "big change");
}

TEST(CommandMeta, ToJson_Full)
{
	ValueParam ps[1];
	ps[0].name = "path"; ps[0].type = "string"; ps[0].required = true; ps[0].description = "a path";
	CommandMeta m;
	m.description = "does a thing"; m.category = "cells"; m.owner = "CellSystem";
	m.params = ps; m.paramCount = 1; m.effect = CommandEffect::kControl;
	Json::Value out(Json::objectValue);
	out["name"] = "keep.me";
	CommandMetaToJson(m, out);
	EXPECT_EQ(out["name"].asString(), "keep.me");
	EXPECT_EQ(out["description"].asString(), "does a thing");
	EXPECT_EQ(out["category"].asString(), "cells");
	EXPECT_EQ(out["owner"].asString(), "CellSystem");
	EXPECT_FALSE(out["noArgs"].asBool());
	EXPECT_EQ(out["effect"].asString(), "control");
	ASSERT_TRUE(out["params"].isArray());
	ASSERT_EQ(out["params"].size(), 1u);
	EXPECT_EQ(out["params"][0]["name"].asString(), "path");
	EXPECT_EQ(out["params"][0]["type"].asString(), "string");
	EXPECT_TRUE(out["params"][0]["required"].asBool());
	EXPECT_EQ(out["params"][0]["description"].asString(), "a path");
}

TEST(CommandMeta, ToJson_AllNull)
{
	CommandMeta m;
	Json::Value out(Json::objectValue);
	CommandMetaToJson(m, out);
	EXPECT_EQ(out["description"].asString(), "");
	EXPECT_EQ(out["category"].asString(), "");
	EXPECT_EQ(out["owner"].asString(), "");
	EXPECT_EQ(out["effect"].asString(), "unspecified");
	EXPECT_FALSE(out["noArgs"].asBool());
	ASSERT_TRUE(out.isMember("params"));
	EXPECT_TRUE(out["params"].isArray());
	EXPECT_EQ(out["params"].size(), 0u);
}

TEST(CommandMeta, ToJson_NoArgsTrue)
{
	CommandMeta m;
	m.noArgs = true;
	Json::Value out(Json::objectValue);
	CommandMetaToJson(m, out);
	EXPECT_TRUE(out["noArgs"].asBool());
}

TEST(CommandMeta, ToJson_EffectEmittedForEach)
{
	const CommandEffect effects[] = { CommandEffect::kUnspecified, CommandEffect::kObserve, CommandEffect::kControl, CommandEffect::kDestructive };
	const char* names[] = { "unspecified", "observe", "control", "destructive" };
	for (int i = 0; i < 4; ++i)
	{
		CommandMeta m;
		m.effect = effects[i];
		Json::Value out(Json::objectValue);
		CommandMetaToJson(m, out);
		EXPECT_EQ(out["effect"].asString(), names[i]);
	}
}

TEST(CommandMeta, ToJson_ParamRangeEnumUnit)
{
	ValueParam p;
	p.name = "speed"; p.type = "enum"; p.unit = "m"; p.hasRange = true; p.min = 1.0f; p.max = 5.0f; p.enumValues = "a|b";
	Json::Value j = ValueParamToJson(p);
	EXPECT_EQ(j["unit"].asString(), "m");
	EXPECT_FLOAT_EQ(j["min"].asFloat(), 1.0f);
	EXPECT_FLOAT_EQ(j["max"].asFloat(), 5.0f);
	EXPECT_EQ(j["values"].asString(), "a|b");
}

TEST(CommandMeta, ValueParamToJson_OptionalsOmittedWhenUnset)
{
	ValueParam p;
	p.name = "x";
	Json::Value j = ValueParamToJson(p);
	EXPECT_EQ(j["type"].asString(), "string");
	EXPECT_EQ(j["description"].asString(), "");
	EXPECT_FALSE(j.isMember("unit"));
	EXPECT_FALSE(j.isMember("min"));
	EXPECT_FALSE(j.isMember("max"));
	EXPECT_FALSE(j.isMember("values"));
}

TEST(CommandMeta, ValueParamToJson_NaNRangeOmitted)
{
	ValueParam p;
	p.name = "x"; p.hasRange = true; p.min = std::numeric_limits<float>::quiet_NaN(); p.max = 1.0f;
	Json::Value j = ValueParamToJson(p);
	EXPECT_FALSE(j.isMember("min"));
	EXPECT_FALSE(j.isMember("max"));
	p.min = 0.0f; p.max = std::numeric_limits<float>::infinity();
	j = ValueParamToJson(p);
	EXPECT_FALSE(j.isMember("min"));
	EXPECT_FALSE(j.isMember("max"));
}

TEST(CommandMeta, ParamStyle_DefaultIsCompact)
{
	ValueParam p;
	p.name = "x";
	EXPECT_EQ(ValueParamToJson(p).toStyledString(), ValueParamToJson(p, ParamJsonStyle::kCompact).toStyledString());
}

TEST(CommandMeta, ParamStyle_FullAlwaysEmitsEveryKey)
{
	ValueParam p;
	p.name = "x";
	Json::Value j = ValueParamToJson(p, ParamJsonStyle::kFull);
	EXPECT_EQ(j["name"].asString(), "x");
	EXPECT_EQ(j["type"].asString(), "");
	EXPECT_FALSE(j["required"].asBool());
	EXPECT_EQ(j["description"].asString(), "");
	ASSERT_TRUE(j.isMember("unit"));
	EXPECT_EQ(j["unit"].asString(), "");
	ASSERT_TRUE(j.isMember("hasRange"));
	EXPECT_FALSE(j["hasRange"].asBool());
	EXPECT_FALSE(j.isMember("min"));
	EXPECT_FALSE(j.isMember("max"));
	ASSERT_TRUE(j.isMember("enum"));
	EXPECT_EQ(j["enum"].asString(), "");
	EXPECT_FALSE(j.isMember("values"));
}

TEST(CommandMeta, ParamStyle_FullRangeAndEnum)
{
	ValueParam p;
	p.name = "s"; p.type = "enum"; p.unit = "m"; p.hasRange = true; p.min = 1.0f; p.max = 5.0f; p.enumValues = "a|b";
	Json::Value j = ValueParamToJson(p, ParamJsonStyle::kFull);
	EXPECT_EQ(j["unit"].asString(), "m");
	EXPECT_TRUE(j["hasRange"].asBool());
	EXPECT_FLOAT_EQ(j["min"].asFloat(), 1.0f);
	EXPECT_FLOAT_EQ(j["max"].asFloat(), 5.0f);
	EXPECT_EQ(j["enum"].asString(), "a|b");
}

TEST(CommandMeta, ParamStyle_MetaToJsonPassesStyleThrough)
{
	ValueParam ps[1];
	ps[0].name = "x";
	CommandMeta m;
	m.params = ps; m.paramCount = 1;
	Json::Value compact(Json::objectValue), full(Json::objectValue);
	CommandMetaToJson(m, compact);
	CommandMetaToJson(m, full, ParamJsonStyle::kFull);
	EXPECT_FALSE(compact["params"][0].isMember("hasRange"));
	EXPECT_TRUE(full["params"][0].isMember("hasRange"));
}

TEST(CommandMeta, CommandInfoStructs_EffectDefaultsToUnspecifiedAndNoRiskCheck)
{
	const CommandInfo cli = CommandInfo();
	EXPECT_EQ(cli.meta.effect, CommandEffect::kUnspecified);
	EXPECT_FALSE(static_cast<bool>(cli.riskCheck));
	const CommandInfoJson json = CommandInfoJson();
	EXPECT_EQ(json.meta.effect, CommandEffect::kUnspecified);
	EXPECT_FALSE(static_cast<bool>(json.riskCheck));
}
