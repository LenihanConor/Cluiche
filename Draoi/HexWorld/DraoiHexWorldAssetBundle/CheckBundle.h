#pragma once

#include <DraoiHexWorldAssetBundle/WorldBundleSpec.h>
#include <DiaCore/CRC/StringCRC.h>
#include <DiaCore/Json/external/json/json.h>

#include <cstdint>
#include <string>
#include <vector>

namespace Draoi::HexWorld::AssetBundle
{
    class ParticipantRegistry;

    // Seam over file access. The library never opens a path itself.
    class IBundleFileSource
    {
    public:
        virtual ~IBundleFileSource() = default;
        virtual bool Read(const std::string& path, std::string& text) = 0;
        virtual std::vector<std::string> List(const std::string& folder) = 0;
    };

    // Participant kinds the caller maps onto bundle parts, so the library names no game participant.
    struct PartKinds
    {
        Dia::Core::StringCRC terrain;
        Dia::Core::StringCRC weather;
        Dia::Core::StringCRC ecology;
        Dia::Core::StringCRC hydro;
        Dia::Core::StringCRC startState;
        int32_t              packVersion = 1;   // newest parameter-pack envelope version understood
    };

    struct CheckBundleResult
    {
        bool                     ok = false;
        std::vector<std::string> errors;
        std::vector<std::string> warnings;
        WorldBundleSpec          spec;

        Json::Value terrainJson;      // baked terrain document; null for preset terrain
        Json::Value weatherJson;
        Json::Value ecologyJson;
        Json::Value hydroJson;
        Json::Value startStateJson;
        bool        hasWeather = false;
        bool        hasEcology = false;
        bool        hasHydro = false;
        bool        hasStartState = false;
        bool        startStateDropped = false;
        std::string weatherBasedOn;   // empty when absent or not a string
        std::string ecologyBasedOn;
        std::string hydroBasedOn;
    };

    // Prepare step: read, envelope- and format-check, hash-check. Never calls a participant's Apply.
    // Part paths in the spec are passed to the file source as written (relative to the source root,
    // not to bundleFolder); only the bundle file itself is `<bundleFolder>/<bundleId>.cowworld`.
    CheckBundleResult CheckBundle(IBundleFileSource& files, const std::string& bundleId,
                                  const ParticipantRegistry& registry, const PartKinds& kinds,
                                  const std::string& bundleFolder);
}
