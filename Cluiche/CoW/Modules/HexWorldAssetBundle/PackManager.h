#pragma once
#include <Modules/HexWorldAssetBundle/BundleLoader.h>

#include <string>
#include <vector>

namespace CoW {

enum class PackKind { Weather = 0, Ecology = 1, Hydro = 2 };
constexpr size_t kPackKindCount = 3;

struct PackKindInfo
{
    const char* name;        // command argument and log text
    const char* folder;      // file-source folder, no trailing slash
    const char* extension;   // including the leading dot
    const char* formatId;    // envelope format of the sparse pack (sidecar `for`)
};

// One named constants block for pack folders, extensions and format ids.
// TODO(F4 row 12): replaced by the AssetLocator kind table
inline constexpr PackKindInfo kPackKindTable[kPackKindCount] = {
    { "weather", "Global/Weather/Packs",   ".weather.json", "cow.weather_params" },
    { "ecology", "Global/Ecology/Packs",   ".ecology.json", "cow.ecology_params" },
    { "hydro",   "Global/Hydrology/Packs", ".hydro.json",   "cow.hydro_params"   },
};

struct PackListEntry
{
    std::string id;
    std::string displayName;
    // Staleness (basedOn vs the sidecar hash) is only known when the pack is applied, so a listing
    // never reports it: stale is false and staleKnown is false.
    bool stale = false;
    bool staleKnown = false;
};

struct PackManagerSeams
{
    Draoi::HexWorld::AssetBundle::IBundleFileSource* files = nullptr;
    Draoi::HexWorld::AssetBundle::ParticipantRegistry* registry = nullptr;
    Draoi::HexWorld::AssetBundle::PartKinds kinds;
    BundleLogSink log;
};

// Single-pack live load / clear for weather, ecology and hydro. Plain class: no bus, no module.
class PackManager
{
public:
    explicit PackManager(const PackManagerSeams& seams);

    // Header-only listing, sorted by id. Packs whose envelope does not load are skipped with a Warning.
    std::vector<PackListEntry> List(PackKind kind);
    // Read, envelope-check, then Apply live (no initialisation). Success makes the kind's status custom.
    bool Load(PackKind kind, const std::string& id, std::string& error);
    // Applies an empty sparse pack (envelope only) so the defaults return; forgets the current pack.
    bool Clear(PackKind kind, std::string& error);

    // Id of the pack loaded for the kind; empty when none.
    const std::string& CurrentPack(PackKind kind) const { return mCurrent[static_cast<size_t>(kind)]; }
    // "custom" while any kind has a pack loaded, otherwise empty.
    std::string StatusText() const;

private:
    Dia::Core::StringCRC KindCrc(PackKind kind) const;
    Draoi::HexWorld::AssetBundle::IWorldAssetParticipant* Participant(PackKind kind) const;
    bool ApplyDoc(PackKind kind, const Json::Value& doc, const char* what, std::string& error);
    void Log(BundleLogLevel level, const std::string& text) const;

    PackManagerSeams mSeams;
    std::string mCurrent[kPackKindCount];
};

} // namespace CoW
