#pragma once
#include <string>

namespace CoW {

// Receiver of a world's validation result (World Generation's cow.worldgen.validate {file}). HexWorldAssetBundleModule
// implements it (it sets the `validated` flag on the baked world's catalogue record); tests use a fake.
class IWorldValidatedReceiver
{
public:
    virtual ~IWorldValidatedReceiver() = default;
    // relPath is the validated file's path relative to its root (e.g. `WorldGen/Baked/<id>.wld.json`).
    // Returns false with the reason in `error` when the flag could not be recorded.
    virtual bool SetWorldValidated(const std::string& relPath, bool ok, std::string* error = nullptr) = 0;
};

} // namespace CoW
