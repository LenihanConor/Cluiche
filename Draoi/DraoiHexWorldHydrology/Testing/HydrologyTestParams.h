// Test utility: a HydrologyParameters filled from literals.
// TEMPORARY: Task 19 replaces the body of MakeTestParameters with a load of the shipped sidecar. These literals are a
// copy of the spec's GDD first-run values and must not survive as a second source of defaults.
// Spec: docs/specs/applications/cow/systems/draoihexworldhydrology/hydrology-data.md
#pragma once

#include <DraoiHexWorld/BiomeRegistry.h>
#include <DraoiHexWorldHydrology/HydrologyParameters.h>

namespace Draoi::HexWorld::Hydrology {

inline HydrologyParameters MakeTestParameters(const BiomeRegistry& registry)
{
    HydrologyParameters p;
    p.freezeThreshold = 0.25f;  p.freezeThawTemp = 0.32f;  p.freezeRate = 0.5f;  p.freezeThawRate = 0.6f;
    p.freezeIceMeltFloor = 0.01f;  p.freezeIceCrossingMin = 0.6f;
    p.soilFrozenGroundFactor = 0.1f;  p.soilFieldCapacity = 0.6f;  p.soilPercolationRate = 0.1f;  p.soilGwCapacity = 2.0f;
    p.evapEtRate = 0.15f;  p.evapSurfaceRate = 0.3f;
    p.routingSurfaceRetention = 0.02f;  p.routingBaseflowRate = 0.02f;  p.routingReleaseMin = 0.4f;  p.routingReleaseSlope = 10.0f;
    p.routingReleaseFloor = 0.3f;  p.routingReleaseCeil = 0.85f;  p.routingHillslopeRelease = 0.9f;
    p.basinEvapRate = 0.05f;  p.basinDepthScale = 20.0f;  p.basinFordDepth = 0.5f;  p.basinMinCells = 3;  p.basinMinCapacity = 1.0f;
    p.floodMeanWeeks = 104.0f;  p.floodBankfullFactor = 1.8f;  p.floodMinFlow = 0.001f;  p.floodFloodplainRise = 0.02f;
    p.floodRechargeShare = 0.3f;
    p.riverLowFlowFraction = 0.1f;
    p.glacierMeltThreshold = 0.4f;  p.glacierMeltRate = 0.02f;  p.glacierSnowFloor = 0.2f;  p.glacierOnsetYears = 3;
    p.glacierCheckWeek = 26;  p.glacierBiomeMin = 0.5f;
    p.wetnessSurfaceScale = 0.1f;  p.wetnessSoilWeight = 0.25f;  p.wetnessRiverOpenWater = 0.3f;
    p.initSoilFraction = 0.5f;  p.initGroundFraction = 0.3f;
    p.spinupLakeSeedCold = 0.6f;  p.spinupGlacierSeedMax = 1.0f;

    struct Row { const char* id; float soil, infil, veg; };
    static const Row kRows[] = {
        { "Biome.Grassland", 0.6f, 0.10f, 1.0f },     { "Biome.TemperateForest", 0.9f, 0.15f, 1.2f },
        { "Biome.Wetland", 1.0f, 0.05f, 1.1f },       { "Biome.Desert", 0.3f, 0.12f, 0.3f },
        { "Biome.Alpine", 0.3f, 0.05f, 0.4f },        { "Biome.Tundra", 0.4f, 0.04f, 0.5f },
        { "Biome.Rainforest", 1.0f, 0.15f, 1.4f },    { "Biome.Volcanic", 0.3f, 0.20f, 0.3f },
        { "Biome.Scrub", 0.5f, 0.10f, 0.7f },         { "Biome.BurnedAshland", 0.4f, 0.06f, 0.3f },
        { "Biome.DesertifiedPlain", 0.3f, 0.06f, 0.3f },
    };
    // Ocean and Lake rows stay zero (no soil budget).
    for (const Row& r : kRows)
    {
        const BiomeIndex b = registry.Find(Dia::Core::StringCRC(r.id));
        if (b == kNoBiome) { continue; }
        p.soilCapacity[b] = r.soil;
        p.infilRate[b]    = r.infil;
        p.vegFactor[b]    = r.veg;
    }
    return p;
}

} // namespace Draoi::HexWorld::Hydrology
