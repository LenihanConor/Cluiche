// The hydrology parameter sidecar at run time: ParameterFile (strict load, packs, strict Set, Reload) + the
// ParamBinding<HydrologyParameters> that snapshots it once per step. No compiled defaults and no fallback: a fault leaves
// the store unloaded and the caller fails the stage. Mirrors WeatherParameterStore (minus the preset-pack slot).
// Spec: docs/specs/applications/cow/systems/draoihexworldhydrology/hydrology-module.md (Parameters; ACs 47-52)
#pragma once

#include <DiaAttribute/IMapKeySource.h>
#include <DiaAttribute/ParamBinding.h>
#include <DiaAttribute/ParameterFile.h>
#include <DiaCore/Json/external/json/json.h>
#include <DraoiHexWorldHydrology/HydrologyParameters.h>
#include <World/Hydrology/HydrologySidecarSource.h>

#include <stdint.h>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace CoW {
namespace Hydrology {

class HydrologyParameterStore
{
public:
    HydrologyParameterStore();
    ~HydrologyParameterStore();

    // Packs applied (ApplyPack, in order) after every Load and Reload. Copied.
    void SetActivePacks(const std::vector<Json::Value>& packs) { mPacks = packs; }

    // Strict: read the source, load against the registry's biome ids, apply the packs, bind and resolve. Any fault returns
    // false, names the key in `err` and leaves the store unloaded. Source and registry are borrowed and must outlive the
    // store's use (Reload reads the source again).
    bool Load(IHydrologySidecarSource& source, const Draoi::HexWorld::BiomeRegistry& registry, ParamError& err);
    bool IsLoaded() const { return mLoaded; }
    // The live ParameterFile (null until loaded). Replaced by a Load, never by Reload/Set. Read access only.
    Dia::Attribute::ParameterFile* File() { return mLoaded ? mFile.get() : nullptr; }

    void Snapshot(Draoi::HexWorld::Hydrology::HydrologyParameters& out) const;
    uint64_t Hash() const;

    // Validates a set against the current values without changing them (the stage's queue-time check).
    bool CheckSet(const char* dottedKey, const Json::Value& value, ParamError& err);
    // Strict, atomic. Applied values are visible to the next Snapshot.
    bool Set(const char* dottedKey, const Json::Value& value, ParamError& err);
    // Lenient pack, atomic (ParameterFile::ApplyPack). `warnings` (optional) gets one "<key>: <reason>" per warning.
    bool ApplyPack(const Json::Value& pack, std::vector<std::string>* warnings, ParamError& err);
    // Re-reads the source and reloads with the active packs. A failure changes nothing.
    bool Reload(ParamError& err);
    // Reads the source and reports, without changing the live file, which init-only keys a Reload would change (the ones
    // that would be stored and deferred to the next world). false + err when the sidecar is unreadable or invalid, as Reload.
    bool PreviewReload(std::vector<std::string>& deferredKeys, ParamError& err);
    // Init-only keys (HydrologyParameterRules) whose stored value the latest successful ApplyPack or Reload changed: they take
    // effect at the next Initialise. Cleared at the start of every ApplyPack, Reload and Load.
    const std::vector<std::string>& LastDeferredKeys() const { return mDeferred; }

private:
    class RegistryKeys : public Dia::Attribute::IMapKeySource
    {
    public:
        void Build(const Draoi::HexWorld::BiomeRegistry& registry);
        bool GetKeys(const char* keyRef, Dia::Attribute::MapKeys& out) const override;
    private:
        std::vector<Dia::Core::StringCRC> mIds;
        std::vector<std::string> mNames;
        std::vector<const char*> mNamePtrs;
    };

    static void Copy(const Dia::Attribute::ParamError& from, ParamError& to);
    bool Bind(Dia::Attribute::ParamBinding<Draoi::HexWorld::Hydrology::HydrologyParameters>& binding,
              const Dia::Attribute::ParameterFile& file, ParamError& err) const;
    // (key, value) of every init-only key in the live file, schema order.
    std::vector<std::pair<std::string, float>> InitOnlyValues() const;
    void CollectDeferred(const std::vector<std::pair<std::string, float>>& before);
    bool LoadInto(Dia::Attribute::ParameterFile& file, const std::string& text, ParamError& err);

    RegistryKeys mKeys;   // declared before the files: they keep a pointer to it
    std::unique_ptr<Dia::Attribute::ParameterFile> mFile;
    std::unique_ptr<Dia::Attribute::ParameterFile> mProbe;   // mirrors mFile; CheckSet sets and reverts on it
    std::unique_ptr<Dia::Attribute::ParamBinding<Draoi::HexWorld::Hydrology::HydrologyParameters>> mBinding;
    std::string mText;   // the sidecar text the live file was last loaded from
    IHydrologySidecarSource* mSource = nullptr;
    const Draoi::HexWorld::BiomeRegistry* mRegistry = nullptr;
    std::vector<Json::Value> mPacks;
    std::vector<std::string> mDeferred;
    bool mLoaded = false;
};

} // namespace Hydrology
} // namespace CoW
