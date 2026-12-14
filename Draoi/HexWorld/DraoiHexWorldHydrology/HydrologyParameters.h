// A5 hydrology tuning parameters as a plain struct (filled once per step by ParamBinding::Snapshot in a later task).
// The sidecar (CoW data) is the only place a parameter's kind, range, default and description live; this struct carries
// no defaults, no descriptor table, no loader and no compiled fallback.
// Spec: docs/specs/applications/cow/systems/draoihexworldhydrology/hydrology-data.md ("Scalar descriptor table")
//
// Member naming rule: the dotted sidecar key `group.some_name` maps to the member `groupSomeName` (group lower-case,
// then the key's snake_case words camel-cased), e.g. `freeze.thaw_temp` -> `freezeThawTemp`, `soil.gw_capacity` ->
// `soilGwCapacity`. Whole-number keys (basin.min_cells, glacier.onset_years, glacier.check_week) are int32_t.
#pragma once

#include <DiaAttribute/ParamBinding.h>
#include <DraoiHexWorld/BiomeRegistry.h>

#include <cstdint>
#include <type_traits>

namespace Draoi {
namespace HexWorld {
namespace Hydrology {

// Standard layout (ParamBinding offset arithmetic). Every member is value-initialised to zero.
struct HydrologyParameters
{
    // Number of scalar (non-per-biome) members; one per row of the spec's scalar descriptor table.
    static constexpr uint32_t kScalarParameterCount = 44;

    // freeze
    float freezeThreshold = 0.0f, freezeThawTemp = 0.0f, freezeRate = 0.0f, freezeThawRate = 0.0f, freezeIceMeltFloor = 0.0f,
          freezeIceCrossingMin = 0.0f;
    // soil
    float soilFrozenGroundFactor = 0.0f, soilFieldCapacity = 0.0f, soilPercolationRate = 0.0f, soilGwCapacity = 0.0f;
    // evap
    float evapEtRate = 0.0f, evapSurfaceRate = 0.0f;
    // routing
    float routingSurfaceRetention = 0.0f, routingBaseflowRate = 0.0f, routingReleaseMin = 0.0f, routingReleaseSlope = 0.0f,
          routingReleaseFloor = 0.0f, routingReleaseCeil = 0.0f, routingHillslopeRelease = 0.0f;
    // basin
    float   basinEvapRate = 0.0f, basinDepthScale = 0.0f, basinFordDepth = 0.0f;
    int32_t basinMinCells = 0;
    float   basinMinCapacity = 0.0f;
    // flood
    float floodMeanWeeks = 0.0f, floodBankfullFactor = 0.0f, floodMinFlow = 0.0f, floodFloodplainRise = 0.0f, floodRechargeShare = 0.0f;
    // river
    float riverLowFlowFraction = 0.0f;
    // glacier
    float   glacierMeltThreshold = 0.0f, glacierMeltRate = 0.0f, glacierSnowFloor = 0.0f;
    int32_t glacierOnsetYears = 0, glacierCheckWeek = 0;
    float   glacierBiomeMin = 0.0f;
    // wetness
    float wetnessSurfaceScale = 0.0f, wetnessSoilWeight = 0.0f, wetnessRiverOpenWater = 0.0f;
    // init
    float initSoilFraction = 0.0f, initGroundFraction = 0.0f, initRiverBaseline = 0.0f;
    // spinup
    float spinupLakeSeedCold = 0.0f, spinupGlacierSeedMax = 0.0f;

    // Per-biome table (biome_table block), indexed by BiomeIndex; only the first registry Count() entries are meaningful.
    // Fixed capacity so ParamBinding::BindMap can bind them with a run-time count.
    float soilCapacity[BiomeRegistry::kMaxBiomes] = {};
    float infilRate[BiomeRegistry::kMaxBiomes]    = {};
    float vegFactor[BiomeRegistry::kMaxBiomes]    = {};
};

static_assert(std::is_standard_layout_v<HydrologyParameters>, "ParamBinding requires a standard-layout struct");

// Binds every scalar (by sidecar key) and the three per-biome maps (first biomeCount elements) to HydrologyParameters.
void BindHydrologyParameters(Dia::Attribute::ParamBinding<HydrologyParameters>& binding, uint32_t biomeCount);

} // namespace Hydrology
} // namespace HexWorld
} // namespace Draoi
