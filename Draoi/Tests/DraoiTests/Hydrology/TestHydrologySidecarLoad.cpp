// Hydrology Feature 1 task 16: strict ParameterFile::Load of the Hydrology sidecar (valid path only; task 17 drives failures).
// The 44 scalar defaults and the three per-biome maps are copied here as literals from hydrology-data.md so drift fails.
#include <gtest/gtest.h>

#include <DiaAttribute/ParameterFile.h>
#include <DraoiHexWorld/BiomeRegistry.h>
#include <DraoiHexWorld/Testing/BiomeTestRegistry.h>
#include <DraoiHexWorldWeather/Testing/RegistryMapKeys.h>

#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

namespace
{
    using Dia::Attribute::ParameterFile;
    using Dia::Attribute::ParamError;
    using Dia::Core::StringCRC;
    using namespace Draoi::HexWorld;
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

    struct Loaded
    {
        ParameterFile file;
        ParamError    err;
        bool          ok = false;
        Loaded() { ok = file.Load(SidecarText().c_str(), "hydro_parameters", &Keys(), err); }
    };

    struct Scalar { const char* key; double def; };
    const Scalar kScalars[] = {
        { "freeze.threshold", 0.25 }, { "freeze.thaw_temp", 0.32 }, { "freeze.rate", 0.5 }, { "freeze.thaw_rate", 0.6 },
        { "freeze.ice_melt_floor", 0.01 }, { "freeze.ice_crossing_min", 0.6 },
        { "soil.frozen_ground_factor", 0.1 }, { "soil.field_capacity", 0.6 }, { "soil.percolation_rate", 0.1 }, { "soil.gw_capacity", 2.0 },
        { "evap.et_rate", 0.15 }, { "evap.surface_rate", 0.3 },
        { "routing.surface_retention", 0.02 }, { "routing.baseflow_rate", 0.02 }, { "routing.release_min", 0.4 },
        { "routing.release_slope", 10.0 }, { "routing.release_floor", 0.3 }, { "routing.release_ceil", 0.85 }, { "routing.hillslope_release", 0.9 },
        { "basin.evap_rate", 0.05 }, { "basin.depth_scale", 20.0 }, { "basin.ford_depth", 0.5 }, { "basin.min_cells", 3 }, { "basin.min_capacity", 1.0 },
        { "flood.mean_weeks", 104 }, { "flood.bankfull_factor", 1.8 }, { "flood.min_flow", 0.001 }, { "flood.floodplain_rise", 0.02 }, { "flood.recharge_share", 0.3 },
        { "river.low_flow_fraction", 0.1 },
        { "glacier.melt_threshold", 0.4 }, { "glacier.melt_rate", 0.02 }, { "glacier.snow_floor", 0.2 }, { "glacier.onset_years", 3 },
        { "glacier.check_week", 26 }, { "glacier.biome_min", 0.5 },
        { "wetness.surface_scale", 0.1 }, { "wetness.soil_weight", 0.25 }, { "wetness.river_open_water", 0.3 },
        { "init.soil_fraction", 0.5 }, { "init.ground_fraction", 0.3 }, { "init.river_baseline", 0.0 },
        { "spinup.lake_seed_cold", 0.6 }, { "spinup.glacier_seed_max", 1.0 },
    };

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
}

TEST(HydrologyParametersLoad, SidecarLoadsStrictWithNoError)
{
    Loaded l;
    EXPECT_TRUE(l.ok);
    EXPECT_TRUE(l.file.IsLoaded());
}

TEST(HydrologyParametersLoad, AllFortyFourScalarDefaultsMatchTheSpecTable)
{
    static_assert(sizeof(kScalars) / sizeof(kScalars[0]) == 44, "spec: 44 scalar rows");
    Loaded l;
    ASSERT_TRUE(l.ok);
    for (const Scalar& s : kScalars)
        EXPECT_FLOAT_EQ(l.file.Values().GetValue(StringCRC(s.key)), static_cast<float>(s.def)) << s.key;
}

TEST(HydrologyParametersLoad, BiomeMapDefaultsMatchTheSpecTableAndCoverEveryRegistryBiome)
{
    Loaded l;
    ASSERT_TRUE(l.ok);
    ASSERT_EQ(Reg().Count(), 13u);
    const char* const maps[3] = { "hydro.biome.soil_capacity", "hydro.biome.infil_rate", "hydro.biome.veg_factor" };
    for (uint32_t m = 0; m < 3; ++m)
    {
        for (uint32_t b = 0; b < Reg().Count(); ++b)
        {
            const std::string id = Reg().IdText(b);
            const BiomeRow* row = nullptr;
            for (const BiomeRow& r : kBiomes) if (id == r.id) row = &r;
            ASSERT_NE(row, nullptr) << "registry biome without a literal: " << id;
            const float expected = m == 0 ? row->soil : (m == 1 ? row->infil : row->veg);
            const std::string key = std::string(maps[m]) + "." + id;
            EXPECT_FLOAT_EQ(l.file.Values().GetValue(StringCRC(key.c_str())), expected) << key;
        }
    }
}
