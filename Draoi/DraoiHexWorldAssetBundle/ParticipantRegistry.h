#pragma once

#include <vector>
#include <DiaCore/CRC/StringCRC.h>

namespace Draoi::HexWorld::AssetBundle
{
    class IWorldAssetParticipant;

    // Non-owning registry of participants keyed by Kind().
    class ParticipantRegistry
    {
    public:
        // False for null or a kind already registered (the first registration stays).
        bool Register(IWorldAssetParticipant* participant);
        IWorldAssetParticipant* Find(Dia::Core::StringCRC kind) const;

    private:
        std::vector<IWorldAssetParticipant*> mParticipants;
    };
}
