#include "Modules/HexWorldAssetBundle/ParticipantWiring.h"

#include <DiaObservation/Log/DiaLog.h>

namespace CoW {

namespace {
    Draoi::HexWorld::AssetBundle::IWorldAssetParticipant* Resolve(const BundleParticipantEntry& entry,
                                                                  const ParticipantWiring::Resolver& resolver)
    {
        IWorldAssetParticipantProvider* provider = resolver ? resolver(entry.module) : nullptr;
        return provider ? provider->GetParticipant(Dia::Core::StringCRC(entry.kind.c_str())) : nullptr;
    }
}

void ParticipantWiring::Clear()
{
    mRegistry.Clear();
    mResolved.clear();
    mPresent.clear();
    mAbsent.clear();
    mRefused.clear();
}

void ParticipantWiring::Register(const BundleModuleConfig& config, const Resolver& resolver)
{
    Clear();
    for (const BundleParticipantEntry& entry : config.participants)
    {
        Draoi::HexWorld::AssetBundle::IWorldAssetParticipant* participant = Resolve(entry, resolver);
        mResolved.push_back(participant);
        if (participant == nullptr)
        {
            mAbsent.push_back(entry.kind);
            continue;
        }
        if (mRegistry.Register(participant)) { mPresent.push_back(entry.kind); }
        else
        {
            mRefused.push_back(entry.kind);
            DIA_LOG_WARNING("WAS", "WAS: participant registration refused for kind '%s' (module '%s')", entry.kind.c_str(), entry.module.c_str());
        }
    }
}

bool ParticipantWiring::IsCurrent(const BundleModuleConfig& config, const Resolver& resolver) const
{
    if (mResolved.size() != config.participants.size()) return false;
    for (size_t i = 0; i < config.participants.size(); ++i)
    {
        if (Resolve(config.participants[i], resolver) != mResolved[i]) return false;
    }
    return true;
}

} // namespace CoW
