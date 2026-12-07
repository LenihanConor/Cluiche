#pragma once
#include <Modules/HexWorldAssetBundle/SessionHint.h>

#include <string>

namespace CoW {

// Which bundle to load first: fresh session hint > stage `world_bundle` > nothing.
class InitialBundlePicker
{
public:
    // `stageWorldBundle` is the .diastage config value ("@default" = defaultWorld, empty = none).
    // `defaultWorld` is cow.diagame config.default_world, supplied by the module.
    // Returns the bundle id, or an empty string for "load nothing".
    static std::string Pick(SessionHint& hint, const std::string& stageWorldBundle, const std::string& defaultWorld);
};

} // namespace CoW
