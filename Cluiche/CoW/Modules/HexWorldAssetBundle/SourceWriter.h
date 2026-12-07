#pragma once
#include <string>

namespace CoW {

// Save ids: 1-48 chars of a-z 0-9 _ only.
bool IsValidSaveId(const std::string& id);

// Builds "<sourceRoot>/Global/<folder>/<id><ext>" from WorldAssetKinds.
// kind: "weather" | "ecology" | "hydro" | "bake" | "startstate" | "bundle".
// Returns false (outPath untouched) for an invalid id, unknown kind or empty root.
bool BuildSaveTargetPath(const std::string& sourceRoot, const std::string& kind, const std::string& id, std::string& outPath);

class SourceWriter
{
};

} // namespace CoW
