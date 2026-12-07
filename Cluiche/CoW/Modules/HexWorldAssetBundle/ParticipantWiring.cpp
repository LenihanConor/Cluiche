#include "Modules/HexWorldAssetBundle/ParticipantWiring.h"

namespace CoW {

void ParticipantWiring::Register(const BundleModuleConfig& config, const Resolver& resolver)
{
    for (const BundleParticipantEntry& entry : config.participants)
    {
        IWorldAssetParticipantProvider* provider = resolver ? resolver(entry.module) : nullptr;
        Draoi::HexWorld::AssetBundle::IWorldAssetParticipant* participant =
            provider ? provider->GetParticipant(Dia::Core::StringCRC(entry.kind.c_str())) : nullptr;
        if (participant == nullptr)
        {
            mAbsent.push_back(entry.kind);
            continue;
        }
        if (mRegistry.Register(participant)) { mPresent.push_back(entry.kind); }
        else { mRefused.push_back(entry.kind); }
    }
}

} // namespace CoW
