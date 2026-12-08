// WeatherTestbed card wiring (plan row 33, ACs 23-24): the card declares uses = world, clock, health, viewer, and the
// `world` section's detail rows are fed from the stage's bundle status plus the baseline note.
#include "Modules/WorldGen/WorldGenerationModule.h"
#include <gtest/gtest.h>

#ifdef DIA_DEBUG

#include <DiaVisualDebugger/Domain/DebugSectionRegistry.h>
#include "Modules/DebugSections/WorldSection.h"
#include "Modules/WeatherTestbed/WeatherTestbedCard.h"
#include "Modules/WeatherTestbed/WeatherTestbedModule.h"
#include <Shared/Weather/WeatherTestbed/Testing/FakeBundleLoader.h>

using Dia::Core::StringCRC;

namespace {

class StubSection : public Dia::VisualDebugger::ISection
{
public:
    explicit StubSection(const char* id) : mId(id) {}
    StringCRC GetId() const override { return StringCRC(mId); }
    const char* GetDisplayName() const override { return mId; }
    void GetJSONState(Json::Value&) override {}
    void OnCommand(StringCRC, const Json::Value&) override {}
private:
    const char* mId;
};

class ModuleProbe : public CoW::WeatherTestbedModule
{
public:
    explicit ModuleProbe(const StringCRC& id) : WeatherTestbedModule(id) {}
    void CallUpdate()
    {
        Dia::SimTime::SimTimeContext ctx{ Dia::Core::TimeAbsolute::Zero(), Dia::Core::TimeRelative::Zero(), 0, 1.0f, false };
        DoUpdate(ctx);
    }
};

} // namespace

TEST(WeatherTestbedCard, DeclaresTheFourSharedSections)
{
    const Dia::VisualDebugger::CardDescriptor d = CoW::WeatherTestbedCard::MakeDescriptor();
    EXPECT_EQ(d.cardId, StringCRC(CoW::WeatherTestbedCard::kCardId));
    ASSERT_EQ(d.uses.size(), 4u);
    EXPECT_EQ(d.uses[0], StringCRC("world"));
    EXPECT_EQ(d.uses[1], StringCRC("clock"));
    EXPECT_EQ(d.uses[2], StringCRC("health"));
    EXPECT_EQ(d.uses[3], StringCRC("viewer"));
}

TEST(WeatherTestbedCard, ResolvesAllFourWhenRegistered)
{
    Dia::VisualDebugger::DebugSectionRegistry reg;
    StubSection w("world"), c("clock"), h("health"), v("viewer");
    reg.Register(w); reg.Register(c); reg.Register(h); reg.Register(v);
    const Dia::VisualDebugger::ResolvedCard r = CoW::WeatherTestbedCard::Resolve(reg);
    EXPECT_EQ(r.sections.size(), 4u);
    EXPECT_TRUE(r.missing.empty());
}

TEST(WeatherTestbedCard, ReportsMissingSections)
{
    Dia::VisualDebugger::DebugSectionRegistry reg;
    StubSection w("world"), c("clock");
    reg.Register(w); reg.Register(c);
    const Dia::VisualDebugger::ResolvedCard r = CoW::WeatherTestbedCard::Resolve(reg);
    EXPECT_EQ(r.sections.size(), 2u);
    ASSERT_EQ(r.missing.size(), 2u);
    EXPECT_EQ(r.missing[0], StringCRC("health"));
    EXPECT_EQ(r.missing[1], StringCRC("viewer"));
}

TEST(WeatherTestbedCard, WorldAugmentFeedsBundleRowsAndBaselineNote)
{
    ModuleProbe mod{ StringCRC("CardTestbed") };
    CoW::Testing::FakeBundleLoader loader;
    CoW::WeatherTestbedBundleStatus b;
    b.bundleId = "coast_range"; b.size = "Small"; b.terrainHash = 0xABCDEFull; b.revision = 4;
    loader.AddBundle(b);
    mod.SetBundleLoader(&loader);
    mod.SetWeatherReadyProbe([](uint32_t) { return true; });
    ASSERT_TRUE(mod.LoadBundle("coast_range"));
    mod.CallUpdate();
    mod.CallUpdate();
    ASSERT_EQ(mod.GetBundleState(), CoW::WeatherTestbedBundleState::kReady);

    CoW::DebugSections::WorldData d;
    CoW::WeatherTestbedCard::MakeWorldAugment(mod)(d);
    EXPECT_EQ(d.bundleId, "coast_range");
    EXPECT_EQ(d.size, "Small");
    EXPECT_EQ(d.hash, "0000000000abcdef");
    EXPECT_EQ(d.worldRevision, 4u);
    EXPECT_EQ(d.baselineNote, "table baseline (no ecology), expected");
}

TEST(WeatherTestbedCard, WorldAugmentBeforeAnyBundleKeepsOwnerRowsButSetsNote)
{
    ModuleProbe mod{ StringCRC("CardTestbedEmpty") };
    CoW::DebugSections::WorldData d;
    d.bundleId = "fromOwner";
    CoW::WeatherTestbedCard::MakeWorldAugment(mod)(d);
    EXPECT_EQ(d.bundleId, "fromOwner");
    EXPECT_EQ(d.baselineNote, "table baseline (no ecology), expected");
}

TEST(WeatherTestbedCard, WorldSectionDetailCarriesBaselineNote)
{
    CoW::DebugSections::WorldSection s([] {
        CoW::DebugSections::WorldData d; d.baselineNote = "note"; return d; });
    Json::Value out;
    s.GetJSONState(out);
    EXPECT_EQ(out["detail"]["baseline_note"].asString(), "note");
}

TEST(WeatherTestbedCard, DescriptionFitsEightyCharacters)
{
    EXPECT_LE(std::string(CoW::WeatherTestbedCard::kDescription).size(), 80u);
}

#endif // DIA_DEBUG
