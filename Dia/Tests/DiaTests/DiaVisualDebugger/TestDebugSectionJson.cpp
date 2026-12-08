////////////////////////////////////////////////////////////////////////////////
// Filename: TestDebugSectionJson.cpp
// Description: Unit tests for the section / descriptor JSON export (AC 8).
// Feature spec: docs/specs/applications/dia/systems/diadebugdomain/debug-section-registry.md
////////////////////////////////////////////////////////////////////////////////

#include <gtest/gtest.h>

#ifdef DIA_DEBUG

#include <DiaVisualDebugger/Domain/DebugSectionJson.h>
#include <DiaVisualDebugger/Domain/DebugSectionRegistry.h>
#include <DiaCore/CRC/StringCRC.h>
#include <DiaCore/Json/external/json/json.h>

#include <algorithm>
#include <set>
#include <sstream>
#include <utility>
#include <string>
#include <vector>

namespace
{
    using Dia::Core::StringCRC;
    using Dia::VisualDebugger::ContributionKind;
    using Dia::VisualDebugger::DebugSectionRegistry;
    using Dia::VisualDebugger::IToolRefResolver;
    using Dia::VisualDebugger::ISection;
    using Dia::VisualDebugger::SectionContribution;
    using Dia::VisualDebugger::ToolDescriptor;
    using Dia::VisualDebugger::ToolRefKind;
    using Dia::VisualDebugger::WriteDescriptorsJSON;
    using Dia::VisualDebugger::WriteSectionRegistryJSON;
    using Dia::VisualDebugger::WriteToolDescriptorJSON;

    class StubSection : public ISection
    {
    public:
        explicit StubSection(const char* id, const char* name = nullptr) : mId(id), mName(name ? name : id) {}

        StringCRC   GetId() const override { return mId; }
        const char* GetDisplayName() const override { return mName.c_str(); }
        void GetJSONState(Json::Value& out) override { out["tick"] = 7; out["who"] = mId.AsChar(); }
        void OnCommand(StringCRC, const Json::Value&) override {}

    private:
        StringCRC   mId;
        std::string mName;
    };

    // Writes whatever Json::Value it was constructed with (possibly a non-object).
    class RawStateSection : public ISection
    {
    public:
        RawStateSection(const char* id, Json::Value state, bool write = true)
            : mId(id), mState(std::move(state)), mWrite(write) {}

        StringCRC   GetId() const override { return mId; }
        const char* GetDisplayName() const override { return mId.AsChar(); }
        void GetJSONState(Json::Value& out) override { if (mWrite) { out = mState; } }
        void OnCommand(StringCRC, const Json::Value&) override {}

    private:
        StringCRC  mId;
        Json::Value mState;
        bool       mWrite;
    };

    class StubResolver : public IToolRefResolver
    {
    public:
        StubResolver() = default;
        explicit StubResolver(std::vector<const char*> resolved) { for (const char* r : resolved) mResolved.insert(StringCRC(r).Value()); }

        bool IsResolved(ToolRefKind, StringCRC id) const override
        {
            ++mCalls;
            return mResolved.count(id.Value()) > 0;
        }

        mutable int mCalls = 0;

    private:
        std::set<unsigned int> mResolved;
    };

    SectionContribution Make(const char* owner, ContributionKind kind, const char* id, const char* label = "")
    {
        SectionContribution c;
        c.owner = StringCRC(owner);
        c.kind  = kind;
        c.id    = StringCRC(id);
        c.label = label;
        return c;
    }

    ToolDescriptor FullDescriptor(const char* system)
    {
        ToolDescriptor d;
        d.system   = StringCRC(system);
        d.layers   = { { StringCRC("temp"), "Temperature" }, { StringCRC("wind"), "Wind" } };
        d.params   = { { StringCRC("p.rain"), "Rain rate" } };
        d.commands = { { StringCRC("weather.step"), "Step" } };
        d.metrics  = { { StringCRC("m.clouds"), "Clouds" } };
        d.overlays = { { StringCRC("ov.front"), "Fronts" } };
        d.cellRows = { { StringCRC("row.humid"), "Humidity" } };
        return d;
    }

    StubResolver AllResolver()
    {
        return StubResolver({ "temp", "wind", "p.rain", "weather.step", "m.clouds" });
    }

    unsigned int U(const char* s) { return StringCRC(s).Value(); }

    std::vector<std::string> Members(const Json::Value& v)
    {
        std::vector<std::string> m = v.getMemberNames();
        std::sort(m.begin(), m.end());
        return m;
    }

    void Build(DebugSectionRegistry& reg, StubSection& a, StubSection& b)
    {
        reg.Register(a);
        reg.Register(b);
        reg.Contribute(StringCRC("alpha"), Make("weather", ContributionKind::kOverlay, "ov.front", "Fronts"));
        reg.Contribute(StringCRC("alpha"), Make("ecology", ContributionKind::kCellRow, "row.fauna", "Fauna"));
        reg.RegisterDescriptor(FullDescriptor("weather"));
        reg.RegisterDescriptor(FullDescriptor("ecology"));
    }
}

TEST(DebugSectionJson, EmptyRegistry_KeysPresentWithEmptyArrays)
{
    DebugSectionRegistry reg;
    StubResolver res;

    Json::Value sections;
    WriteSectionRegistryJSON(reg, sections);
    ASSERT_TRUE(sections.isMember("sections"));
    EXPECT_TRUE(sections["sections"].isArray());
    EXPECT_EQ(sections["sections"].size(), 0u);

    Json::Value descs;
    WriteDescriptorsJSON(reg, res, descs);
    ASSERT_TRUE(descs.isMember("descriptors"));
    EXPECT_TRUE(descs["descriptors"].isArray());
    EXPECT_EQ(descs["descriptors"].size(), 0u);
}

TEST(DebugSectionJson, Sections_RegistrationOrderAndFields)
{
    DebugSectionRegistry reg;
    StubSection b("beta", "Beta Panel"), a("alpha", "Alpha Panel");
    reg.Register(b);
    reg.Register(a);

    Json::Value out;
    WriteSectionRegistryJSON(reg, out);
    const Json::Value& s = out["sections"];
    ASSERT_EQ(s.size(), 2u);
    EXPECT_EQ(s[0]["id"].asUInt(), U("beta"));
    EXPECT_EQ(s[0]["name"].asString(), "Beta Panel");
    EXPECT_EQ(s[1]["id"].asUInt(), U("alpha"));
    EXPECT_EQ(s[1]["name"].asString(), "Alpha Panel");
    EXPECT_TRUE(s[0]["contributions"].isArray());
    EXPECT_EQ(s[0]["contributions"].size(), 0u);
}

TEST(DebugSectionJson, Section_StateIsEmbedded)
{
    DebugSectionRegistry reg;
    StubSection a("alpha");
    reg.Register(a);

    Json::Value out;
    WriteSectionRegistryJSON(reg, out);
    const Json::Value& state = out["sections"][0]["state"];
    EXPECT_EQ(state["tick"].asInt(), 7);
    EXPECT_EQ(state["who"].asString(), "alpha");
}

TEST(DebugSectionJson, Contributions_ListedWithKindStrings)
{
    DebugSectionRegistry reg;
    StubSection a("alpha"), b("beta");
    Build(reg, a, b);

    Json::Value out;
    WriteSectionRegistryJSON(reg, out);
    const Json::Value& c = out["sections"][0]["contributions"];
    ASSERT_EQ(c.size(), 2u);
    EXPECT_EQ(c[0]["owner"].asUInt(), U("weather"));
    EXPECT_EQ(c[0]["kind"].asString(), "overlay");
    EXPECT_EQ(c[0]["id"].asUInt(), U("ov.front"));
    EXPECT_EQ(c[0]["label"].asString(), "Fronts");
    EXPECT_EQ(c[1]["owner"].asUInt(), U("ecology"));
    EXPECT_EQ(c[1]["kind"].asString(), "cellRow");
    EXPECT_EQ(out["sections"][1]["contributions"].size(), 0u);
}

TEST(DebugSectionJson, Descriptor_AllSixArraysAndSystem)
{
    StubResolver res = AllResolver();
    Json::Value out;
    WriteToolDescriptorJSON(FullDescriptor("weather"), res, out);

    EXPECT_EQ(out["system"].asUInt(), U("weather"));
    EXPECT_EQ(out["systemName"].asString(), "weather");
    ASSERT_EQ(out["layers"].size(), 2u);
    EXPECT_EQ(out["layers"][0]["id"].asUInt(), U("temp"));
    EXPECT_EQ(out["layers"][0]["label"].asString(), "Temperature");
    EXPECT_EQ(out["layers"][1]["label"].asString(), "Wind");
    ASSERT_EQ(out["params"].size(), 1u);
    EXPECT_EQ(out["params"][0]["label"].asString(), "Rain rate");
    ASSERT_EQ(out["commands"].size(), 1u);
    EXPECT_EQ(out["commands"][0]["id"].asUInt(), U("weather.step"));
    ASSERT_EQ(out["metrics"].size(), 1u);
    EXPECT_EQ(out["metrics"][0]["label"].asString(), "Clouds");
    ASSERT_EQ(out["overlays"].size(), 1u);
    EXPECT_EQ(out["overlays"][0]["id"].asUInt(), U("ov.front"));
    ASSERT_EQ(out["cellRows"].size(), 1u);
    EXPECT_EQ(out["cellRows"][0]["label"].asString(), "Humidity");
}

TEST(DebugSectionJson, AllResolved_UnresolvedIsEmptyArray)
{
    StubResolver res = AllResolver();
    Json::Value out;
    WriteToolDescriptorJSON(FullDescriptor("weather"), res, out);
    ASSERT_TRUE(out.isMember("unresolved"));
    EXPECT_TRUE(out["unresolved"].isArray());
    EXPECT_EQ(out["unresolved"].size(), 0u);
}

TEST(DebugSectionJson, DeadReferences_ListedUnresolvedAndAbsentFromResolved)
{
    // temp, p.rain and m.clouds resolve; wind and weather.step are dead.
    StubResolver res({ "temp", "p.rain", "m.clouds" });
    Json::Value out;
    WriteToolDescriptorJSON(FullDescriptor("weather"), res, out);

    ASSERT_EQ(out["layers"].size(), 1u);
    EXPECT_EQ(out["layers"][0]["id"].asUInt(), U("temp"));
    EXPECT_EQ(out["params"].size(), 1u);
    EXPECT_EQ(out["commands"].size(), 0u);
    EXPECT_EQ(out["metrics"].size(), 1u);

    const Json::Value& u = out["unresolved"];
    ASSERT_EQ(u.size(), 2u);
    EXPECT_EQ(u[0]["kind"].asString(), "layer");
    EXPECT_EQ(u[0]["id"].asUInt(), U("wind"));
    EXPECT_EQ(u[0]["label"].asString(), "Wind");
    EXPECT_EQ(u[1]["kind"].asString(), "command");
    EXPECT_EQ(u[1]["id"].asUInt(), U("weather.step"));
}

TEST(DebugSectionJson, Unresolved_KindStringsForAllFourKinds)
{
    StubResolver res;
    Json::Value out;
    WriteToolDescriptorJSON(FullDescriptor("weather"), res, out);

    const Json::Value& u = out["unresolved"];
    ASSERT_EQ(u.size(), 5u);
    // Input order: layers (2), params, commands, metrics.
    EXPECT_EQ(u[0]["kind"].asString(), "layer");
    EXPECT_EQ(u[1]["kind"].asString(), "layer");
    EXPECT_EQ(u[1]["id"].asUInt(), U("wind"));
    EXPECT_EQ(u[2]["kind"].asString(), "param");
    EXPECT_EQ(u[3]["kind"].asString(), "command");
    EXPECT_EQ(u[4]["kind"].asString(), "metric");
}

TEST(DebugSectionJson, ResolvedOrder_FollowsInput)
{
    ToolDescriptor d;
    d.system = StringCRC("s");
    d.layers = { { StringCRC("c"), "C" }, { StringCRC("a"), "A" }, { StringCRC("b"), "B" } };
    StubResolver res({ "a", "b", "c" });
    Json::Value out;
    WriteToolDescriptorJSON(d, res, out);
    ASSERT_EQ(out["layers"].size(), 3u);
    EXPECT_EQ(out["layers"][0]["label"].asString(), "C");
    EXPECT_EQ(out["layers"][1]["label"].asString(), "A");
    EXPECT_EQ(out["layers"][2]["label"].asString(), "B");
}

TEST(DebugSectionJson, OverlaysAndCellRows_EmittedWithResolverResolvingNothing)
{
    StubResolver res;
    Json::Value out;
    WriteToolDescriptorJSON(FullDescriptor("weather"), res, out);
    EXPECT_EQ(out["overlays"].size(), 1u);
    EXPECT_EQ(out["cellRows"].size(), 1u);
    // Own registrations are never passed to the resolver (4 refs + ... = layers 2, params 1, commands 1, metrics 1).
    EXPECT_EQ(res.mCalls, 5);
}

TEST(DebugSectionJson, EmptyDescriptor_AllArraysPresentAndEmpty)
{
    ToolDescriptor d;
    d.system = StringCRC("empty");
    StubResolver res;
    Json::Value out;
    WriteToolDescriptorJSON(d, res, out);
    for (const char* key : { "layers", "params", "commands", "metrics", "overlays", "cellRows", "unresolved" })
    {
        ASSERT_TRUE(out.isMember(key)) << key;
        EXPECT_TRUE(out[key].isArray()) << key;
        EXPECT_EQ(out[key].size(), 0u) << key;
    }
}

TEST(DebugSectionJson, SectionCarriesStringKey)
{
    DebugSectionRegistry reg;
    StubSection a("alpha"), b("beta");
    Build(reg, a, b);

    Json::Value sections;
    WriteSectionRegistryJSON(reg, sections);
    EXPECT_EQ(sections["sections"][0]["key"].asString(), "alpha");
    EXPECT_EQ(sections["sections"][1]["key"].asString(), "beta");
}

TEST(DebugSectionJson, NoUnexpectedKeys)
{
    DebugSectionRegistry reg;
    StubSection a("alpha"), b("beta");
    Build(reg, a, b);
    StubResolver res = AllResolver();

    Json::Value sections;
    WriteSectionRegistryJSON(reg, sections);
    EXPECT_EQ(Members(sections), (std::vector<std::string>{ "sections" }));
    EXPECT_EQ(Members(sections["sections"][0]), (std::vector<std::string>{ "contributions", "id", "key", "name", "state" }));
    EXPECT_EQ(Members(sections["sections"][0]["contributions"][0]), (std::vector<std::string>{ "id", "kind", "label", "owner" }));

    Json::Value descs;
    WriteDescriptorsJSON(reg, res, descs);
    EXPECT_EQ(Members(descs), (std::vector<std::string>{ "descriptors" }));
    EXPECT_EQ(Members(descs["descriptors"][0]),
        (std::vector<std::string>{ "cellRows", "commands", "layers", "metrics", "overlays", "params", "system", "systemName", "unresolved" }));
    EXPECT_EQ(Members(descs["descriptors"][0]["layers"][0]), (std::vector<std::string>{ "id", "label" }));

    StubResolver none;
    Json::Value one;
    WriteToolDescriptorJSON(FullDescriptor("weather"), none, one);
    EXPECT_EQ(Members(one["unresolved"][0]), (std::vector<std::string>{ "id", "kind", "label" }));
}

TEST(DebugSectionJson, Descriptors_RegistrationOrder)
{
    DebugSectionRegistry reg;
    ToolDescriptor c; c.system = StringCRC("c");
    ToolDescriptor a; a.system = StringCRC("a");
    ToolDescriptor b; b.system = StringCRC("b");
    reg.RegisterDescriptor(c);
    reg.RegisterDescriptor(a);
    reg.RegisterDescriptor(b);

    StubResolver res;
    Json::Value out;
    WriteDescriptorsJSON(reg, res, out);
    const Json::Value& d = out["descriptors"];
    ASSERT_EQ(d.size(), 3u);
    EXPECT_EQ(d[0]["systemName"].asString(), "c");
    EXPECT_EQ(d[1]["systemName"].asString(), "a");
    EXPECT_EQ(d[2]["systemName"].asString(), "b");
}

TEST(DebugSectionJson, Deterministic_TwoIndependentRegistriesAndRepeatedCalls)
{
    StubSection a1("alpha"), b1("beta"), a2("alpha"), b2("beta");
    DebugSectionRegistry r1, r2;
    Build(r1, a1, b1);
    Build(r2, a2, b2);
    StubResolver res({ "temp", "p.rain" });

    Json::Value s1, s2, s1b, d1, d2, d1b;
    WriteSectionRegistryJSON(r1, s1);
    WriteSectionRegistryJSON(r2, s2);
    WriteSectionRegistryJSON(r1, s1b);
    WriteDescriptorsJSON(r1, res, d1);
    WriteDescriptorsJSON(r2, res, d2);
    WriteDescriptorsJSON(r1, res, d1b);

    EXPECT_EQ(s1.toStyledString(), s2.toStyledString());
    EXPECT_EQ(s1.toStyledString(), s1b.toStyledString());
    EXPECT_EQ(d1.toStyledString(), d2.toStyledString());
    EXPECT_EQ(d1.toStyledString(), d1b.toStyledString());
    EXPECT_FALSE(d1.toStyledString().empty());
}

// ---- Exhaustive pass: edge cases ----

TEST(DebugSectionJson, NonObjectState_ArrayStringNullNumber_DoNotCrash)
{
    DebugSectionRegistry reg;
    Json::Value arr(Json::arrayValue); arr.append(1); arr.append("two");
    RawStateSection sArr("s_arr", arr);
    RawStateSection sStr("s_str", Json::Value("hello"));
    RawStateSection sNum("s_num", Json::Value(42));
    RawStateSection sNull("s_null", Json::Value(Json::nullValue));
    RawStateSection sNone("s_none", Json::Value(), false);
    reg.Register(sArr); reg.Register(sStr); reg.Register(sNum); reg.Register(sNull); reg.Register(sNone);

    Json::Value out;
    WriteSectionRegistryJSON(reg, out);
    const Json::Value& s = out["sections"];
    ASSERT_EQ(s.size(), 5u);
    EXPECT_TRUE(s[0]["state"].isArray());
    EXPECT_EQ(s[0]["state"].size(), 2u);
    EXPECT_EQ(s[1]["state"].asString(), "hello");
    EXPECT_EQ(s[2]["state"].asInt(), 42);
    EXPECT_TRUE(s[3]["state"].isNull());
    EXPECT_TRUE(s[4]["state"].isNull());
    // Every section still has its other keys.
    for (Json::ArrayIndex i = 0; i < s.size(); ++i)
    {
        EXPECT_TRUE(s[i].isMember("id"));
        EXPECT_TRUE(s[i].isMember("name"));
        EXPECT_TRUE(s[i]["contributions"].isArray());
    }
}

TEST(DebugSectionJson, SectionNames_QuotesUnicodeEmpty_SurviveRoundTrip)
{
    const std::string quoted  = "He said \"hi\" \\ and \t tab";
    const std::string unicode = "caf\xC3\xA9 \xE2\x9C\x93";
    DebugSectionRegistry reg;
    StubSection q("q", quoted.c_str());
    StubSection u("u", unicode.c_str());
    StubSection e("e", "");
    reg.Register(q); reg.Register(u); reg.Register(e);

    Json::Value out;
    WriteSectionRegistryJSON(reg, out);

    Json::StreamWriterBuilder wb;
    wb["indentation"] = "";
    const std::string text = Json::writeString(wb, out);

    Json::Value parsed;
    Json::CharReaderBuilder rb;
    std::string errs;
    std::istringstream in(text);
    ASSERT_TRUE(Json::parseFromStream(rb, in, &parsed, &errs)) << errs;

    const Json::Value& s = parsed["sections"];
    ASSERT_EQ(s.size(), 3u);
    EXPECT_EQ(s[0]["name"].asString(), quoted);
    EXPECT_EQ(s[1]["name"].asString(), unicode);
    EXPECT_EQ(s[2]["name"].asString(), "");
}

TEST(DebugSectionJson, ContributionAndDescriptorLabels_QuotesAndEmpty_SurviveRoundTrip)
{
    DebugSectionRegistry reg;
    StubSection a("alpha");
    reg.Register(a);
    reg.Contribute(StringCRC("alpha"), Make("w", ContributionKind::kOverlay, "o1", "say \"x\""));
    reg.Contribute(StringCRC("alpha"), Make("w", ContributionKind::kCellRow, "o2", ""));
    ToolDescriptor d;
    d.system = StringCRC("sys");
    d.layers = { { StringCRC("l"), "L \"q\"" }, { StringCRC("l2"), "" } };
    reg.RegisterDescriptor(d);

    StubResolver res({ "l", "l2" });
    Json::Value sec, desc;
    WriteSectionRegistryJSON(reg, sec);
    WriteDescriptorsJSON(reg, res, desc);

    Json::StreamWriterBuilder wb;
    Json::CharReaderBuilder rb;
    for (const Json::Value* v : { &sec, &desc })
    {
        Json::Value parsed;
        std::string errs;
        std::istringstream in(Json::writeString(wb, *v));
        ASSERT_TRUE(Json::parseFromStream(rb, in, &parsed, &errs)) << errs;
        EXPECT_EQ(parsed.toStyledString(), v->toStyledString());
    }
    EXPECT_EQ(sec["sections"][0]["contributions"][0]["label"].asString(), "say \"x\"");
    EXPECT_EQ(sec["sections"][0]["contributions"][1]["label"].asString(), "");
    EXPECT_EQ(desc["descriptors"][0]["layers"][1]["label"].asString(), "");
}

TEST(DebugSectionJson, ExportReflectsRemovedContributionsAndSections)
{
    DebugSectionRegistry reg;
    StubSection a("alpha"), b("beta");
    Build(reg, a, b);
    reg.RemoveContributions(StringCRC("weather"));
    reg.Unregister(StringCRC("beta"));
    reg.UnregisterDescriptor(StringCRC("ecology"));

    StubResolver res = AllResolver();
    Json::Value sec, desc;
    WriteSectionRegistryJSON(reg, sec);
    WriteDescriptorsJSON(reg, res, desc);

    ASSERT_EQ(sec["sections"].size(), 1u);
    // weather's contributions removed explicitly; ecology's removed with its descriptor.
    EXPECT_EQ(sec["sections"][0]["contributions"].size(), 0u);
    ASSERT_EQ(desc["descriptors"].size(), 1u);
    EXPECT_EQ(desc["descriptors"][0]["systemName"].asString(), "weather");
}

TEST(DebugSectionJson, WriteIntoPreFilledOutput_IsReplaced)
{
    DebugSectionRegistry reg;
    StubSection a("alpha");
    reg.Register(a);
    Json::Value out;
    out["stale"] = 1;
    WriteSectionRegistryJSON(reg, out);
    EXPECT_FALSE(out.isMember("stale"));
    EXPECT_EQ(out["sections"].size(), 1u);
}

#endif // DIA_DEBUG
