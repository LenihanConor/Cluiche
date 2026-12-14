#include <DraoiHexWorldHydrology/HydrologyParameters.h>

namespace Draoi {
namespace HexWorld {
namespace Hydrology {

static_assert(sizeof(HydrologyParameters::soilCapacity) == BiomeRegistry::kMaxBiomes * sizeof(float),
              "per-biome columns must hold every registry biome");
static_assert(sizeof(HydrologyParameters::soilCapacity) == sizeof(HydrologyParameters::infilRate) &&
              sizeof(HydrologyParameters::soilCapacity) == sizeof(HydrologyParameters::vegFactor),
              "per-biome columns share one capacity");

void BindHydrologyParameters(Dia::Attribute::ParamBinding<HydrologyParameters>& b, uint32_t biomeCount)
{
    using Dia::Core::StringCRC;
    using P = HydrologyParameters;

    b.Bind(StringCRC("freeze.threshold"), &P::freezeThreshold);
    b.Bind(StringCRC("freeze.thaw_temp"), &P::freezeThawTemp);
    b.Bind(StringCRC("freeze.rate"), &P::freezeRate);
    b.Bind(StringCRC("freeze.thaw_rate"), &P::freezeThawRate);
    b.Bind(StringCRC("freeze.ice_melt_floor"), &P::freezeIceMeltFloor);
    b.Bind(StringCRC("freeze.ice_crossing_min"), &P::freezeIceCrossingMin);
    b.Bind(StringCRC("soil.frozen_ground_factor"), &P::soilFrozenGroundFactor);
    b.Bind(StringCRC("soil.field_capacity"), &P::soilFieldCapacity);
    b.Bind(StringCRC("soil.percolation_rate"), &P::soilPercolationRate);
    b.Bind(StringCRC("soil.gw_capacity"), &P::soilGwCapacity);
    b.Bind(StringCRC("evap.et_rate"), &P::evapEtRate);
    b.Bind(StringCRC("evap.surface_rate"), &P::evapSurfaceRate);
    b.Bind(StringCRC("routing.surface_retention"), &P::routingSurfaceRetention);
    b.Bind(StringCRC("routing.baseflow_rate"), &P::routingBaseflowRate);
    b.Bind(StringCRC("routing.release_min"), &P::routingReleaseMin);
    b.Bind(StringCRC("routing.release_slope"), &P::routingReleaseSlope);
    b.Bind(StringCRC("routing.release_floor"), &P::routingReleaseFloor);
    b.Bind(StringCRC("routing.release_ceil"), &P::routingReleaseCeil);
    b.Bind(StringCRC("routing.hillslope_release"), &P::routingHillslopeRelease);
    b.Bind(StringCRC("basin.evap_rate"), &P::basinEvapRate);
    b.Bind(StringCRC("basin.depth_scale"), &P::basinDepthScale);
    b.Bind(StringCRC("basin.ford_depth"), &P::basinFordDepth);
    b.Bind(StringCRC("basin.min_cells"), &P::basinMinCells);
    b.Bind(StringCRC("basin.min_capacity"), &P::basinMinCapacity);
    b.Bind(StringCRC("flood.mean_weeks"), &P::floodMeanWeeks);
    b.Bind(StringCRC("flood.bankfull_factor"), &P::floodBankfullFactor);
    b.Bind(StringCRC("flood.min_flow"), &P::floodMinFlow);
    b.Bind(StringCRC("flood.floodplain_rise"), &P::floodFloodplainRise);
    b.Bind(StringCRC("flood.recharge_share"), &P::floodRechargeShare);
    b.Bind(StringCRC("river.low_flow_fraction"), &P::riverLowFlowFraction);
    b.Bind(StringCRC("glacier.melt_threshold"), &P::glacierMeltThreshold);
    b.Bind(StringCRC("glacier.melt_rate"), &P::glacierMeltRate);
    b.Bind(StringCRC("glacier.snow_floor"), &P::glacierSnowFloor);
    b.Bind(StringCRC("glacier.onset_years"), &P::glacierOnsetYears);
    b.Bind(StringCRC("glacier.check_week"), &P::glacierCheckWeek);
    b.Bind(StringCRC("glacier.biome_min"), &P::glacierBiomeMin);
    b.Bind(StringCRC("wetness.surface_scale"), &P::wetnessSurfaceScale);
    b.Bind(StringCRC("wetness.soil_weight"), &P::wetnessSoilWeight);
    b.Bind(StringCRC("wetness.river_open_water"), &P::wetnessRiverOpenWater);
    b.Bind(StringCRC("init.soil_fraction"), &P::initSoilFraction);
    b.Bind(StringCRC("init.ground_fraction"), &P::initGroundFraction);
    b.Bind(StringCRC("init.river_baseline"), &P::initRiverBaseline);
    b.Bind(StringCRC("spinup.lake_seed_cold"), &P::spinupLakeSeedCold);
    b.Bind(StringCRC("spinup.glacier_seed_max"), &P::spinupGlacierSeedMax);

    b.BindMap(StringCRC("hydro.biome.soil_capacity"), &P::soilCapacity, biomeCount);
    b.BindMap(StringCRC("hydro.biome.infil_rate"), &P::infilRate, biomeCount);
    b.BindMap(StringCRC("hydro.biome.veg_factor"), &P::vegFactor, biomeCount);
}

} // namespace Hydrology
} // namespace HexWorld
} // namespace Draoi
