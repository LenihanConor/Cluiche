// BakedWorld and IBakedWorldSource: how a game hands a baked world to the runner. No bundle or envelope type.
#pragma once

#include <DraoiHexWorldSimRunner/WorldSimTrace.h>

#include <DiaCore/CRC/StringCRC.h>
#include <DiaCore/Strings/String256.h>
#include <DiaCore/Strings/String64.h>

#include <cstdint>
#include <memory>

namespace Draoi::HexWorld::SimRunner
{
    struct WorldSourceError
    {
        Dia::Core::Containers::String256 message;
    };

    // Plain struct. `terrain` is an owning handle the adapter understands (it may downcast); the runner only needs
    // IWorldView to build WorldInfo. An empty terrain (null) is an invalid world.
    struct BakedWorld
    {
        Dia::Core::StringCRC             id;
        Dia::Core::Containers::String64  name;
        uint32_t                         size = 0;
        uint64_t                         hash = 0;      // content hash of the bake
        std::unique_ptr<IWorldView>      terrain;
    };

    class IBakedWorldSource
    {
    public:
        virtual ~IBakedWorldSource() = default;
        // Returns false (with the reason in err) when the world cannot be loaded. `out` is only meaningful on true.
        virtual bool Load(Dia::Core::StringCRC worldId, BakedWorld& out, WorldSourceError& err) = 0;
    };
}
