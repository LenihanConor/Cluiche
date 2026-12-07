#pragma once

#include <DraoiHexWorldAssetBundle/CheckBundle.h>
#include <DraoiHexWorldAssetBundle/IWorldAssetParticipant.h>
#include <DiaCore/CRC/StringCRC.h>
#include <DiaCore/Json/external/json/json.h>

#include <string>
#include <vector>

namespace Draoi::HexWorld::AssetBundle
{
    // One part to hand to one participant. Parts that already live in the CheckBundleResult are
    // referenced by `part` (the result must outlive the plan). A preset terrain object is built here and
    // held in `ownedPart` (`part` stays null); use Get() so both cases read the same.
    struct HandOutEntry
    {
        Dia::Core::StringCRC   kind;
        IWorldAssetParticipant* participant = nullptr;
        const Json::Value*     part = nullptr;
        Json::Value            ownedPart;
        std::string            label;

        const Json::Value& Get() const { return part ? *part : ownedPart; }
    };

    struct BundleHandOutPlan
    {
        bool                      ok = false;
        std::vector<std::string>  errors;
        std::vector<HandOutEntry> entries;           // weather, ecology, hydro, terrain, start state
        std::vector<std::string>  skippedWarnings;   // one per part whose participant is missing
        std::vector<std::string>  skippedLabels;
    };

    // Pure: resolves participants and orders parts. Never calls Apply. Applying order across steps,
    // snapshot, rollback and terrain timing belong to the caller. A missing terrain participant fails.
    BundleHandOutPlan BuildHandOutPlan(const CheckBundleResult& checked, const ParticipantRegistry& registry,
                                       const PartKinds& kinds);

    bool ApplyEntry(const HandOutEntry& entry, ApplyReport& report);
}
