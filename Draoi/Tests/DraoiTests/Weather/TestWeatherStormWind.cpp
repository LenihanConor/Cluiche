// A4 Living Weather row 4: a storm's low pulls the wind in (pass 3 anomaly-gradient term, `wind.anomaly_pull`).
// Spec: docs/specs/applications/cow/systems/draoihexworldweather/living-weather.md (section 3, AC 8)
#include <gtest/gtest.h>

#include <DiaGeometry2D/Grid/HexTopology.h>
#include <DiaParallelExecutor/SerialExecutor.h>
#include <DraoiHexWorld/BiomeRegistry.h>
#include <DraoiHexWorldWeather/Testing/InfluenceTestHelpers.h>
#include <DraoiHexWorldWeather/Testing/WeatherTestExecutors.h>
#include <DraoiHexWorldWeather/Testing/WeatherTestFixtures.h>
#include <DraoiHexWorldWeather/WeatherInfluence.h>
#include <DraoiHexWorldWeather/WeatherPipeline.h>
#include <DraoiHexWorldWeather/WeatherSimulation.h>

#include <math.h>

namespace
{
    using namespace Draoi::HexWorld;
    using namespace Draoi::HexWorld::Weather;
    namespace WT = Draoi::HexWorld::Weather::Testing;
    using Dia::Geometry2D::kHexDirections;

    constexpr float    kPiF = 3.14159265358979323846f;
    constexpr uint32_t kW = 11;
    constexpr uint32_t kH = 11;
    constexpr uint32_t kCentre = 5 * kW + 5;   // a land cell well inside the map (the ocean strip is column 0)

    float AngleDiff(float a, float b)
    {
        float d = fabsf(a - b);
        while (d > 2.0f * kPiF) d -= 2.0f * kPiF;
        return d > kPiF ? 2.0f * kPiF - d : d;
    }

    // One simulation with a storm influence at the centre, stepped one week through the real influence path.
    struct StormRig
    {
        WeatherParameters params = WT::MakeTestParams();
        WeatherSimulation sim;
        HydrologyInputs   hydro;
        InfluenceSnapshot snapshot;
        InfluenceBook     book;
        InfluenceKindCatalogue catalogue;
        Dia::ParallelExecutor::SerialExecutor serial;

        explicit StormRig(float pull)
        {
            params.lapseRate = 0.0f;
            params.windAnomalyPull = pull;
            EXPECT_TRUE(WT::BuildFixtureCatalogue(catalogue));
            EXPECT_TRUE(sim.Initialise(WT::MakeHexTerrain(kW, kH), params, WT::TestRegistry()));
            const InfluenceResult r = book.Add(WT::MakeCircleDesc("storm", kCentre, 4, 1.0f, 1, InfluenceFalloff::Smooth),
                                               0, RulesFrom(params), catalogue, kW * kH, true);
            EXPECT_TRUE(r.Ok());
            book.LatchInto(snapshot);
            sim.Step(params, Season::Spring, 0, WT::TestRegistry(), nullptr, hydro, snapshot, serial);
        }

        // How many of the centre's six neighbours have wind pointing within 60 degrees of the centre.
        uint32_t NeighboursPointingAtTheLow() const
        {
            const Dia::Geometry2D::HexTopology topo(kW, kH);
            uint32_t n = 0;
            for (uint32_t d = 0; d < kHexDirections; ++d)
            {
                const uint32_t nb = topo.NeighbourAt(kCentre, d);
                if (nb == Dia::Geometry2D::kNoCell) continue;
                const float towardCentre = (30.0f + 60.0f * float((d + 3) % 6)) * kPiF / 180.0f;
                if (AngleDiff(sim.Fields().windDirection[nb], towardCentre) <= kPiF / 3.0f) ++n;
            }
            return n;
        }
    };

    // Pass 3 only, over a hand-set anomaly field, so the pull can be compared against the same field without the term.
    struct PassRig
    {
        WeatherParameters params = WT::MakeTestParams();
        WeatherSimulation sim;
        HydrologyInputs   hydro;
        InfluenceSnapshot influences;
        Dia::ParallelExecutor::SerialExecutor serial;
        PassContext       ctx;

        PassRig(float pull, bool withAnomaly)
        {
            params.lapseRate = 0.0f;
            params.windAnomalyPull = pull;
            EXPECT_TRUE(sim.Initialise(WT::MakeHexTerrain(kW, kH), params, WT::TestRegistry()));
            sim.Capture(params, Season::Spring, 0, WT::TestRegistry(), nullptr, hydro, influences);
            ctx.terrain = &sim.Terrain();
            ctx.tables = const_cast<GridTables*>(&sim.Tables());
            ctx.inputs = &sim.Captured();
            ctx.fields = const_cast<WeatherFields*>(&sim.GetWorkingFields());
            ctx.handoff = const_cast<WeatherHandoff*>(&sim.GetHandoff());
            ctx.totals = const_cast<WeatherGridTotals*>(&sim.GetWorkingTotals());
            ctx.profile = const_cast<WeatherStepProfile*>(&sim.GetLastProfile());
            if (withAnomaly)
            {
                WeatherFields& f = *ctx.fields;
                f.pressureAnomaly[kCentre] = -0.3f;
                const Dia::Geometry2D::HexTopology topo(kW, kH);
                for (uint32_t d = 0; d < kHexDirections; ++d) f.pressureAnomaly[topo.NeighbourAt(kCentre, d)] = -0.1f;
            }
        }
    };
}

TEST(WeatherStormWind, WithoutThePullAStormDoesNotTurnTheNeighboursIn)
{
    StormRig rig(0.0f);
    EXPECT_LT(rig.NeighboursPointingAtTheLow(), 4u) << "the control: the prevailing wind alone must not already satisfy AC 8";
}

TEST(WeatherStormWind, AFreshStormPullsAtLeastFourOfSixNeighboursWithin60Degrees)
{
    StormRig rig(20.0f);
    EXPECT_GE(rig.NeighboursPointingAtTheLow(), 4u);
}

TEST(WeatherStormWind, ZeroPullIgnoresTheAnomalyFieldBitForBit)
{
    PassRig with(0.0f, true);
    PassRig without(0.0f, false);
    RunWindPass(with.ctx, with.serial);
    RunWindPass(without.ctx, without.serial);
    EXPECT_TRUE(WT::SameFloats(with.ctx.fields->windDirection, without.ctx.fields->windDirection));
    EXPECT_TRUE(WT::SameFloats(with.ctx.fields->windSpeed, without.ctx.fields->windSpeed));
}

TEST(WeatherStormWind, ThePullChangesWindOnlyAroundTheAnomaly)
{
    PassRig pulled(20.0f, true);
    PassRig flat(20.0f, false);
    RunWindPass(pulled.ctx, pulled.serial);
    RunWindPass(flat.ctx, flat.serial);
    const Dia::Geometry2D::HexTopology topo(kW, kH);
    uint32_t changed = 0;
    for (uint32_t c = 0; c < kW * kH; ++c)
    {
        const bool same = pulled.ctx.fields->windDirection[c] == flat.ctx.fields->windDirection[c]
                       && pulled.ctx.fields->windSpeed[c] == flat.ctx.fields->windSpeed[c];
        if (!same) ++changed;
    }
    EXPECT_GT(changed, 0u);
    EXPECT_LT(changed, kW * kH);   // a localised anomaly only reaches its own ring, not the whole map
}

TEST(WeatherStormWind, SerialAndFixedRangeExecutorsAgree)
{
    PassRig a(20.0f, true);
    PassRig b(20.0f, true);
    WT::FixedRangeExecutor fixed(7);
    RunWindPass(a.ctx, a.serial);
    RunWindPass(b.ctx, fixed);
    EXPECT_TRUE(WT::SameFloats(a.ctx.fields->windDirection, b.ctx.fields->windDirection));
    EXPECT_TRUE(WT::SameFloats(a.ctx.fields->windSpeed, b.ctx.fields->windSpeed));
}
