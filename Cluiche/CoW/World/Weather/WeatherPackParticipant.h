#pragma once
#include <DraoiHexWorldAssetBundle/IWorldAssetParticipant.h>

namespace CoW {

class WeatherModule;

// Asset-bundle participant (kind "weather") over a WeatherModule's parameter store. The module owns one and hands it out
// through IWorldAssetParticipantProvider; the module itself does not inherit the participant interface. SimPU thread only.
//
// Apply takes a weather parameter pack, a sparse document of the sidecar's own format (envelope plus dotted keys), and
// applies it with ParameterFile::ApplyPack semantics, lenient and atomic: an unknown key is dropped and an out-of-range value
// clamped (each with a warning in the report), a stale `basedOn` adds exactly one warning, and a wrong `format`, a non-object
// pack, a constraint failure or an unloaded store refuses the WHOLE pack (false + message, nothing changed).
// The pack is applied to the live store at once, not queued, so Capture right after Apply shows it. The weekly step latches
// its parameters at Capture, so a change lands at the next step; a pack applied before a world is announced is the one the
// spin-up snapshot and the later steps use (the sidecar is not read again). Packs merge onto the current values: a second
// Apply overrides the keys it names and leaves the others.
// Capture returns the live parameters as a diff pack (envelope + basedOn + only values that differ from the sidecar defaults).
// There is no defaults file: the sidecar carries the defaults.
class WeatherPackParticipant : public Draoi::HexWorld::AssetBundle::IWorldAssetParticipant
{
public:
    explicit WeatherPackParticipant(WeatherModule& module) : mModule(module) {}

    Dia::Core::StringCRC Kind() const override;
    // The sidecar's `for` (a pack's `format` must equal it).
    Dia::Core::StringCRC PackFormat() const override;
    bool Apply(const Json::Value& rawPart, Draoi::HexWorld::AssetBundle::ApplyReport& report) override;
    Json::Value Capture() const override;
    bool IsReady(uint32_t worldRevision) const override;

private:
    WeatherModule& mModule;
};

} // namespace CoW
