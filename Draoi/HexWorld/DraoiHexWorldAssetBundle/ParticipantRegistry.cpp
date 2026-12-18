#include <DraoiHexWorldAssetBundle/ParticipantRegistry.h>
#include <DraoiHexWorldAssetBundle/IWorldAssetParticipant.h>

namespace Draoi::HexWorld::AssetBundle
{
    bool ParticipantRegistry::Register(IWorldAssetParticipant* participant)
    {
        if (participant == nullptr || Find(participant->Kind()) != nullptr)
        {
            return false;
        }
        mParticipants.push_back(participant);
        return true;
    }

    IWorldAssetParticipant* ParticipantRegistry::Find(Dia::Core::StringCRC kind) const
    {
        for (IWorldAssetParticipant* participant : mParticipants)
        {
            if (participant->Kind() == kind)
            {
                return participant;
            }
        }
        return nullptr;
    }
}
