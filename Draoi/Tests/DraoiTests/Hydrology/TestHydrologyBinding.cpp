// Hydrology Feature 1 task 19: BindHydrologyParameters against the Testing/Data sidecar.
#include <gtest/gtest.h>

#include <DiaAttribute/ParamBinding.h>
#include <DiaAttribute/ParameterFile.h>
#include <DraoiHexWorld/BiomeRegistry.h>
#include <DraoiHexWorld/Testing/BiomeTestRegistry.h>
#include <DraoiHexWorldHydrology/HydrologyParameters.h>
#include <DraoiHexWorldWeather/Testing/RegistryMapKeys.h>

#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

namespace
{
    using Dia::Attribute::AttributeModifier;
    using Dia::Attribute::BindingReport;
    using Dia::Attribute::ModifierOperation;
    using Dia::Attribute::ParamBinding;
    using Dia::Attribute::ParameterFile;
    using Dia::Attribute::ParamError;
    using Dia::Core::StringCRC;
    using namespace Draoi::HexWorld;
    using namespace Draoi::HexWorld::Hydrology;
    using Draoi::HexWorld::Weather::Testing::RegistryMapKeySource;
    namespace T = Draoi::HexWorld::Testing;

    const char* kSidecarPath = "Draoi/HexWorld/DraoiHexWorldHydrology/Testing/Data/hydro_parameters.schema.json";

    std::string ReadSidecar()
    {
        std::error_code ec;
        std::filesystem::path dir = std::filesystem::absolute(std::filesystem::path(__FILE__), ec).parent_path();
        while (!dir.empty())
        {
            const std::filesystem::path candidate = dir / kSidecarPath;
            if (std::filesystem::is_regular_file(candidate, ec))
            {
                std::ifstream in(candidate, std::ios::binary);
                std::stringstream ss;
                ss << in.rdbuf();
                return ss.str();
            }
            const std::filesystem::path parent = dir.parent_path();
            if (parent == dir) break;
            dir = parent;
        }
        ADD_FAILURE() << "sidecar not found: " << kSidecarPath;
        return std::string();
    }

    const std::string& SidecarText() { static const std::string text = ReadSidecar(); return text; }
    const BiomeRegistry& Reg() { return T::ShippedBiomeRegistry(); }
    const RegistryMapKeySource& Keys() { static const RegistryMapKeySource keys(Reg()); return keys; }

    struct Rig
    {
        ParameterFile                     file;
        ParamBinding<HydrologyParameters> binding;
        BindingReport                     report;
        bool                              loaded = false;
        bool                              resolved = false;
        Rig()
        {
            ParamError err;
            loaded = file.Load(SidecarText().c_str(), "hydro_parameters", &Keys(), err);
            BindHydrologyParameters(binding, Reg().Count());
            resolved = binding.Resolve(file.Schema(), report);
        }
    };

    // key -> member, written independently of the production binding so a typo in either is caught.
    struct Member { const char* key; float HydrologyParameters::* f; int32_t HydrologyParameters::* i; float def; };
    const Member kMembers[] = {
        { "freeze.threshold", &HydrologyParameters::freezeThreshold, nullptr, 0.25f },
        { "freeze.thaw_temp", &HydrologyParameters::freezeThawTemp, nullptr, 0.32f },
        { "freeze.rate", &HydrologyParameters::freezeRate, nullptr, 0.5f },
        { "freeze.thaw_rate", &HydrologyParameters::freezeThawRate, nullptr, 0.6f },
        { "freeze.ice_melt_floor", &HydrologyParameters::freezeIceMeltFloor, nullptr, 0.01f },
        { "freeze.ice_crossing_min", &HydrologyParameters::freezeIceCrossingMin, nullptr, 0.6f },
        { "soil.frozen_ground_factor", &HydrologyParameters::soilFrozenGroundFactor, nullptr, 0.1f },
        { "soil.field_capacity", &HydrologyParameters::soilFieldCapacity, nullptr, 0.6f },
        { "soil.percolation_rate", &HydrologyParameters::soilPercolationRate, nullptr, 0.1f },
        { "soil.gw_capacity", &HydrologyParameters::soilGwCapacity, nullptr, 2.0f },
        { "evap.et_rate", &HydrologyParameters::evapEtRate, nullptr, 0.15f },
        { "evap.surface_rate", &HydrologyParameters::evapSurfaceRate, nullptr, 0.3f },
        { "routing.surface_retention", &HydrologyParameters::routingSurfaceRetention, nullptr, 0.02f },
        { "routing.baseflow_rate", &HydrologyParameters::routingBaseflowRate, nullptr, 0.02f },
        { "routing.release_min", &HydrologyParameters::routingReleaseMin, nullptr, 0.4f },
        { "routing.release_slope", &HydrologyParameters::routingReleaseSlope, nullptr, 10.0f },
        { "routing.release_floor", &HydrologyParameters::routingReleaseFloor, nullptr, 0.3f },
        { "routing.release_ceil", &HydrologyParameters::routingReleaseCeil, nullptr, 0.85f },
        { "routing.hillslope_release", &HydrologyParameters::routingHillslopeRelease, nullptr, 0.9f },
        { "basin.evap_rate", &HydrologyParameters::basinEvapRate, nullptr, 0.05f },
        { "basin.depth_scale", &HydrologyParameters::basinDepthScale, nullptr, 20.0f },
        { "basin.ford_depth", &HydrologyParameters::basinFordDepth, nullptr, 0.5f },
        { "basin.min_cells", nullptr, &HydrologyParameters::basinMinCells, 3 },
        { "basin.min_capacity", &HydrologyParameters::basinMinCapacity, nullptr, 1.0f },
        { "flood.mean_weeks", &HydrologyParameters::floodMeanWeeks, nullptr, 104.0f },
        { "flood.bankfull_factor", &HydrologyParameters::floodBankfullFactor, nullptr, 1.8f },
        { "flood.min_flow", &HydrologyParameters::floodMinFlow, nullptr, 0.001f },
        { "flood.floodplain_rise", &HydrologyParameters::floodFloodplainRise, nullptr, 0.02f },
        { "flood.recharge_share", &HydrologyParameters::floodRechargeShare, nullptr, 0.3f },
        { "river.low_flow_fraction", &HydrologyParameters::riverLowFlowFraction, nullptr, 0.1f },
        { "glacier.melt_threshold", &HydrologyParameters::glacierMeltThreshold, nullptr, 0.4f },
        { "glacier.melt_rate", &HydrologyParameters::glacierMeltRate, nullptr, 0.02f },
        { "glacier.snow_floor", &HydrologyParameters::glacierSnowFloor, nullptr, 0.2f },
        { "glacier.onset_years", nullptr, &HydrologyParameters::glacierOnsetYears, 3 },
        { "glacier.check_week", nullptr, &HydrologyParameters::glacierCheckWeek, 26 },
        { "glacier.biome_min", &HydrologyParameters::glacierBiomeMin, nullptr, 0.5f },
        { "wetness.surface_scale", &HydrologyParameters::wetnessSurfaceScale, nullptr, 0.1f },
        { "wetness.soil_weight", &HydrologyParameters::wetnessSoilWeight, nullptr, 0.25f },
        { "wetness.river_open_water", &HydrologyParameters::wetnessRiverOpenWater, nullptr, 0.3f },
        { "init.soil_fraction", &HydrologyParameters::initSoilFraction, nullptr, 0.5f },
        { "init.ground_fraction", &HydrologyParameters::initGroundFraction, nullptr, 0.3f },
        { "init.river_baseline", &HydrologyParameters::initRiverBaseline, nullptr, 0.0f },
        { "spinup.lake_seed_cold", &HydrologyParameters::spinupLakeSeedCold, nullptr, 0.6f },
        { "spinup.glacier_seed_max", &HydrologyParameters::spinupGlacierSeedMax, nullptr, 1.0f },
    };
    static_assert(sizeof(kMembers) / sizeof(kMembers[0]) == 44, "44 scalar rows");

    struct BiomeRow { const char* id; float soil, infil, veg; };
    const BiomeRow kBiomes[] = {
        { "Biome.Ocean", 0.0f, 0.0f, 0.0f },          { "Biome.Lake", 0.0f, 0.0f, 0.0f },
        { "Biome.Grassland", 0.6f, 0.10f, 1.0f },     { "Biome.TemperateForest", 0.9f, 0.15f, 1.2f },
        { "Biome.Wetland", 1.0f, 0.05f, 1.1f },       { "Biome.Desert", 0.3f, 0.12f, 0.3f },
        { "Biome.Alpine", 0.3f, 0.05f, 0.4f },        { "Biome.Tundra", 0.4f, 0.04f, 0.5f },
        { "Biome.Rainforest", 1.0f, 0.15f, 1.4f },    { "Biome.Volcanic", 0.3f, 0.20f, 0.3f },
        { "Biome.Scrub", 0.5f, 0.10f, 0.7f },         { "Biome.BurnedAshland", 0.4f, 0.06f, 0.3f },
        { "Biome.DesertifiedPlain", 0.3f, 0.06f, 0.3f },
    };

    void ExpectDefaults(const HydrologyParameters& p)
    {
        for (const Member& m : kMembers)
        {
            if (m.f != nullptr) EXPECT_FLOAT_EQ(p.*(m.f), m.def) << m.key;
            else                EXPECT_EQ(p.*(m.i), static_cast<int32_t>(m.def)) << m.key;
        }
        for (const BiomeRow& r : kBiomes)
        {
            const BiomeIndex b = T::B(r.id);
            EXPECT_FLOAT_EQ(p.soilCapacity[b], r.soil) << r.id;
            EXPECT_FLOAT_EQ(p.infilRate[b], r.infil) << r.id;
            EXPECT_FLOAT_EQ(p.vegFactor[b], r.veg) << r.id;
        }
    }
}

TEST(HydrologyParametersBinding, ResolvesCleanAgainstTheSidecar)
{
    Rig r;
    ASSERT_TRUE(r.loaded);
    EXPECT_TRUE(r.resolved);
    EXPECT_EQ(r.report.unboundParameters.Size(), 0u);
    EXPECT_EQ(r.report.bindingsWithoutEntry.Size(), 0u);
    EXPECT_EQ(r.report.countMismatches.Size(), 0u);
    EXPECT_EQ(r.report.kindMismatches.Size(), 0u);
    EXPECT_EQ(r.binding.BindingCount(), HydrologyParameters::kScalarParameterCount + 3u);
}

TEST(HydrologyParametersBinding, SnapshotAtTheDefaultsMatchesTheSpecLiterals)
{
    Rig r;
    ASSERT_TRUE(r.loaded && r.resolved);
    HydrologyParameters p;
    r.binding.Snapshot(r.file.Values(), p);
    ExpectDefaults(p);
}

TEST(HydrologyParametersBinding, SnapshotFillsEveryMemberFromItsOwnKey)
{
    Rig r;
    ASSERT_TRUE(r.loaded && r.resolved);
    ParamError err;
    // Set each scalar to a distinct in-range value (default + a small step toward the range); wrong-member bindings show up.
    float expected[44];
    for (size_t k = 0; k < 44; ++k)
    {
        const auto* a = r.file.Schema().FindAttribute(StringCRC(kMembers[k].key));
        ASSERT_NE(a, nullptr) << kMembers[k].key;
        double v = a->minimum_value + (a->maximum_value - a->minimum_value) * (0.30 + 0.011 * static_cast<double>(k));
        if (kMembers[k].i != nullptr) v = std::floor(v);
        expected[k] = static_cast<float>(v);
        ASSERT_TRUE(r.file.Set(StringCRC(kMembers[k].key), Json::Value(v), err)) << kMembers[k].key << ": " << err.reason.AsCStr();
    }
    HydrologyParameters p;
    r.binding.Snapshot(r.file.Values(), p);
    for (size_t k = 0; k < 44; ++k)
    {
        if (kMembers[k].f != nullptr) EXPECT_FLOAT_EQ(p.*(kMembers[k].f), expected[k]) << kMembers[k].key;
        else                          EXPECT_EQ(p.*(kMembers[k].i), static_cast<int32_t>(expected[k])) << kMembers[k].key;
    }
}

TEST(HydrologyParametersBinding, SetValueAppearsInTheNextSnapshotAndAddModifierIsApplied)
{
    Rig r;
    ASSERT_TRUE(r.loaded && r.resolved);
    ParamError err;
    ASSERT_TRUE(r.file.Set(StringCRC("freeze.threshold"), Json::Value(0.3), err)) << err.reason.AsCStr();
    HydrologyParameters p;
    r.binding.Snapshot(r.file.Values(), p);
    EXPECT_FLOAT_EQ(p.freezeThreshold, 0.3f);

    AttributeModifier mod = {};
    mod.modifier_name = StringCRC("test.add");
    mod.attribute_name = StringCRC("freeze.threshold");
    mod.operation = ModifierOperation::Add;
    mod.value = 0.1f;
    const auto handle = r.file.Values().AddModifier(mod);
    (void)handle;
    r.binding.Snapshot(r.file.Values(), p);
    EXPECT_FLOAT_EQ(p.freezeThreshold, 0.4f);
    EXPECT_FLOAT_EQ(p.freezeThawTemp, 0.32f);   // neighbours untouched
}

TEST(HydrologyParametersBinding, MapElementsLandInBiomeIndexOrderAndUnknownIdFallsBack)
{
    Rig r;
    ASSERT_TRUE(r.loaded && r.resolved);
    ParamError err;
    ASSERT_TRUE(r.file.Set(StringCRC("hydro.biome.soil_capacity.Biome.Desert"), Json::Value(0.77), err)) << err.reason.AsCStr();
    HydrologyParameters p;
    r.binding.Snapshot(r.file.Values(), p);
    for (uint32_t i = 0; i < Reg().Count(); ++i)
    {
        const std::string id = Reg().IdText(static_cast<BiomeIndex>(i));
        const BiomeIndex viaFind = Reg().Find(StringCRC(id.c_str()));
        ASSERT_EQ(viaFind, static_cast<BiomeIndex>(i)) << id;
        const float want = id == "Biome.Desert" ? 0.77f : [&] { for (const BiomeRow& b : kBiomes) if (id == b.id) return b.soil; return -1.0f; }();
        EXPECT_FLOAT_EQ(p.soilCapacity[i], want) << id;
    }
    // An id the registry does not know resolves through the fallback biome, which is itself a bound index.
    const BiomeIndex fb = Reg().ResolveOrFallback(StringCRC("Biome.DoesNotExist"));
    ASSERT_LT(static_cast<uint32_t>(fb), Reg().Count());
    const std::string fbId = Reg().IdText(fb);
    for (const BiomeRow& b : kBiomes) if (fbId == b.id) EXPECT_FLOAT_EQ(p.vegFactor[fb], b.veg) << fbId;
}

TEST(HydrologyParametersBinding, ElementsBeyondCountAreUntouchedInEveryMap)
{
    Rig r;
    ASSERT_TRUE(r.loaded && r.resolved);
    HydrologyParameters p;
    for (uint32_t i = Reg().Count(); i < BiomeRegistry::kMaxBiomes; ++i)
        p.soilCapacity[i] = p.infilRate[i] = p.vegFactor[i] = -7.0f;
    r.binding.Snapshot(r.file.Values(), p);
    for (uint32_t i = Reg().Count(); i < BiomeRegistry::kMaxBiomes; ++i)
    {
        EXPECT_FLOAT_EQ(p.soilCapacity[i], -7.0f) << i;
        EXPECT_FLOAT_EQ(p.infilRate[i], -7.0f) << i;
        EXPECT_FLOAT_EQ(p.vegFactor[i], -7.0f) << i;
    }
    EXPECT_FLOAT_EQ(p.vegFactor[Reg().Count() - 1], 0.3f);   // last bound element written
}

// No allocation counter is available to the draoi test layer (the Dia one lives in DiaTests), so this asserts the
// weaker property: repeated Snapshots are stable, the binding count does not change, and the output is identical.
TEST(HydrologyParametersBinding, RepeatedSnapshotsAreStableAndDoNotChangeTheBinding)
{
    Rig r;
    ASSERT_TRUE(r.loaded && r.resolved);
    const uint32_t before = r.binding.BindingCount();
    HydrologyParameters a, b;
    r.binding.Snapshot(r.file.Values(), a);
    for (int i = 0; i < 100; ++i) r.binding.Snapshot(r.file.Values(), b);
    EXPECT_EQ(r.binding.BindingCount(), before);
    EXPECT_EQ(std::memcmp(&a, &b, sizeof(a)), 0);
}

TEST(HydrologyParametersBinding, AWrongBiomeCountReportsThreeCountMismatches)
{
    Rig r;
    ASSERT_TRUE(r.loaded);
    ParamBinding<HydrologyParameters> b;
    BindHydrologyParameters(b, Reg().Count() - 1);
    BindingReport report;
    EXPECT_FALSE(b.Resolve(r.file.Schema(), report));
    EXPECT_EQ(report.countMismatches.Size(), 3u);
}
