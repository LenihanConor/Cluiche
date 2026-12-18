// A4 Living Weather row 6: StormGenesis::AddForStep, the host-facing step that turns Evaluate's picks into book entries, and
// the rules the hosts rely on: source "weather", no re-fire for a step day already in the book, rejected adds counted not fatal,
// the seed fallback. Spec: docs/specs/applications/cow/systems/draoihexworldweather/living-weather.md (section 2, AC 5, 6, 12)
#include <gtest/gtest.h>

#include <DraoiHexWorldWeather/StormGenesis.h>
#include <DraoiHexWorldWeather/Testing/InfluenceTestHelpers.h>
#include <DraoiHexWorldWeather/Testing/WeatherTestFixtures.h>
#include <DraoiHexWorldWeather/WeatherInfluence.h>
#include <DraoiHexWorldWeather/WeatherSimulation.h>

namespace
{
    using namespace Draoi::HexWorld;
    using namespace Draoi::HexWorld::Weather;
    namespace WT = Draoi::HexWorld::Weather::Testing;
    using Dia::Core::Containers::DynamicArray;

    constexpr uint32_t kW = 40;
    constexpr uint32_t kH = 30;

    struct Host
    {
        WeatherTerrain    terrain;
        WeatherFields     fields;
        WeatherParameters params;
        InfluenceKindCatalogue catalogue;
        InfluenceBook     book;

        Host()
        {
            WT::HexTerrainOptions o;
            o.waterColumns = kW - 4;
            terrain = WT::MakeHexTerrain(kW, kH, o);
            fields.Resize(kW * kH);
            for (uint32_t i = 0; i < kW * kH; ++i) { fields.temperature[i] = 0.5f; fields.moisture[i] = 0.8f; }
            params = WT::MakeTestParams();
            params.stormGenesisEnabled = true;
            params.stormRateCalm = 1.5f;
            params.stormRateStormy = 1.5f;
            params.stormPeakDay = 273;
            params.stormMaxActive = 6;
            params.stormMinSpacing = 6;
            params.stormEdgeMargin = 4;
            params.stormMinTemperature = 0.35f;
            params.stormMinMoisture = 0.6f;
            params.stormStrength = 1.0f;
            params.stormRadius = 4;
            params.stormHemisphereMode = StormHemisphereMode::Flat;
            params.stormEquatorLatitude = 0.5f;
            terrain.worldSeed = 12345u;
            EXPECT_TRUE(WT::BuildFixtureCatalogue(catalogue));
        }

        StormGenesis::StepResult Step(uint64_t stepDay, uint32_t addedDay)
        {
            return StormGenesis::AddForStep(book, catalogue, fields, terrain, params, stepDay, addedDay, true);
        }

        DynamicArray<InfluenceInfo> List() const
        {
            DynamicArray<InfluenceInfo> out;
            book.List(out);
            return out;
        }
    };

    // The step day lands inside the stormy window, a week a day.
    constexpr uint64_t kDay = 273;
}

TEST(WeatherGenesisStep, AddsStormsFromTheWeatherSourceToTheBook)
{
    Host h;
    const StormGenesis::StepResult r = h.Step(kDay, 273u);
    EXPECT_GT(r.added, 0u);
    EXPECT_EQ(0u, r.rejected);
    const DynamicArray<InfluenceInfo> list = h.List();
    ASSERT_EQ(r.added, list.Size());
    for (uint32_t i = 0; i < list.Size(); ++i)
    {
        EXPECT_EQ(Dia::Core::StringCRC("storm"), list[i].desc.kind);
        EXPECT_EQ(Dia::Core::StringCRC("weather"), list[i].desc.source.system);
        EXPECT_EQ(273u, list[i].addedDay);
    }
}

TEST(WeatherGenesisStep, ASecondCallForTheSameAddedDayAddsNothingMore)
{
    Host h;
    const StormGenesis::StepResult first = h.Step(kDay, 273u);
    ASSERT_GT(first.added, 0u);
    const uint32_t revision = h.book.Revision();
    const StormGenesis::StepResult again = h.Step(kDay, 273u);
    EXPECT_EQ(0u, again.added);
    EXPECT_TRUE(again.skippedAlreadyFired);
    EXPECT_EQ(first.added, h.book.Count());
    EXPECT_EQ(revision, h.book.Revision()) << "a skipped step must not touch the book";
}

TEST(WeatherGenesisStep, ADifferentAddedDayFiresAgain)
{
    Host h;
    const StormGenesis::StepResult first = h.Step(kDay, 273u);
    ASSERT_GT(first.added, 0u);
    InfluenceSnapshot latched;
    h.book.LatchInto(latched);   // the step takes them in flight
    h.book.Age(280u);            // the week's storms land and expire (lifetime 1)
    ASSERT_EQ(0u, h.book.Count());
    const StormGenesis::StepResult next = h.Step(kDay + 7u, 280u);
    EXPECT_FALSE(next.skippedAlreadyFired);
    EXPECT_GT(next.added, 0u);
}

TEST(WeatherGenesisStep, ABookRestoredFromItsSavedStateDoesNotFireAgainForTheSameDay)
{
    Host h;
    ASSERT_GT(h.Step(kDay, 273u).added, 0u);

    InfluenceBookState state;
    const DynamicArray<InfluenceInfo> list = h.List();
    state.nextId = h.book.NextId();
    state.items.Reserve(list.Size() + 1u);
    for (uint32_t i = 0; i < list.Size(); ++i)
    {
        InfluenceSavedItem item;
        item.id = list[i].id;
        item.desc = list[i].desc;
        item.addedDay = list[i].addedDay;
        item.weeksApplied = list[i].weeksApplied;
        item.inFlight = true;
        item.mode = InfluenceMode::Impulse;
        item.pressure = -0.3f;
        state.items.Add(item);
    }
    Host reloaded;
    ASSERT_TRUE(reloaded.book.Restore(state));
    const uint32_t restored = reloaded.book.Count();
    const StormGenesis::StepResult r = reloaded.Step(kDay, 273u);
    EXPECT_EQ(0u, r.added);
    EXPECT_TRUE(r.skippedAlreadyFired);
    EXPECT_EQ(restored, reloaded.book.Count());
}

TEST(WeatherGenesisStep, DebugStormsFromAnotherSourceDoNotBlockGenesis)
{
    Host h;
    InfluenceDesc debug = WT::MakeCircleDesc("storm", 5u, 2, 1.0f, 1, InfluenceFalloff::Smooth, "debug");
    ASSERT_TRUE(h.book.Add(debug, 273u, RulesFrom(h.params), h.catalogue, kW * kH, true).Ok());
    const StormGenesis::StepResult r = h.Step(kDay, 273u);
    EXPECT_FALSE(r.skippedAlreadyFired);
    EXPECT_GT(r.added, 0u);
}

TEST(WeatherGenesisStep, DisabledAddsNothing)
{
    Host h;
    h.params.stormGenesisEnabled = false;
    const StormGenesis::StepResult r = h.Step(kDay, 273u);
    EXPECT_EQ(0u, r.added);
    EXPECT_EQ(0u, h.book.Count());
}

TEST(WeatherGenesisStep, ARejectedAddIsCountedAndTheRestStillRun)
{
    Host h;
    h.params.influenceMaxRadius = 2;   // storm.radius 4 is over the book's cap: every add is rejected
    const StormGenesis::StepResult r = h.Step(kDay, 273u);
    EXPECT_EQ(0u, r.added);
    EXPECT_GT(r.rejected, 0u);
    EXPECT_EQ(InfluenceRejectReason::RadiusTooLarge, r.firstReject);
    EXPECT_EQ(0u, h.book.Count());
}

TEST(WeatherGenesisStep, SameInputsGiveTheSameBookAndDifferentSeedsDiffer)
{
    Host a, b, c;
    c.terrain.worldSeed = 99999u;
    ASSERT_GT(a.Step(kDay, 273u).added, 0u);
    b.Step(kDay, 273u);
    c.Step(kDay, 273u);
    const DynamicArray<InfluenceInfo> la = a.List(), lb = b.List(), lc = c.List();
    ASSERT_EQ(la.Size(), lb.Size());
    for (uint32_t i = 0; i < la.Size(); ++i)
    {
        EXPECT_EQ(la[i].desc.region.centre, lb[i].desc.region.centre);
    }
    bool differs = la.Size() != lc.Size();
    for (uint32_t i = 0; !differs && i < la.Size(); ++i) differs = la[i].desc.region.centre != lc[i].desc.region.centre;
    EXPECT_TRUE(differs) << "two world seeds must not give the same storms";
}

TEST(WeatherGenesisStep, SeedForUsesTheWorldSeedElseAStableTerrainHash)
{
    WT::HexTerrainOptions o;
    WeatherTerrain withSeed = WT::MakeHexTerrain(8, 6, o);
    withSeed.worldSeed = 777u;
    EXPECT_EQ(777u, StormGenesis::SeedFor(withSeed));

    WeatherTerrain none = WT::MakeHexTerrain(8, 6, o);
    none.worldSeed = 0u;
    const uint64_t h1 = StormGenesis::SeedFor(none);
    EXPECT_NE(0u, h1);
    EXPECT_EQ(h1, StormGenesis::SeedFor(none));

    WeatherTerrain other = WT::MakeHexTerrain(8, 6, o);
    other.worldSeed = 0u;
    other.elevation[3] += 0.25f;
    EXPECT_NE(h1, StormGenesis::SeedFor(other));
}

TEST(WeatherGenesisSeed, InitialisePreservesTheTerrainWorldSeed)
{
    namespace WT = Draoi::HexWorld::Weather::Testing;
    WT::HexTerrainOptions o;
    o.waterColumns = 2;
    Draoi::HexWorld::Weather::WeatherTerrain terrain = WT::MakeHexTerrain(16, 12, o);
    terrain.worldSeed = 424242u;
    Draoi::HexWorld::Weather::WeatherSimulation sim;
    ASSERT_TRUE(sim.Initialise(terrain, WT::MakeTestParams(), WT::TestRegistry()));
    EXPECT_EQ(sim.Terrain().worldSeed, 424242u);
}
