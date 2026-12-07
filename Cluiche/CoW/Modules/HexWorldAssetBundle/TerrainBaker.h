#pragma once
#include <string>

namespace CoW {

// The World Generation seam behind `cow.world.terrain.bake`. Implemented by World Generation (Feature 6);
// the save path only declares it. Writes the accepted world's .wld.json to the given path.
class ITerrainBaker
{
public:
    virtual ~ITerrainBaker() = default;
    // True when World Generation holds an accepted world that can be baked.
    virtual bool HasAcceptedWorld() const = 0;
    // Cells in the accepted world for the save preview; -1 = unknown.
    virtual int CellCount() const { return -1; }
    virtual bool Bake(const std::string& absolutePath, std::string& error) = 0;
};

} // namespace CoW
