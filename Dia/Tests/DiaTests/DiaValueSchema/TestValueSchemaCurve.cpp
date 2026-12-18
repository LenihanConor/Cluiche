#include <gtest/gtest.h>
#include <DiaValueSchema/ValueInfo.h>
#include <DiaValueSchema/ValueSchemaLoader.h>
#include <DiaValueSchema/ValueSchemaQuery.h>
#include <string>

// DiaValueSchema `curve` value type (DiaAttribute curve-kind task 6).

using namespace Dia::ValueSchema;

namespace
{
	LoadResult LoadEntryFields(const std::string& extraFields)
	{
		const std::string text = std::string("{\"format\":\"dia.value_schema\",\"version\":1,\"for\":\"t\",\"entries\":[")
			+ "{\"key\":\"fit.water\",\"kind\":\"parameter\",\"label\":\"L\",\"description\":\"D\"" + extraFields + "}]}";
		return ValueSchemaLoader::LoadFromText(text.c_str(), "curve.schema.json");
	}

	LoadResult LoadCurve(const std::string& defaultJson)
	{
		return LoadEntryFields(",\"type\":\"curve\",\"default\":" + defaultJson);
	}

	void ExpectRejected(const LoadResult& r, const char* reasonPart)
	{
		EXPECT_FALSE(r.mOk);
		EXPECT_STREQ(r.mFailure.mEntry.AsCStr(), "fit.water");
		EXPECT_NE(std::string(r.mFailure.mReason.AsCStr()).find(reasonPart), std::string::npos) << r.mFailure.mReason.AsCStr();
	}

	void ExpectLoads(const char* defaultJson, const char* shape)
	{
		SCOPED_TRACE(defaultJson);
		const LoadResult r = LoadCurve(defaultJson);
		ASSERT_TRUE(r.mOk) << r.mFailure.mEntry.AsCStr() << ": " << r.mFailure.mReason.AsCStr();
		ASSERT_EQ(r.mEntries.Size(), 1u);
		EXPECT_EQ(r.mEntries[0].mType, ValueType::Curve);
		EXPECT_EQ(r.mEntries[0].mDefaultCurve["shape"].asString(), shape);
	}
}

TEST(ValueSchemaCurve, CurveIsAppendedAfterRefPairList)
{
	EXPECT_EQ(static_cast<int>(ValueType::RefPairList) + 1, static_cast<int>(ValueType::Curve));
}

TEST(ValueSchemaCurve, EveryShapeLoads)
{
	ExpectLoads("{\"shape\":\"linear\"}", "linear");
	ExpectLoads("{\"shape\":\"quadratic\",\"exponent\":3.0}", "quadratic");
	ExpectLoads("{\"shape\":\"exponential\",\"k\":-5}", "exponential");
	ExpectLoads("{\"shape\":\"logistic\",\"steepness\":20}", "logistic");
	ExpectLoads("{\"shape\":\"sine\"}", "sine");
	ExpectLoads("{\"shape\":\"step\",\"threshold\":0.25}", "step");
	ExpectLoads("{\"shape\":\"bell\",\"centre\":0.6,\"width\":0.2}", "bell");
}

TEST(ValueSchemaCurve, MissingMembersTakeDefaultsAndInvertIsAccepted)
{
	ExpectLoads("{\"shape\":\"bell\"}", "bell");
	ExpectLoads("{\"shape\":\"sine\",\"invert\":true}", "sine");
	ExpectLoads("{\"shape\":\"linear\",\"invert\":false}", "linear");
}

TEST(ValueSchemaCurve, RangeBoundariesAreInclusiveWhereStated)
{
	ExpectLoads("{\"shape\":\"quadratic\",\"exponent\":16}", "quadratic");
	ExpectLoads("{\"shape\":\"exponential\",\"k\":20}", "exponential");
	ExpectLoads("{\"shape\":\"exponential\",\"k\":-20}", "exponential");
	ExpectLoads("{\"shape\":\"logistic\",\"steepness\":0}", "logistic");
	ExpectLoads("{\"shape\":\"logistic\",\"steepness\":100}", "logistic");
	ExpectLoads("{\"shape\":\"step\",\"threshold\":0}", "step");
	ExpectLoads("{\"shape\":\"step\",\"threshold\":1}", "step");
	ExpectLoads("{\"shape\":\"bell\",\"centre\":0,\"width\":0.001}", "bell");
	ExpectLoads("{\"shape\":\"bell\",\"centre\":1,\"width\":1}", "bell");
}

TEST(ValueSchemaCurve, DefaultObjectIsKeptAsGiven)
{
	const LoadResult r = LoadCurve("{\"shape\":\"bell\",\"centre\":0.6,\"width\":0.2,\"invert\":true}");
	ASSERT_TRUE(r.mOk);
	const Json::Value& d = r.mEntries[0].mDefaultCurve;
	EXPECT_EQ(d["shape"].asString(), "bell");
	EXPECT_DOUBLE_EQ(d["centre"].asDouble(), 0.6);
	EXPECT_DOUBLE_EQ(d["width"].asDouble(), 0.2);
	EXPECT_TRUE(d["invert"].asBool());
}

TEST(ValueSchemaCurve, UnknownShapeFailsNamingTheEntry)
{
	ExpectRejected(LoadCurve("{\"shape\":\"zigzag\"}"), "zigzag");
}

TEST(ValueSchemaCurve, MissingOrNonStringShapeFails)
{
	ExpectRejected(LoadCurve("{}"), "shape");
	ExpectRejected(LoadCurve("{\"shape\":3}"), "shape");
}

TEST(ValueSchemaCurve, MemberForAnotherShapeFails)
{
	ExpectRejected(LoadCurve("{\"shape\":\"bell\",\"exponent\":2}"), "exponent");
	ExpectRejected(LoadCurve("{\"shape\":\"linear\",\"k\":2}"), "k");
	ExpectRejected(LoadCurve("{\"shape\":\"step\",\"centre\":0.5}"), "centre");
}

TEST(ValueSchemaCurve, ExtraUnknownMemberFails)
{
	ExpectRejected(LoadCurve("{\"shape\":\"bell\",\"wobble\":1}"), "wobble");
}

TEST(ValueSchemaCurve, OutOfRangeMembersFail)
{
	ExpectRejected(LoadCurve("{\"shape\":\"bell\",\"centre\":1.5}"), "centre");
	ExpectRejected(LoadCurve("{\"shape\":\"bell\",\"centre\":-0.1}"), "centre");
	ExpectRejected(LoadCurve("{\"shape\":\"bell\",\"width\":0}"), "width");
	ExpectRejected(LoadCurve("{\"shape\":\"bell\",\"width\":1.1}"), "width");
	ExpectRejected(LoadCurve("{\"shape\":\"quadratic\",\"exponent\":0}"), "exponent");
	ExpectRejected(LoadCurve("{\"shape\":\"quadratic\",\"exponent\":16.5}"), "exponent");
	ExpectRejected(LoadCurve("{\"shape\":\"exponential\",\"k\":21}"), "k");
	ExpectRejected(LoadCurve("{\"shape\":\"exponential\",\"k\":-21}"), "k");
	ExpectRejected(LoadCurve("{\"shape\":\"logistic\",\"steepness\":-1}"), "steepness");
	ExpectRejected(LoadCurve("{\"shape\":\"logistic\",\"steepness\":101}"), "steepness");
	ExpectRejected(LoadCurve("{\"shape\":\"step\",\"threshold\":1.01}"), "threshold");
}

TEST(ValueSchemaCurve, WrongMemberTypesFail)
{
	ExpectRejected(LoadCurve("{\"shape\":\"bell\",\"centre\":\"0.5\"}"), "centre");
	ExpectRejected(LoadCurve("{\"shape\":\"quadratic\",\"exponent\":true}"), "exponent");
	ExpectRejected(LoadCurve("{\"shape\":\"sine\",\"invert\":1}"), "invert");
	ExpectRejected(LoadCurve("{\"shape\":\"sine\",\"invert\":\"yes\"}"), "invert");
}

TEST(ValueSchemaCurve, MissingDefaultFails)
{
	ExpectRejected(LoadEntryFields(",\"type\":\"curve\""), "default");
}

TEST(ValueSchemaCurve, DefaultThatIsNotAnObjectFails)
{
	ExpectRejected(LoadCurve("0.5"), "default");
	ExpectRejected(LoadCurve("\"bell\""), "default");
	ExpectRejected(LoadCurve("[1]"), "default");
}

TEST(ValueSchemaCurve, MinMaxBandsUnitValueTypeAreNotAllowed)
{
	const std::string base = ",\"type\":\"curve\",\"default\":{\"shape\":\"linear\"}";
	ExpectRejected(LoadEntryFields(base + ",\"min\":0"), "min");
	ExpectRejected(LoadEntryFields(base + ",\"max\":1"), "max");
	ExpectRejected(LoadEntryFields(base + ",\"bands\":{\"a\":[0,1]}"), "bands");
	ExpectRejected(LoadEntryFields(base + ",\"unit\":\"m\""), "unit");
	ExpectRejected(LoadEntryFields(base + ",\"valueType\":\"float\""), "valueType");
}

TEST(ValueSchemaCurve, MapWithCurveValueTypeFails)
{
	ExpectRejected(LoadEntryFields(",\"type\":\"map\",\"keyRef\":\"a/b\",\"valueType\":\"curve\""), "valueType");
}

TEST(ValueSchemaCurve, QueryOutputShowsTypeAndDefaultObject)
{
	const LoadResult r = LoadCurve("{\"shape\":\"bell\",\"centre\":0.6,\"width\":0.2}");
	ASSERT_TRUE(r.mOk);
	const Json::Value j = ValueInfoToJson(r.mEntries[0]);
	EXPECT_EQ(j["type"].asString(), "curve");
	ASSERT_TRUE(j["default"].isObject());
	EXPECT_EQ(j["default"]["shape"].asString(), "bell");
	EXPECT_DOUBLE_EQ(j["default"]["centre"].asDouble(), 0.6);
}

TEST(ValueSchemaCurve, CopyRetainsDefaultCurve)
{
	const LoadResult r = LoadCurve("{\"shape\":\"step\",\"threshold\":0.3}");
	ASSERT_TRUE(r.mOk);
	const ValueInfo copy = r.mEntries[0];
	EXPECT_EQ(copy.mType, ValueType::Curve);
	EXPECT_EQ(copy.mDefaultCurve["shape"].asString(), "step");
	EXPECT_DOUBLE_EQ(copy.mDefaultCurve["threshold"].asDouble(), 0.3);
	ValueInfo assigned;
	assigned = r.mEntries[0];
	EXPECT_EQ(assigned.mDefaultCurve["shape"].asString(), "step");
	LoadResult r2 = r;	// ValueList copy path
	EXPECT_EQ(r2.mEntries[0].mDefaultCurve["shape"].asString(), "step");
}
