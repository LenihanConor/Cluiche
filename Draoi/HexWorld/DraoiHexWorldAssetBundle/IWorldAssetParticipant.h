#pragma once

#include <cstdint>
#include <string>
#include <vector>
#include <DiaCore/CRC/StringCRC.h>
#include <DiaCore/Json/external/json/json.h>

namespace Draoi::HexWorld::AssetBundle
{
    // Collects non-fatal warnings and a refusal message while a participant applies a part.
    struct ApplyReport
    {
        std::vector<std::string> mWarnings;
        std::string              mError;

        void AddWarning(const char* message) { mWarnings.emplace_back(message); }
        void SetError(const char* message)   { mError = message; }
    };

    // A world system that takes part in asset-bundle apply/capture. Drivers own the participants;
    // the registry holds non-owning pointers.
    class IWorldAssetParticipant
    {
    public:
        virtual ~IWorldAssetParticipant() = default;

        virtual Dia::Core::StringCRC Kind() const = 0;
        // Zero StringCRC for terrain and start state (no pack format).
        virtual Dia::Core::StringCRC PackFormat() const = 0;
        // Takes the raw sparse pack or part. No initialisation happens here.
        virtual bool Apply(const Json::Value& rawPart, ApplyReport& report) = 0;
        virtual Json::Value Capture() const = 0;
        virtual bool IsReady(uint32_t worldRevision) const = 0;
    };
}
