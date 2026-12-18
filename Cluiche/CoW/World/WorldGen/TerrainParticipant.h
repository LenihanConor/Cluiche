#pragma once
#include <DraoiHexWorldAssetBundle/IWorldAssetParticipant.h>

namespace CoW {

class WorldGenerationModule;

// Asset-bundle participant (kind "terrain") over a WorldGenerationModule. The module owns one and hands it out through
// IWorldAssetParticipantProvider; the module itself does not inherit the participant interface. SimPU thread only.
//
// Apply takes one of
//   { "baked": "<absolute .wld.json path>" }                      the baked world is imported (opens locked, announced)
//   { "preset": "<id>", "seed": <1..2^53>, "size": "Small|Standard|Large" }   preset shape + seed + size, then a Regenerate
// Anything else (non-object, both or neither key, unknown preset, bad size, seed 0 or above 2^53, unreadable file) is
// refused with a message and changes nothing: everything is validated before the session is touched.
//
// Capture reports how the current terrain can be reproduced:
//   { "source":"baked",  "id", "hash", "size" }    a locked imported world (id = file stem up to the first dot; empty when the
//                                                  import was by name), hash = world content hash
//   { "source":"preset", "preset", "seed", "size" } the session's parameters still equal the named preset (a preset that was
//                                                  applied counts at once, before its Regenerate has produced the world)
//   { "source":"edited" }                          a world exists but sliders / placements changed (or no preset ever applied)
//   { "source":"none" }                            no world and no preset pending
// There is no defaults pack for terrain.
class TerrainParticipant : public Draoi::HexWorld::AssetBundle::IWorldAssetParticipant
{
public:
    explicit TerrainParticipant(WorldGenerationModule& module) : mModule(module) {}

    Dia::Core::StringCRC Kind() const override;
    Dia::Core::StringCRC PackFormat() const override;
    bool Apply(const Json::Value& rawPart, Draoi::HexWorld::AssetBundle::ApplyReport& report) override;
    Json::Value Capture() const override;
    bool IsReady(uint32_t worldRevision) const override;

private:
    WorldGenerationModule& mModule;
};

} // namespace CoW
