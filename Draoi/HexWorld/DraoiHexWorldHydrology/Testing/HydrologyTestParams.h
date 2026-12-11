// Test utility: a HydrologyParameters filled from the Testing/Data sidecar (hydro_parameters.schema.json) through
// ParameterFile + ParamBinding + Snapshot. The sidecar is the only source of defaults; nothing is duplicated here.
// Spec: docs/specs/applications/cow/systems/draoihexworldhydrology/hydrology-data.md
#pragma once

#include <DiaAttribute/ParamBinding.h>
#include <DiaAttribute/ParameterFile.h>
#include <DraoiHexWorld/BiomeRegistry.h>
#include <DraoiHexWorldHydrology/HydrologyParameters.h>
#include <DraoiHexWorldWeather/Testing/RegistryMapKeys.h>

#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

namespace Draoi::HexWorld::Hydrology {

namespace TestParamsDetail {

inline std::string ReadSidecar()
{
    static const char* kPath = "Draoi/HexWorld/DraoiHexWorldHydrology/Testing/Data/hydro_parameters.schema.json";
    std::error_code ec;
    std::filesystem::path dir = std::filesystem::absolute(std::filesystem::path(__FILE__), ec).parent_path();
    while (!dir.empty())
    {
        const std::filesystem::path candidate = dir / kPath;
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
    return std::string();
}

} // namespace TestParamsDetail

// Loads the sidecar for `registry` (map keys and biome count come from it) and snapshots the defaults. On any failure it
// reports a test failure and returns a zeroed struct.
inline HydrologyParameters MakeTestParameters(const BiomeRegistry& registry)
{
    const std::string text = TestParamsDetail::ReadSidecar();
    if (text.empty())
    {
        ADD_FAILURE() << "MakeTestParameters: hydro_parameters sidecar not found";
        return HydrologyParameters();
    }
    Weather::Testing::RegistryMapKeySource keys(registry);
    Dia::Attribute::ParameterFile file;
    Dia::Attribute::ParamError err;
    if (!file.Load(text.c_str(), "hydro_parameters", &keys, err))
    {
        ADD_FAILURE() << "MakeTestParameters: sidecar load failed: " << err.key.AsCStr() << ": " << err.reason.AsCStr();
        return HydrologyParameters();
    }
    Dia::Attribute::ParamBinding<HydrologyParameters> binding;
    BindHydrologyParameters(binding, registry.Count());
    Dia::Attribute::BindingReport report;
    if (!binding.Resolve(file.Schema(), report))
    {
        ADD_FAILURE() << "MakeTestParameters: binding did not resolve cleanly against the sidecar";
        return HydrologyParameters();
    }
    HydrologyParameters p;
    binding.Snapshot(file.Values(), p);
    return p;
}

} // namespace Draoi::HexWorld::Hydrology
