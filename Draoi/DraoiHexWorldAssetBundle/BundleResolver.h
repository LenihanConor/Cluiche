#pragma once

#include <DraoiHexWorldAssetBundle/WorldBundleSpec.h>

#include <string>

namespace Json { class Value; }

namespace Draoi::HexWorld::AssetBundle
{
    // Parse and validate `.cowworld` text. Pure: never opens files, never logs.
    // Any envelope status other than Ok/Older is a rejection.
    BundleParseResult ParseWorldBundle(const std::string& text);

    // Serialise a spec back to a document (envelope included). Pair with
    // Dia::Attribute::SerialiseStable; the output re-parses to an equal spec.
    Json::Value ToJson(const WorldBundleSpec& spec);
}
