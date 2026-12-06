// Neutral node kind ids for the Draoi test suite (NodeKindIds). Header-only.
#pragma once

#include <DraoiHexWorld/Sites.h>
#include <DraoiHexWorld/WorldStructure.h>
#include <DiaCore/CRC/StringCRC.h>

namespace Draoi {
namespace HexWorld {
namespace Testing {

inline NodeKindIds NeutralNodeKindIds()
{
    NodeKindIds ids;
    ids.corridor = Dia::Core::StringCRC("Draoi.Node.Corridor");
    ids.river    = Dia::Core::StringCRC("Draoi.Node.River");
    ids.hunting  = Dia::Core::StringCRC("Draoi.Node.Hunting");
    ids.resource = Dia::Core::StringCRC("Draoi.Node.Resource");
    return ids;
}

} // namespace Testing
} // namespace HexWorld
} // namespace Draoi
