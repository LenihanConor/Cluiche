#pragma once
#include <Modules/HexWorldAssetBundle/BundleLoader.h>
#include <Modules/HexWorldAssetBundle/WorldAssetKinds.h>

#include <string>

namespace CoW {

// Where start states live and what their envelope says: the "ecology start state" row of the kind table.
inline const HexWorldAssetBundle::AssetKind& StartStateKind()
{
    return *HexWorldAssetBundle::FindKindByName("ecology start state");
}
// Root-relative path of a start state file ("Global/<folder>/<id><extension>").
inline std::string StartStatePath(const std::string& id)
{
    const HexWorldAssetBundle::AssetKind& k = StartStateKind();
    return HexWorldAssetBundle::RootRelativeFolder(k) + "/" + id + k.match;
}

// What the start-state manager needs to know about the currently loaded terrain.
class ITerrainInfo
{
public:
    virtual ~ITerrainInfo() = default;
    virtual bool IsBaked() const = 0;
    // WorldContentHash of the loaded baked terrain document; ignored when not baked.
    virtual std::string ContentHash() const = 0;
    virtual uint32_t WorldRevision() const = 0;
};

struct StartStateSeams
{
    Draoi::HexWorld::AssetBundle::IBundleFileSource* files = nullptr;
    Draoi::HexWorld::AssetBundle::ParticipantRegistry* registry = nullptr;
    Draoi::HexWorld::AssetBundle::PartKinds kinds;
    ITerrainInfo* terrain = nullptr;
    BundleLogSink log;
};

// startstate.load / startstate.clear. Plain class: no bus, no module.
class StartStateManager
{
public:
    explicit StartStateManager(const StartStateSeams& seams);

    // Refuses (with a distinct reason in `error`) when: no participant, terrain not baked, participant not
    // ready, file or envelope bad, or the state's world hash differs from the loaded terrain.
    bool Load(const std::string& id, std::string& error);
    // Forgets the recorded id. Changes no cells (never calls a participant).
    void Clear();

    const std::string& CurrentStartState() const { return mCurrent; }

    // Baseline for unsaved detection: the participant's Capture() recorded right after a successful Load, a save
    // (MarkSaved) or a Clear. Null until one of those happened.
    // After a successful start-state save: the saved id becomes the loaded one and `capture` (the cumulative
    // edit set that was written) becomes the baseline unsaved detection compares against.
    void MarkSaved(const std::string& id, const Json::Value& capture);
    const Json::Value& AppliedCapture() const { return mApplied; }
    // After a bundle load applied (or skipped) its start state: forget any live-loaded id and record the participant's
    // current Capture() as the baseline, so cells painted afterwards count as unsaved.
    void ResetBaseline();

private:
    void Log(BundleLogLevel level, const std::string& text) const;
    static Json::Value CaptureOrNull(Draoi::HexWorld::AssetBundle::IWorldAssetParticipant& participant);

    StartStateSeams mSeams;
    std::string mCurrent;
    Json::Value mApplied;
};

} // namespace CoW
