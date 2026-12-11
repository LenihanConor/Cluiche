#pragma once

#include <string>

#include <DiaCore/Json/external/json/json.h>

namespace Dia::Attribute
{
    // Parse a JSON literal; returns a null value if the text does not parse.
    inline Json::Value ParseJsonLiteral(const std::string& text)
    {
        Json::Value out;
        Json::Reader reader;
        if (!reader.parse(text, out)) return Json::Value();
        return out;
    }
}
