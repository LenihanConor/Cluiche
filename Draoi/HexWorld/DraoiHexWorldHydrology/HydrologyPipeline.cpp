#include <DraoiHexWorldHydrology/HydrologyPipeline.h>

namespace Draoi::HexWorld::Hydrology {

void SumStores(const HydrologyTerrain& terrain, BiomeIndex oceanBiome, const HydrologyFields& fields,
               const BasinState& basins, WaterTotals& totals)
{
    double soil = 0, ground = 0, surface = 0, river = 0, ice = 0, glacier = 0, basin = 0;
    const uint32_t n = fields.CellCount();
    for (uint32_t c = 0; c < n; ++c)
    {
        if (terrain.biome[c] == oceanBiome) continue;
        soil += fields.soilMoisture[c];
        ground += fields.groundWater[c];
        surface += fields.surfaceWater[c];
        river += fields.riverStore[c];
        ice += fields.ice[c];
        glacier += fields.glacier[c];
    }
    for (uint32_t w = 0; w < basins.volume.Size(); ++w) basin += basins.volume[w];
    totals.soilStore = soil;
    totals.groundStore = ground;
    totals.surfaceStore = surface;
    totals.riverStore = river;
    totals.iceStore = ice;
    totals.glacierStore = glacier;
    totals.basinStore = basin;
    totals.storage = soil + ground + surface + river + ice + glacier + basin;
}

namespace {

// Pass table, fixed order. Each pass is filled by the task named; until then it is an empty stub.
//   P0  Inputs                 (task 10)      P6  Cascade (HydrologyRouting.cpp)  (tasks 8-9)
//   P1  Freeze                 (task 11)      P7  Basin level                     (task 16)
//   P2  Glacier                (task 12)      P8  Floodplain and counters         (task 17)
//   P3  Infiltration           (task 13)      P9  Passability                     (task 18)
//   P4  ET and sinks           (task 14)      P10 Glacier counters                (task 19)
//   P5  Runoff and baseflow    (task 15)      P11 Clamp and totals                (task 20-21)
void P0Inputs(StepContext&) {}
void P1Freeze(StepContext&) {}
void P2Glacier(StepContext&) {}
void P3Infiltration(StepContext&) {}
void P4EtAndSinks(StepContext&) {}
void P5RunoffAndBaseflow(StepContext&) {}
void P6Cascade(StepContext&) {}
void P7BasinLevel(StepContext&) {}
void P8FloodplainAndCounters(StepContext&) {}
void P9Passability(StepContext&) {}
void P10GlacierCounters(StepContext&) {}

void P11ClampAndTotals(StepContext& ctx)
{
    WaterTotals& t = *ctx.totals;
    SumStores(*ctx.terrain, ctx.oceanBiome, *ctx.fields, *ctx.basins, t);
    t.error = t.in - (t.seaOut + t.etOut + t.drawOut + t.basinEvapOut) - (t.storage - ctx.storagePrev);
}

} // namespace

void RunPasses(StepContext& ctx)
{
    P0Inputs(ctx);
    P1Freeze(ctx);
    P2Glacier(ctx);
    P3Infiltration(ctx);
    P4EtAndSinks(ctx);
    P5RunoffAndBaseflow(ctx);
    P6Cascade(ctx);
    P7BasinLevel(ctx);
    P8FloodplainAndCounters(ctx);
    P9Passability(ctx);
    P10GlacierCounters(ctx);
    P11ClampAndTotals(ctx);
}

} // Draoi::HexWorld::Hydrology
