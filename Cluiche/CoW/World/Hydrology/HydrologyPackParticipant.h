#pragma once
#include <DraoiHexWorldAssetBundle/IWorldAssetParticipant.h>

namespace CoW {

class HydrologyModule;

// Asset-bundle participant (kind "hydro") over a HydrologyModule's parameter store. The module owns one and hands it out
// through IWorldAssetParticipantProvider; the module itself does not inherit the participant interface. SimPU thread only.
//
// Apply takes a hydrology parameter pack (envelope `draoi.hydro_params` plus dotted keys) and applies it through
// HydrologyStage::ApplyPack: lenient and atomic. An unknown key is dropped and an out-of-range value clamped (a warning each),
// a stale `basedOn` adds one warning; a wrong `format`, a non-object pack, a constraint failure or an unloaded store refuses
// the WHOLE pack (false + message, nothing changed). Init-only keys are accepted and stored: they take effect at the next
// Initialise and the stage logs one deferred-keys Warning. The pack lands on the live store at once, so Capture right after
// Apply shows it; the step latches its parameters at Capture. Packs merge: a second Apply overrides only the keys it names.
// Capture returns the live parameters as a diff pack (envelope + basedOn + values that differ from the sidecar defaults).
class HydrologyPackParticipant : public Draoi::HexWorld::AssetBundle::IWorldAssetParticipant
{
public:
    explicit HydrologyPackParticipant(HydrologyModule& module) : mModule(module) {}

    Dia::Core::StringCRC Kind() const override;
    Dia::Core::StringCRC PackFormat() const override;
    bool Apply(const Json::Value& rawPart, Draoi::HexWorld::AssetBundle::ApplyReport& report) override;
    Json::Value Capture() const override;
    bool IsReady(uint32_t worldRevision) const override;

private:
    HydrologyModule& mModule;
};

} // namespace CoW
