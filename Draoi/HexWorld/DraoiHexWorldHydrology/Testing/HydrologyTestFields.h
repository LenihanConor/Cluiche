// Test-side WorldCellFields over a hand-built HydrologyTerrain + an initialised HydrologySimulation, so tests need no
// module. terrain.* reads the terrain arrays; hydro.* goes through RegisterHydrologyFields (committed state by cell
// index). Non-movable: the field readers and HydrologyFieldSource hold addresses of the members.
// Spec: docs/specs/applications/cow/systems/draoihexworldhydrology/hydrology-presets-and-regression.md (AC 3)
#pragma once

#include <DiaCore/CRC/StringCRC.h>
#include <DiaCore/Strings/String256.h>
#include <DraoiHexWorld/Testing/BiomeTestRegistry.h>
#include <DraoiHexWorld/WorldCellFields.h>
#include <DraoiHexWorldHydrology/HydrologyFieldContribution.h>
#include <DraoiHexWorldHydrology/HydrologySimulation.h>
#include <DraoiHexWorldHydrology/Testing/HydrologyTestParams.h>

#include <cstdint>

namespace Draoi::HexWorld::Hydrology {

// terrain.elevation, terrain.latitude (row / (height - 1), 0 at the top row), terrain.water_source, terrain.flow_direction,
// terrain.is_river, terrain.is_protected, plus every hydro.* field. All biomes are set to Biome.Grassland.
struct HydrologyTestFields
{
    HydrologyTerrain    terrain;
    HydrologySimulation sim;
    HydrologyFieldSource source;
    WorldCellFields     fields;
    bool                initialised = false;   // false when sim.Initialise rejected the terrain

    explicit HydrologyTestFields(HydrologyTerrain t)
        : terrain(static_cast<HydrologyTerrain&&>(t))
    {
        const BiomeIndex land = Draoi::HexWorld::Testing::B("Biome.Grassland");
        for (uint32_t c = 0; c < terrain.biome.Size(); ++c) terrain.biome[c] = land;
        Dia::Core::Containers::String256 err;
        initialised = sim.Initialise(terrain, MakeTestParameters(Draoi::HexWorld::Testing::ShippedBiomeRegistry()),
                                     Draoi::HexWorld::Testing::ShippedBiomeRegistry(), err);
        source.SetSimulation(&sim);
        RegisterTerrain();
        RegisterHydrologyFields(fields, source);
    }

    HydrologyTestFields(const HydrologyTestFields&) = delete;
    HydrologyTestFields& operator=(const HydrologyTestFields&) = delete;
    HydrologyTestFields(HydrologyTestFields&&) = delete;
    HydrologyTestFields& operator=(HydrologyTestFields&&) = delete;

    uint32_t CellCount() const { return static_cast<uint32_t>(terrain.width) * terrain.height; }

    // Test hook: the committed fields, writable, so a test can change committed state and re-read by index.
    HydrologyFields& MutableFields() { return const_cast<HydrologyFields&>(sim.Fields()); }

private:
    static const HydrologyTerrain& T(const void* ctx) { return *static_cast<const HydrologyTerrain*>(ctx); }
    static float Elevation(const void* c, uint32_t i) { const auto& t = T(c); return i < t.elevation.Size() ? t.elevation[i] : 0.0f; }
    static float Latitude(const void* c, uint32_t i)
    {
        const auto& t = T(c);
        if (t.height < 2 || i >= static_cast<uint32_t>(t.width) * t.height) return 0.0f;
        return static_cast<float>(i / t.width) / static_cast<float>(t.height - 1);
    }
    static float WaterSource(const void* c, uint32_t i) { const auto& t = T(c); return i < t.waterSource.Size() ? static_cast<float>(t.waterSource[i]) : 0.0f; }
    static float FlowDirection(const void* c, uint32_t i) { const auto& t = T(c); return i < t.flowDirection.Size() ? static_cast<float>(t.flowDirection[i]) : 0.0f; }
    static bool  IsRiver(const void* c, uint32_t i) { const auto& t = T(c); return i < t.isRiver.Size() && t.isRiver[i] != 0; }
    static bool  IsProtected(const void* c, uint32_t i) { const auto& t = T(c); return i < t.isProtected.Size() && t.isProtected[i] != 0; }

    void RegisterTerrain()
    {
        const Dia::Core::StringCRC slot("terrain");
        FieldReader f{};
        f.ctx = &terrain;
        f.getFloat = &Elevation;      fields.Register(slot, Dia::Core::StringCRC("elevation"), f);
        f.getFloat = &Latitude;       fields.Register(slot, Dia::Core::StringCRC("latitude"), f);
        f.getFloat = &WaterSource;    fields.Register(slot, Dia::Core::StringCRC("water_source"), f);
        f.getFloat = &FlowDirection;  fields.Register(slot, Dia::Core::StringCRC("flow_direction"), f);
        FieldReader b{};
        b.ctx = &terrain;
        b.getBool = &IsRiver;         fields.Register(slot, Dia::Core::StringCRC("is_river"), b);
        b.getBool = &IsProtected;     fields.Register(slot, Dia::Core::StringCRC("is_protected"), b);
    }
};

} // namespace Draoi::HexWorld::Hydrology
