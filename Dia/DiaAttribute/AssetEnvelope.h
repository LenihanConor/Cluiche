#pragma once

#include <cstdint>

#include <DiaCore/CRC/StringCRC.h>
#include <DiaCore/Json/external/json/json.h>

namespace Dia::Attribute
{
    // What a loader expects of a file envelope: the format id and the newest version it understands.
    struct EnvelopeSpec
    {
        Dia::Core::StringCRC format;
        int32_t              currentVersion = 1;
    };

    enum class EnvelopeStatus
    {
        Ok,
        Older,
        TooNew,
        MissingFormat,
        WrongFormat,
        MissingVersion,
        BadVersion
    };

    struct EnvelopeResult
    {
        EnvelopeStatus status = EnvelopeStatus::MissingFormat;
        int32_t        fileVersion = 0;     // valid for Ok, Older and TooNew
        const char*    message = "";        // static string, never freed
    };

    // Classify the envelope keys `format` and `version` of a document root. Pure; never logs.
    EnvelopeResult CheckEnvelope(const Json::Value& root, const EnvelopeSpec& spec);

    // True only when the document may be loaded (current or older version).
    bool EnvelopeLoads(EnvelopeStatus status);
}
