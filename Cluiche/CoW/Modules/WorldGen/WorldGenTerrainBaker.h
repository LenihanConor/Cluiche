#pragma once
#include <Modules/WorldGen/WorldGenerationModule.h>   // first: RandomStream.h must precede windows.h (min/max macros)
#include <Modules/HexWorldAssetBundle/TerrainBaker.h>

#include <string>

namespace CoW {

// World Generation's implementation of the `cow.world.terrain.bake` seam. Bake writes the accepted world through the
// module's path export and then records the file-derived id on the module (GetTerrainBakedId), valid until the world
// next changes. A failed write marks nothing. SimPU thread only.
class WorldGenTerrainBaker : public ITerrainBaker
{
public:
    explicit WorldGenTerrainBaker(WorldGenerationModule& module) : mModule(module) {}

    bool HasAcceptedWorld() const override;
    bool Bake(const std::string& absolutePath, std::string& error) override;

    // "WorldGen/Baked/isle.wld.json" -> "isle" (file name up to its first dot).
    static std::string BakedIdOf(const std::string& path);

private:
    WorldGenerationModule& mModule;
};

} // namespace CoW
