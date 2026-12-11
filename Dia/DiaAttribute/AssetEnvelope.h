#pragma once

#include <cstdint>
#include <string>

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

    // Set `format` and `version` on an object root (a null root becomes an object).
    void WriteEnvelope(Json::Value& root, const char* format, int32_t version);

    // Deterministic text: `format` first, `version` second, other object keys sorted ascending
    // (recursively), arrays keep order, two-space indent, trailing newline, numbers rounded to
    // 9 significant digits. jsoncpp sorts keys itself, so this writer is hand-rolled.
    std::string SerialiseStable(const Json::Value& root);
}
