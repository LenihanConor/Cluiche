// Test utilities for the neutral guarantee spec (Testing/Data/guarantees.json). Ships with the library (no gtest
// dependency): failures print and abort. Header-only.
#pragma once

#include <DraoiHexWorld/Testing/BiomeTestRegistry.h>
#include <DraoiHexWorld/WorldStructure.h>
#include <DiaCore/CRC/StringCRC.h>
#include <DraoiHexWorldTerrain/GuaranteeSpec.h>

#include <cstdio>
#include <cstdlib>
#include <string>

namespace Draoi {
namespace HexWorld {
namespace Testing {

// Site kind ids of the neutral guarantees.json, for tests that build worlds by hand.
namespace NeutralSiteKinds
{
    inline Dia::Core::StringCRC A() { return Dia::Core::StringCRC("Draoi.Site.A"); }
    inline Dia::Core::StringCRC B() { return Dia::Core::StringCRC("Draoi.Site.B"); }
    inline Dia::Core::StringCRC C() { return Dia::Core::StringCRC("Draoi.Site.C"); }
    inline Dia::Core::StringCRC D() { return Dia::Core::StringCRC("Draoi.Site.D"); }
}

// Absolute paths of the neutral guarantees.json and its sidecar guarantees.schema.json.
inline std::string NeutralGuaranteesPath()
{
    return Detail::FindUpwards("Draoi/HexWorld/DraoiHexWorldTerrain/Testing/Data/guarantees.json", false);
}
inline std::string NeutralGuaranteesSidecarPath()
{
    return Detail::FindUpwards("Draoi/HexWorld/DraoiHexWorldTerrain/Testing/Data/guarantees.schema.json", false);
}

// The neutral guarantee spec, loaded once per process against the shipped strata. Aborts if it cannot be loaded.
inline const GuaranteeSpec& NeutralGuaranteeSpec()
{
    static GuaranteeSpec spec;
    static bool loaded = false;
    if (!loaded)
    {
        loaded = true;
        GuaranteeSpecError err;
        const std::string text = Detail::ReadFileText(NeutralGuaranteesPath());
        const std::string sidecar = Detail::ReadFileText(NeutralGuaranteesSidecarPath());
        if (text.empty() || sidecar.empty() ||
            !LoadGuaranteeSpec(text.c_str(), sidecar.c_str(), ShippedStratumTable(), spec, err))
        {
            std::fprintf(stderr, "NeutralGuaranteeSpec: failed to load neutral guarantees: entry=%s reason=%s\n",
                         err.entry.c_str(), err.reason.c_str());
            std::fflush(stderr);
            std::abort();
        }
    }
    return spec;
}

} // namespace Testing
} // namespace HexWorld
} // namespace Draoi
