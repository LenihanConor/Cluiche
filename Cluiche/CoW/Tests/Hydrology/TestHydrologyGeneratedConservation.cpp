// Hydrology water balance on freshly generated worlds (water-pipeline plan row 24; ACs 22 and 23 on real generated data).
// Spec: docs/specs/applications/cow/systems/draoihexworldhydrology/water-pipeline.md ("Water balance")
#include <gtest/gtest.h>

#include "GeneratedHydrologyWorld.h"

#include <DiaParallelExecutor/SerialExecutor.h>
#include <DraoiHexWorld/Testing/BiomeTestRegistry.h>
#include <DraoiHexWorldHydrology/HydrologySimulation.h>
#include <DraoiHexWorldHydrology/Testing/HydrologyTestParams.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace
{
using namespace Draoi::HexWorld;
using namespace Draoi::HexWorld::Hydrology;

constexpr double kTwoPi = 6.283185307179586;

// Same multi-year scripted weather as Draoi's TestHydrologyPipelineConservation LongScript (a yearly cycle, a 4-year and a
// 40-year cycle, a drought every 9th year, freezing winters, colder highland rows, signed extra / groundwater input, draws).
// Copied because that script lives in a Draoi test translation unit and Draoi tests cannot be included from CoW.
struct LongScript
{
    std::vector<float> rain, temp, snow, glacier, extra, gwi, draw;
    uint32_t width, highRows;
    LongScript(uint32_t n, uint32_t w, uint32_t highRowCount)
        : rain(n), temp(n), snow(n), glacier(n), extra(n), gwi(n), draw(n), width(w), highRows(highRowCount) {}

    WaterInput Week(uint32_t w)
    {
        const uint32_t n = static_cast<uint32_t>(rain.size());
        const double year = static_cast<double>(w) / 52.0;
        const double yearPhase = kTwoPi * static_cast<double>(w % 52u) / 52.0;
        const double c4 = std::sin(kTwoPi * year / 4.0), c40 = std::sin(kTwoPi * year / 40.0);
        const bool drought = (w / 52u) % 9u == 5u;
        const double wet = std::max(0.0, (0.6 + 0.4 * std::sin(yearPhase)) * (1.0 + 0.5 * c4) * (1.0 + 0.4 * c40)) * (drought ? 0.03 : 1.0);
        const double season = 0.5 - 0.35 * std::cos(yearPhase) + 0.08 * c4 + 0.08 * c40;
        for (uint32_t c = 0; c < n; ++c)
        {
            const bool high = (c / width) < highRows;
            const double tc = std::min(1.0, std::max(0.0, season - (high ? 0.25 : 0.0) + 0.05 * (static_cast<double>(c % 3u) - 1.0)));
            temp[c] = static_cast<float>(tc);
            rain[c] = static_cast<float>(static_cast<double>((c * 37u + w * 13u) % 17u) / 17.0 * 0.6 * wet);
            snow[c] = tc < 0.25 ? 0.2f * static_cast<float>((c * 11u + w) % 5u) / 4.0f : 0.0f;
            glacier[c] = (high && tc < 0.2 && (c + w) % 4u == 0u) ? 0.05f : 0.0f;
            extra[c] = 0.0f;
            if (c % 7u == 0u && w % 4u == 0u) extra[c] = 0.3f;
            if (c % 13u == 0u && w % 3u == 0u) extra[c] = -0.2f;
            gwi[c] = 0.0f;
            if (c % 5u == 0u && w % 2u == 0u) gwi[c] = 0.03f;
            if (c % 9u == 0u && w % 2u == 1u) gwi[c] = -0.1f;
            draw[c] = (c % 6u == 0u) ? 0.08f : 0.0f;
        }
        WaterInput in;
        in.waterToGround = rain.data();
        in.temperature = temp.data();
        in.snowPack = snow.data();
        in.glacierInput = glacier.data();
        in.extraWater = extra.data();
        in.groundWaterInfluence = gwi.data();
        in.sinks.draw = draw.data();
        in.week = static_cast<uint8_t>(w % 52u);
        return in;
    }
};

struct RunResult
{
    double worstRel = 0.0;
    double errSum = 0.0;
    double throughput = 0.0;
    uint32_t breaches = 0;
};

// Steps `weeks` weeks on the generated terrain. Every week's balance is checked; sums for the drift check are returned.
void RunWeeks(const CoW::Testing::GeneratedHydrologyWorld& g, uint32_t weeks, const char* what, RunResult& result)
{
    const BiomeRegistry& reg = Draoi::HexWorld::Testing::ShippedBiomeRegistry();
    HydrologySimulation sim;
    Dia::Core::Containers::String256 err;
    ASSERT_TRUE(sim.Initialise(g.terrain, MakeTestParameters(reg), reg, err)) << what << ": " << err.AsCStr();
    const HydrologyParameters params = MakeTestParameters(reg);
    const HydrologyTerrain& t = g.terrain;
    LongScript script(t.biome.Size(), static_cast<uint32_t>(t.width), static_cast<uint32_t>(t.height) / 8u);
    Dia::ParallelExecutor::SerialExecutor ex;
    for (uint32_t w = 0; w < weeks; ++w)
    {
        sim.Step(params, script.Week(w), ex);
        const WaterTotals& tot = sim.LastTotals();
        const double out = tot.seaOut + tot.etOut + tot.drawOut + tot.basinEvapOut;
        const double scale = std::max({ tot.in, out, 1.0 });
        result.worstRel = std::max(result.worstRel, std::abs(tot.error) / scale);
        result.errSum += tot.error;
        result.throughput += std::max(tot.in, out);
        if (std::abs(tot.error) > 1e-4 * scale)
        {
            ADD_FAILURE() << what << " week " << w << " in=" << tot.in << " out=" << out << " error=" << tot.error;
            if (++result.breaches >= 5) { return; }
        }
    }
    EXPECT_TRUE(std::isfinite(sim.LastTotals().storage)) << what;
    EXPECT_GT(result.throughput, 0.0) << what << ": the scripted input moved no water";
}

void ExpectExercisesBasins(const CoW::Testing::GeneratedHydrologyWorld& g)
{
    EXPECT_FALSE(g.basinsFromLakesOnly) << "seed " << g.seed;
    EXPECT_GT(g.nonLakeBasins, 0u) << "seed " << g.seed << ": no non-lake basin, so the basin path is not exercised";
}
}

// AC 22 on a generated Small world: |error| <= 1e-4 * max(in, out, 1) every week, 104 weeks, seeds 1 to 3.
TEST(HydrologyGeneratedConservation, GeneratedSmall104Weeks)
{
    for (uint64_t seed = 1; seed <= 3; ++seed)
    {
        const CoW::Testing::GeneratedHydrologyWorld g = CoW::Testing::GenerateHydrologyWorld(seed, "Small");
        ASSERT_TRUE(g.ok) << "seed " << seed << ": " << g.error;
        ExpectExercisesBasins(g);
        RunResult r;
        const std::string what = "generated Small seed " + std::to_string(seed);
        RunWeeks(g, 104, what.c_str(), r);
        std::printf("[row24] %s cells=%u basins=%u (non-lake %u) worstRel=%g\n", what.c_str(), g.terrain.biome.Size(),
                    g.terrain.basins.Size(), g.nonLakeBasins, r.worstRel);
        EXPECT_EQ(r.breaches, 0u) << what;
    }
}

// AC 23 on a generated Small world: 100 simulated years (5200 weeks), 4-year and 40-year cycles; cumulative |error| stays
// under 1e-3 * cumulative throughput (throughput = sum over weeks of max(in, out)), and every week's balance still holds.
TEST(SLOW_HydrologyPipelineConservation, GeneratedSmall100Years)
{
    const CoW::Testing::GeneratedHydrologyWorld g = CoW::Testing::GenerateHydrologyWorld(1, "Small");
    ASSERT_TRUE(g.ok) << g.error;
    ExpectExercisesBasins(g);
    RunResult r;
    RunWeeks(g, 5200, "generated Small 100 years", r);
    EXPECT_LE(std::abs(r.errSum), 1e-3 * r.throughput) << "sum(error)=" << r.errSum << " throughput=" << r.throughput;
    std::printf("[row24] generated Small 100y weeks=5200 worstRel=%g throughput=%g errSum=%g drift=%g\n", r.worstRel,
                r.throughput, r.errSum, r.throughput > 0.0 ? std::abs(r.errSum) / r.throughput : 0.0);
}
