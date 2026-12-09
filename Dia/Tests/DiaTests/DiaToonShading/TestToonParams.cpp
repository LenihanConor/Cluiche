// TestToonParams.cpp - the toon parameter convention (AC 4, CPU side): sidecar range/default per field, clamp with
// one warning, fixed Pack layout, live tweak through the backing AttributeSet, parameter file at load.
// The read-back-shader half of AC 4 is deferred to the GPU read-back harness; ParamsReference.h mirrors params.sh.

#include <gtest/gtest.h>

#include <DiaToonShading/Testing/ParamsReference.h>
#include <DiaToonShading/Testing/SampleParams.h>

#include <DiaCore/Json/external/json/json.h>

#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

using namespace Dia::ToonShading;
using namespace Dia::ToonShading::Reference;
using Dia::Attribute::ParamError;
using Dia::Attribute::ParamWarnings;
using Dia::Core::StringCRC;

namespace
{
    const char* kSidecarPath = "Dia/DiaToonShading/Testing/Data/sample_params.schema.json";

    std::string ReadSidecar()
    {
        std::error_code ec;
        std::filesystem::path dir = std::filesystem::absolute(std::filesystem::path(__FILE__), ec).parent_path();
        while (!dir.empty())
        {
            const std::filesystem::path candidate = dir / kSidecarPath;
            if (std::filesystem::is_regular_file(candidate, ec))
            {
                std::ifstream in(candidate, std::ios::binary);
                std::stringstream ss;
                ss << in.rdbuf();
                return ss.str();
            }
            const std::filesystem::path parent = dir.parent_path();
            if (parent == dir) break;
            dir = parent;
        }
        ADD_FAILURE() << "sidecar not found: " << kSidecarPath;
        return std::string();
    }

    const std::string& SidecarText() { static const std::string t = ReadSidecar(); return t; }

    Json::Value ParseText(const std::string& text)
    {
        Json::Value v;
        Json::CharReaderBuilder b;
        std::string errs;
        std::istringstream in(text);
        EXPECT_TRUE(Json::parseFromStream(b, in, &v, &errs)) << errs;
        return v;
    }

    struct Fixture
    {
        ToonParamBlock<SampleParams> block;
        ParamError err;
        bool ok = false;
        Fixture() { ok = block.Load(SidecarText().c_str(), "sample_params", err); }

        Json::Value Pack(const std::string& body) const
        {
            char buf[32];
            snprintf(buf, sizeof(buf), "%016llx", static_cast<unsigned long long>(block.File().SchemaHash()));
            return ParseText(std::string("{\"format\":\"dia.toon_sample_params\",\"version\":1,\"basedOn\":\"") + buf + "\"," + body + "}");
        }
    };
}

TEST(ToonParams, SidecarLoadsAndBindingCoversEveryField)
{
    Fixture f;
    ASSERT_TRUE(f.ok) << f.err.reason.AsCStr();
    EXPECT_TRUE(f.block.Report().IsClean());
    EXPECT_EQ(f.block.Binding().BindingCount(), 6u);
    EXPECT_EQ(f.block.File().Schema().GetAttributeCount(), 6u);
}

TEST(ToonParams, EveryFieldHasSidecarRangeAndDefault)
{
    const Json::Value doc = ParseText(SidecarText());
    ASSERT_TRUE(doc["entries"].isArray());
    ASSERT_EQ(doc["entries"].size(), 6u);
    for (const Json::Value& e : doc["entries"])
    {
        const std::string key = e["key"].asString();
        const std::string type = e["type"].asString();
        EXPECT_TRUE(e.isMember("default")) << key;
        if (type == "float" || type == "int")
        {
            ASSERT_TRUE(e.isMember("min") && e.isMember("max")) << key;
            EXPECT_LT(e["min"].asDouble(), e["max"].asDouble()) << key;
            EXPECT_GE(e["default"].asDouble(), e["min"].asDouble()) << key;
            EXPECT_LE(e["default"].asDouble(), e["max"].asDouble()) << key;
        }
        else
        {
            EXPECT_TRUE(type == "bool" || type == "enum") << key;
        }
    }
}

TEST(ToonParams, SchemaRangesReachTheAttributeSet)
{
    Fixture f;
    ASSERT_TRUE(f.ok);
    const auto* w = f.block.File().Schema().FindAttribute(StringCRC("sample.width"));
    ASSERT_NE(w, nullptr);
    EXPECT_FLOAT_EQ(w->minimum_value, 0.5f);
    EXPECT_FLOAT_EQ(w->maximum_value, 8.0f);
    EXPECT_FLOAT_EQ(w->default_value, 2.0f);
}

TEST(ToonParams, LoadedDefaultsMatchStructDefaults)
{
    Fixture f;
    ASSERT_TRUE(f.ok);
    const SampleParams& s = f.block.Snapshot();
    const SampleParams d;
    EXPECT_FLOAT_EQ(s.strength, d.strength);
    EXPECT_FLOAT_EQ(s.width, d.width);
    EXPECT_FLOAT_EQ(s.threshold, d.threshold);
    EXPECT_EQ(s.enabled, d.enabled);
    EXPECT_EQ(s.steps, d.steps);
    EXPECT_EQ(s.mode, d.mode);
}

TEST(ToonParams, OutOfRangeClampsWithExactlyOneWarning)
{
    Fixture f;
    ASSERT_TRUE(f.ok);
    ParamWarnings warn;
    ParamError err;
    ASSERT_TRUE(f.block.ApplyPack(f.Pack("\"sample.width\":50.0"), warn, err)) << err.reason.AsCStr();
    EXPECT_EQ(warn.items.Size(), 1u);
    EXPECT_STREQ(warn.items[0].key.AsCStr(), "sample.width");
    EXPECT_FLOAT_EQ(f.block.Snapshot().width, 8.0f);
}

TEST(ToonParams, InRangePackProducesNoWarning)
{
    Fixture f;
    ASSERT_TRUE(f.ok);
    ParamWarnings warn;
    ParamError err;
    ASSERT_TRUE(f.block.ApplyPack(f.Pack("\"sample.width\":3.0"), warn, err));
    EXPECT_EQ(warn.items.Size(), 0u);
}

TEST(ToonParams, PackHasTheDocumentedFixedLayout)
{
    Fixture f;
    ASSERT_TRUE(f.ok);
    ParamWarnings warn;
    ParamError err;
    ASSERT_TRUE(f.block.ApplyPack(f.Pack("\"sample.strength\":0.25,\"sample.width\":3.5,\"sample.threshold\":0.75,"
                                         "\"sample.enabled\":false,\"sample.steps\":6,\"sample.mode\":\"WARP\""), warn, err))
        << err.reason.AsCStr();
    const auto p = f.block.Pack();
    ASSERT_EQ(p.size(), 8u);
    EXPECT_FLOAT_EQ(p[0], 0.25f);
    EXPECT_FLOAT_EQ(p[1], 3.5f);
    EXPECT_FLOAT_EQ(p[2], 0.75f);
    EXPECT_FLOAT_EQ(p[3], 0.0f);   // enabled false
    EXPECT_FLOAT_EQ(p[4], 6.0f);
    EXPECT_FLOAT_EQ(p[5], 2.0f);   // WARP ordinal
    EXPECT_FLOAT_EQ(p[6], 0.0f);
    EXPECT_FLOAT_EQ(p[7], 0.0f);
}

TEST(ToonParams, DefaultPackHasBoolAsOne)
{
    Fixture f;
    ASSERT_TRUE(f.ok);
    const auto p = f.block.Pack();
    EXPECT_FLOAT_EQ(p[3], 1.0f);
    EXPECT_FLOAT_EQ(p[4], 4.0f);
    EXPECT_FLOAT_EQ(p[5], 1.0f);   // SOFT ordinal
}

TEST(ToonParams, ReferenceDecoderMirrorsPackLayout)
{
    Fixture f;
    ASSERT_TRUE(f.ok);
    f.block.Attributes().SetBaseValue(StringCRC("sample.steps"), 7.0f);
    f.block.Attributes().SetBaseValue(StringCRC("sample.enabled"), 0.0f);
    const auto p = f.block.Pack();
    EXPECT_FLOAT_EQ(ToonSlotFloat(p.data(), 0, 1), 2.0f);
    EXPECT_FALSE(ToonParamBool(ToonSlotFloat(p.data(), 0, 3)));
    EXPECT_EQ(ToonParamInt(ToonSlotFloat(p.data(), 1, 0)), 7);
    EXPECT_EQ(ToonParamInt(ToonSlotFloat(p.data(), 1, 1)), static_cast<int>(SampleMode::Soft));
    EXPECT_TRUE(ToonParamBool(1.0f));
    EXPECT_EQ(ToonParamInt(2.6f), 3);
}

TEST(ToonParams, LiveTweakThroughAttributeSetChangesNextPack)
{
    Fixture f;
    ASSERT_TRUE(f.ok);
    const auto before = f.block.Pack();
    EXPECT_FLOAT_EQ(before[0], 0.5f);

    f.block.Attributes().SetBaseValue(StringCRC("sample.strength"), 0.9f);   // as the Inspector would
    const auto after = f.block.Pack();
    EXPECT_FLOAT_EQ(after[0], 0.9f);
    EXPECT_FLOAT_EQ(after[1], before[1]);   // other fields untouched

    f.block.Attributes().SetBaseValue(StringCRC("sample.enabled"), 0.0f);
    EXPECT_FLOAT_EQ(f.block.Pack()[3], 0.0f);
}

TEST(ToonParams, LiveTweakOutOfRangeIsClampedToSchemaRange)
{
    Fixture f;
    ASSERT_TRUE(f.ok);
    f.block.Attributes().SetBaseValue(StringCRC("sample.strength"), 5.0f);
    EXPECT_FLOAT_EQ(f.block.Pack()[0], 1.0f);
}

TEST(ToonParams, ParameterFileSetsTheSameFieldsAtLoad)
{
    Fixture f;
    ASSERT_TRUE(f.ok);
    ParamWarnings warn;
    ParamError err;
    ASSERT_TRUE(f.block.ApplyPack(f.Pack("\"sample.threshold\":0.6,\"sample.steps\":2"), warn, err));
    EXPECT_EQ(warn.items.Size(), 0u);
    const auto p = f.block.Pack();
    EXPECT_FLOAT_EQ(p[2], 0.6f);
    EXPECT_FLOAT_EQ(p[4], 2.0f);
    // The same attribute set is still live afterwards.
    f.block.Attributes().SetBaseValue(StringCRC("sample.threshold"), 0.1f);
    EXPECT_FLOAT_EQ(f.block.Pack()[2], 0.1f);
}

TEST(ToonParams, SnapshotFillsPlainStructMembers)
{
    Fixture f;
    ASSERT_TRUE(f.ok);
    f.block.Attributes().SetBaseValue(StringCRC("sample.mode"), 0.0f);
    f.block.Attributes().SetBaseValue(StringCRC("sample.steps"), 8.0f);
    const SampleParams& s = f.block.Snapshot();
    EXPECT_EQ(s.mode, SampleMode::Flat);
    EXPECT_EQ(s.steps, 8);
}

TEST(ToonParams, SlotWriterIgnoresOutOfRangeSlots)
{
    float data[4] = { 1, 2, 3, 4 };
    SlotWriter w(data, 1);
    w.Float(1, 0, 9.0f);
    w.Float(0, 4, 9.0f);
    EXPECT_FLOAT_EQ(data[0], 1.0f);
    EXPECT_FLOAT_EQ(data[3], 4.0f);
    w.Bool(0, 3, true);
    EXPECT_FLOAT_EQ(data[3], 1.0f);
}
