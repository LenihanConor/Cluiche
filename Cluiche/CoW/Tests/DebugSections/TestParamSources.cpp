// CowDebugSections kParam sources: ParamSourceRegistry (resolved / dead / add / remove / replace) and the section set
// wiring (owner sources added by Start, removed by Stop; the resolver reads the registry) plus the rows that read the
// worldgen owner (world cells, health size) and the launch provider.
// Heavy owner headers first: RandomStream.h (via WorldGenerationModule.h) breaks if a windows min/max macro is already defined.
#include "World/WorldGen/WorldGenerationModule.h"
#include <gtest/gtest.h>

#ifdef DIA_DEBUG

#include <DiaAttribute/ParameterFile.h>
#include <DiaAttribute/Testing/AttributeTestHelpers.h>
#include <DiaVisualDebugger/Domain/DebugSectionRegistry.h>
#include <DraoiHexWorld/Testing/BiomeTestRegistry.h>
#include <Debug/DebugSections/CowDebugSectionSet.h>
#include <Debug/DebugSections/ParamSourceRegistry.h>
#include <World/AssetBundle/HexWorldAssetBundleModule.h>
#include <World/WorldStep/WorldStepModule.h>
#include <World/WorldGen/CoWTesting/CoWTerrainRulesTestHelpers.h>

using namespace CoW::DebugSections;
using Dia::Core::StringCRC;
using Dia::VisualDebugger::ToolRefKind;

namespace {

using namespace Dia::Attribute::Testing;

struct LoadedFile
{
    Dia::Attribute::ParameterFile file;
    explicit LoadedFile(const char* keyA, const char* keyB = nullptr)
    {
        const std::string text = keyB
            ? MakeSidecarText({ SidecarFloat(keyA, 0, 10, 5), SidecarFloat(keyB, 0, 10, 5) }, nullptr, "test.params")
            : MakeSidecarText({ SidecarFloat(keyA, 0, 10, 5) }, nullptr, "test.params");
        Dia::Attribute::ParamError err;
        EXPECT_TRUE(file.Load(text.c_str(), "test.params.json", nullptr, err));
    }
};

} // namespace

TEST(CowParamSources, EmptyRegistryResolvesNothing)
{
    ParamSourceRegistry reg;
    EXPECT_EQ(reg.Count(), 0u);
    EXPECT_FALSE(reg.Has(StringCRC("rain.base")));
}

TEST(CowParamSources, LoadedFileResolvesItsKeysAndNotOthers)
{
    LoadedFile f("rain.base", "wind.speed");
    ParamSourceRegistry reg;
    ASSERT_TRUE(reg.Add(&f.file));
    EXPECT_TRUE(reg.Has(StringCRC("rain.base")));
    EXPECT_TRUE(reg.Has(StringCRC("wind.speed")));
    EXPECT_FALSE(reg.Has(StringCRC("rain.missing")));
}

TEST(CowParamSources, UnloadedFileContributesNothing)
{
    Dia::Attribute::ParameterFile unloaded;
    ParamSourceRegistry reg;
    ASSERT_TRUE(reg.Add(&unloaded));
    EXPECT_FALSE(reg.Has(StringCRC("rain.base")));
}

TEST(CowParamSources, RemoveMakesItsKeysDeadAndOthersStayResolved)
{
    LoadedFile a("a.key"), b("b.key");
    ParamSourceRegistry reg;
    reg.Add(&a.file);
    reg.Add(&b.file);
    ASSERT_TRUE(reg.Has(StringCRC("a.key")));
    EXPECT_TRUE(reg.Remove(&a.file));
    EXPECT_FALSE(reg.Has(StringCRC("a.key")));
    EXPECT_TRUE(reg.Has(StringCRC("b.key")));
    EXPECT_EQ(reg.Count(), 1u);
}

TEST(CowParamSources, RemoveOfUnknownOwnerIsFalseAndHarmless)
{
    LoadedFile a("a.key");
    ParamSourceRegistry reg;
    reg.Add(&a.file);
    int other = 0;
    EXPECT_FALSE(reg.Remove(&other));
    EXPECT_EQ(reg.Count(), 1u);
}

TEST(CowParamSources, NullFileAndNullSourceAreIgnored)
{
    ParamSourceRegistry reg;
    EXPECT_FALSE(reg.Add(static_cast<const Dia::Attribute::ParameterFile*>(nullptr)));
    int token = 0;
    EXPECT_FALSE(reg.Add(&token, ParamSourceRegistry::Source()));
    EXPECT_EQ(reg.Count(), 0u);
}

TEST(CowParamSources, SameOwnerReplacesNotDuplicates)
{
    LoadedFile a("a.key"), b("b.key");
    ParamSourceRegistry reg;
    int token = 0;
    reg.Add(&token, [&]() { return &a.file; });
    reg.Add(&token, [&]() { return &b.file; });
    EXPECT_EQ(reg.Count(), 1u);
    EXPECT_FALSE(reg.Has(StringCRC("a.key")));
    EXPECT_TRUE(reg.Has(StringCRC("b.key")));
}

TEST(CowParamSources, AccessorIsReadAtEachQueryAndMayReturnNull)
{
    LoadedFile a("a.key");
    const Dia::Attribute::ParameterFile* current = nullptr;
    ParamSourceRegistry reg;
    int token = 0;
    reg.Add(&token, [&]() { return current; });
    EXPECT_FALSE(reg.Has(StringCRC("a.key")));   // nothing loaded yet
    current = &a.file;
    EXPECT_TRUE(reg.Has(StringCRC("a.key")));    // the owner swapped its file in
    current = nullptr;
    EXPECT_FALSE(reg.Has(StringCRC("a.key")));
}

TEST(CowParamSources, ResolverOfASetReadsTheRegistryAndIsDeadWithNoSources)
{
    LoadedFile f("rain.base");
    Dia::VisualDebugger::DebugSectionRegistry registry;
    CowDebugSectionSet set;
    set.Start(registry, nullptr, CowDebugSectionSet::Owners());
    EXPECT_FALSE(set.Resolver().IsResolved(ToolRefKind::kParam, StringCRC("rain.base")));
    ASSERT_TRUE(set.AddParamSource(&f.file));
    EXPECT_TRUE(set.Resolver().IsResolved(ToolRefKind::kParam, StringCRC("rain.base")));
    EXPECT_TRUE(set.RemoveParamSource(&f.file));
    EXPECT_FALSE(set.Resolver().IsResolved(ToolRefKind::kParam, StringCRC("rain.base")));
}

TEST(CowParamSources, ExternallyAddedSourceSurvivesStopAndRestart)
{
    LoadedFile f("rain.base");
    Dia::VisualDebugger::DebugSectionRegistry registry;
    CowDebugSectionSet set;
    set.AddParamSource(&f.file);   // before Start
    set.Start(registry, nullptr, CowDebugSectionSet::Owners());
    EXPECT_TRUE(set.Resolver().IsResolved(ToolRefKind::kParam, StringCRC("rain.base")));
    set.Stop();
    set.Start(registry, nullptr, CowDebugSectionSet::Owners());
    EXPECT_TRUE(set.Resolver().IsResolved(ToolRefKind::kParam, StringCRC("rain.base")));
}

namespace {

struct WorldGenFixture : ::testing::Test
{
    Dia::VisualDebugger::DebugSectionRegistry registry;
    CoW::WorldGenerationModule worldGen{ StringCRC("ParamWorldGen") };
    CoW::WorldStepModule worldStep{ StringCRC("ParamWorldStep") };
    CoW::HexWorldAssetBundleModule bundle{ StringCRC("ParamBundle") };

    void LoadRules()
    {
        worldGen.SetRulesSidecarText(CoW::WorldGeneration::TestSidecarText());
        worldGen.LoadRulesSidecar();
        worldGen.GetSession().SetBiomeRegistry(&::Draoi::HexWorld::Testing::ShippedBiomeRegistry());
    }
    void Generate(const char* size)
    {
        Json::Value a(Json::objectValue);
        a["size"] = size;
        worldGen.GetSession().SetSize(a);
        Dia::Maths::RandomStream rng{ 1 };
        for (int i = 0; i < 200 && (worldGen.GetSession().IsDirty() || worldGen.GetSession().IsGenerating()); ++i)
        {
            worldGen.GetSession().Tick(rng);
        }
    }
    Json::Value State(const char* id)
    {
        Dia::VisualDebugger::ISection* s = registry.Find(StringCRC(id));
        EXPECT_NE(s, nullptr);
        Json::Value out;
        if (s) { s->GetJSONState(out); }
        return out;
    }
};

} // namespace

TEST_F(WorldGenFixture, WorldGenOwnerAddsAParamSourceOnStartAndStopRemovesIt)
{
    LoadRules();
    ASSERT_NE(worldGen.GetParamFile(), nullptr);
    ASSERT_TRUE(worldGen.GetParamFile()->IsLoaded());
    const StringCRC key = worldGen.GetParamFile()->Schema().GetAttributeByIndex(0).attribute_name;

    CowDebugSectionSet set;
    CowDebugSectionSet::Owners o;
    o.worldGen = &worldGen;
    set.Start(registry, nullptr, o);
    EXPECT_EQ(set.ParamSources().Count(), 2u);   // the always-on step budget + the worldgen file
    EXPECT_TRUE(set.Resolver().IsResolved(ToolRefKind::kParam, key));
    EXPECT_FALSE(set.Resolver().IsResolved(ToolRefKind::kParam, StringCRC("no.such.param")));

    set.Stop();
    EXPECT_EQ(set.ParamSources().Count(), 0u);
}

TEST_F(WorldGenFixture, WorldGenWithoutRulesLoadedResolvesNothing)
{
    CowDebugSectionSet set;
    CowDebugSectionSet::Owners o;
    o.worldGen = &worldGen;
    set.Start(registry, nullptr, o);
    EXPECT_FALSE(set.Resolver().IsResolved(ToolRefKind::kParam, StringCRC("anything")));
}

TEST_F(WorldGenFixture, DetachDropsOwnerParamSources)
{
    CowDebugSectionSet set;
    CowDebugSectionSet::Owners o;
    o.worldGen = &worldGen;
    set.Start(registry, nullptr, o);
    ASSERT_EQ(set.ParamSources().Count(), 2u);   // the always-on step budget + the worldgen file
    set.Detach();
    EXPECT_EQ(set.ParamSources().Count(), 0u);
}

TEST_F(WorldGenFixture, WorldSectionCellsAreNullWithoutAWorldAndCountWithOne)
{
    LoadRules();
    CowDebugSectionSet set;
    CowDebugSectionSet::Owners o;
    o.worldBundle = &bundle;
    o.worldGen = &worldGen;
    set.Start(registry, nullptr, o);
    EXPECT_TRUE(State("world")["cells"].isNull());

    Generate("Small");
    ASSERT_NE(worldGen.GetCurrentWorld(), nullptr);
    const Json::Value world = State("world");
    ASSERT_TRUE(world["cells"].isInt());
    EXPECT_EQ(world["cells"].asInt(), worldGen.GetCurrentWorld()->CellCount());
    EXPECT_GT(world["cells"].asInt(), 0);
}

TEST_F(WorldGenFixture, WorldSectionCellsStayNullWithoutAWorldGenOwner)
{
    CowDebugSectionSet set;
    CowDebugSectionSet::Owners o;
    o.worldBundle = &bundle;
    set.Start(registry, nullptr, o);
    EXPECT_TRUE(State("world")["cells"].isNull());
}

TEST_F(WorldGenFixture, WorldSectionLaunchRowsComeFromTheLaunchProvider)
{
    CowDebugSectionSet set;
    CowDebugSectionSet::Owners o;
    o.worldBundle = &bundle;
    o.launch = []() { WorldLaunchInfo i; i.preset = "Archipelago"; return i; };
    set.Start(registry, nullptr, o);
    const Json::Value world = State("world");
    EXPECT_EQ(world["preset"].asString(), "Archipelago");
    EXPECT_EQ(world["scenario"].asString(), "");
    EXPECT_EQ(world["watch"].asString(), "");
    EXPECT_EQ(world["mode"].asString(), "");
}

TEST_F(WorldGenFixture, HealthSizeNamesTheGeneratedWorldAndIsEmptyBeforeOne)
{
    LoadRules();
    CowDebugSectionSet set;
    CowDebugSectionSet::Owners o;
    o.worldStep = &worldStep;
    o.worldGen = &worldGen;
    set.Start(registry, nullptr, o);
    EXPECT_EQ(State("health")["size"].asString(), "");

    Generate("Small");
    ASSERT_NE(worldGen.GetCurrentWorld(), nullptr);
    EXPECT_EQ(State("health")["size"].asString(), "Small");
    EXPECT_TRUE(State("health")["budget_ms"].isNull());   // no per-size budget exists
}

#endif // DIA_DEBUG
