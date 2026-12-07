#pragma once
#include <Modules/HexWorldAssetBundle/BundleLoader.h>

#include <string>

namespace CoW {

// Where start states live and what their envelope says.
// TODO(F4 row 12): replaced by the AssetLocator kind table
inline constexpr const char* kStartStateFolder = "Global/Ecology/StartStates";
inline constexpr const char* kStartStateExtension = ".ecostate.json";
inline constexpr const char* kStartStateFormat = "cow.ecology_start";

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

private:
    void Log(BundleLogLevel level, const std::string& text) const;

    StartStateSeams mSeams;
    std::string mCurrent;
};

} // namespace CoW
