#pragma once
#include <Modules/HexWorldAssetBundle/BundleLoader.h>
#include <Modules/HexWorldAssetBundle/WorldAssetKinds.h>

#include <string>
#include <vector>

namespace CoW {

enum class PackKind { Weather = 0, Ecology = 1, Hydro = 2 };
constexpr size_t kPackKindCount = 3;

struct PackKindInfo
{
    const char* name;        // command argument, log text and the kind-table system name
};

// Pack kind names only: the folder, extension and envelope format id of each pack kind come from the single
// kind table (WorldAssetKinds.h), looked up through PackKindRow.
inline constexpr PackKindInfo kPackKindTable[kPackKindCount] = {
    { "weather" },
    { "ecology" },
    { "hydro"   },
};

// The kind-table row of a pack kind (folder under Global/, extension, format id). Never null for a valid kind.
inline const HexWorldAssetBundle::AssetKind& PackKindRow(PackKind kind)
{
    return *HexWorldAssetBundle::FindPackKindBySystem(kPackKindTable[static_cast<size_t>(kind)].name);
}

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

    // The participant's current Capture() (= ParameterFile::ToJson(Diff)). False with error when there is no participant
    // or Capture throws.
    bool Capture(PackKind kind, Json::Value& out, std::string& error) const;
    // After a successful save: the saved id becomes the loaded pack and `capture` the applied baseline (not unsaved).
    void MarkSaved(PackKind kind, const std::string& id, const Json::Value& capture);
    // After a bundle load applied this kind: forget any live-loaded pack id and record the participant's current
    // Capture() as the baseline, so an edit made afterwards counts as unsaved.
    void ResetBaseline(PackKind kind);
    // Capture() recorded right after the loaded pack (or defaults) was applied or saved; the baseline for unsaved detection.
    const Json::Value& AppliedCapture(PackKind kind) const { return mApplied[static_cast<size_t>(kind)]; }
    // `basedOn` of the loaded pack file (empty when none or absent); differs from the live basedOn when the pack is stale.
    const std::string& LoadedBasedOn(PackKind kind) const { return mLoadedBasedOn[static_cast<size_t>(kind)]; }

private:
    Dia::Core::StringCRC KindCrc(PackKind kind) const;
    Draoi::HexWorld::AssetBundle::IWorldAssetParticipant* Participant(PackKind kind) const;
    bool ApplyDoc(PackKind kind, const Json::Value& doc, const char* what, std::string& error);
    void Log(BundleLogLevel level, const std::string& text) const;

    PackManagerSeams mSeams;
    void RecordApplied(PackKind kind, const std::string& loadedBasedOn);

    std::string mCurrent[kPackKindCount];
    Json::Value mApplied[kPackKindCount];
    std::string mLoadedBasedOn[kPackKindCount];
};

} // namespace CoW
