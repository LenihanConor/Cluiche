#pragma once

#include <string>

namespace Json { class Value; }

namespace Draoi::HexWorld::AssetBundle
{
    // Content hash of a world document: FNV-1a 64-bit over canonical JSON text, returned as
    // 16 lower-case hex digits. Canonical text: object keys sorted ascending (recursively),
    // no whitespace, arrays keep order. Independent of source formatting and key order.
    std::string WorldContentHash(const Json::Value& doc);
}
