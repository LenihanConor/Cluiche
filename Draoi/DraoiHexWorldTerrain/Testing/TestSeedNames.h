// Neutral RNG step ids for the Draoi test suite (RegionsAndSites StepSeedNames). Header-only.
#pragma once

#include <DraoiHexWorldTerrain/RegionsAndSites.h>
#include <DiaCore/CRC/StringCRC.h>

namespace Draoi {
namespace HexWorld {
namespace Testing {

inline StepSeedNames NeutralStepSeedNames()
{
    StepSeedNames n;
    n.regions      = Dia::Core::StringCRC("Draoi.Regions");
    n.nodeCorridor = Dia::Core::StringCRC("Draoi.Node.Corridor");
    n.nodeFill     = Dia::Core::StringCRC("Draoi.Node.Fill");
    return n;
}

} // namespace Testing
} // namespace HexWorld
} // namespace Draoi
