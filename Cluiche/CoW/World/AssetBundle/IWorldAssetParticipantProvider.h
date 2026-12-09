#pragma once
#include <DiaCore/CRC/StringCRC.h>
#include <DraoiHexWorldAssetBundle/IWorldAssetParticipant.h>

namespace CoW {

// Implemented by modules that own asset-bundle participants (WorldGenerationModule, WeatherModule). HexWorldAssetBundleModule
// finds the module by name and asks it for the participant of a kind. Returns null when the module has none for that kind.
class IWorldAssetParticipantProvider
{
public:
    virtual ~IWorldAssetParticipantProvider() = default;
    virtual Draoi::HexWorld::AssetBundle::IWorldAssetParticipant* GetParticipant(Dia::Core::StringCRC kind) = 0;
};

} // namespace CoW
