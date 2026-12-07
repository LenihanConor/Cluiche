#include <DiaAttribute/AssetEnvelope.h>

#include <limits>

namespace Dia::Attribute
{
    namespace
    {
        EnvelopeResult Make(EnvelopeStatus status, int32_t fileVersion, const char* message)
        {
            EnvelopeResult r;
            r.status = status;
            r.fileVersion = fileVersion;
            r.message = message;
            return r;
        }
    }

    EnvelopeResult CheckEnvelope(const Json::Value& root, const EnvelopeSpec& spec)
    {
        if (!root.isObject() || !root.isMember("format") || !root["format"].isString())
            return Make(EnvelopeStatus::MissingFormat, 0, "envelope 'format' is missing or not a string");

        const Dia::Core::StringCRC found(root["format"].asCString());
        if (!(found == spec.format))
            return Make(EnvelopeStatus::WrongFormat, 0, "envelope 'format' does not match the expected format");

        if (!root.isMember("version"))
            return Make(EnvelopeStatus::MissingVersion, 0, "envelope 'version' is missing");

        // Only a true integer counts: a real (even 2.0), string, bool or null is rejected.
        const Json::Value& v = root["version"];
        if (!(v.type() == Json::intValue || v.type() == Json::uintValue))
            return Make(EnvelopeStatus::BadVersion, 0, "envelope 'version' must be an integer");
        if (!v.isInt())
            return Make(EnvelopeStatus::BadVersion, 0, "envelope 'version' is outside the 32-bit integer range");

        const int32_t version = v.asInt();
        if (version > spec.currentVersion)
            return Make(EnvelopeStatus::TooNew, version, "file version is newer than this build understands");
        if (version < spec.currentVersion)
            return Make(EnvelopeStatus::Older, version, "file version is older than the current version");
        return Make(EnvelopeStatus::Ok, version, "ok");
    }

    bool EnvelopeLoads(EnvelopeStatus status)
    {
        return status == EnvelopeStatus::Ok || status == EnvelopeStatus::Older;
    }
}
