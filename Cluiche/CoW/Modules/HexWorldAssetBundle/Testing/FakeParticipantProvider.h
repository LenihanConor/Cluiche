#pragma once
#include <Shared/HexWorldAssetBundle/IWorldAssetParticipantProvider.h>
#include <DraoiHexWorldAssetBundle/IWorldAssetParticipant.h>

#include <map>

namespace CoW::Testing {

// Test double: hands out participants by kind; returns null for kinds it does not hold.
class FakeParticipantProvider : public IWorldAssetParticipantProvider
{
public:
    void Add(Draoi::HexWorld::AssetBundle::IWorldAssetParticipant* participant)
    {
        mByKind[participant->Kind().Value()] = participant;
    }

    Draoi::HexWorld::AssetBundle::IWorldAssetParticipant* GetParticipant(Dia::Core::StringCRC kind) override
    {
        auto it = mByKind.find(kind.Value());
        return it == mByKind.end() ? nullptr : it->second;
    }

private:
    std::map<uint32_t, Draoi::HexWorld::AssetBundle::IWorldAssetParticipant*> mByKind;
};

} // namespace CoW::Testing
