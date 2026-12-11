#include <DiaAttribute/AssetEnvelope.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>
#include <vector>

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

        // An embedded NUL would be truncated by the C-string CRC and could alias a real format id.
        const std::string formatText = root["format"].asString();
        if (formatText.find('\0') != std::string::npos)
            return Make(EnvelopeStatus::WrongFormat, 0, "envelope 'format' does not match the expected format");

        const Dia::Core::StringCRC found(formatText.c_str());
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

    void WriteEnvelope(Json::Value& root, const char* format, int32_t version)
    {
        if (!root.isObject())
            root = Json::Value(Json::objectValue);
        root["format"] = format ? format : "";
        root["version"] = version;
    }

    namespace
    {
        void AppendString(std::string& out, const std::string& s)
        {
            out += '"';
            for (const unsigned char c : s)
            {
                switch (c)
                {
                case '"': out += "\\\""; break;
                case '\\': out += "\\\\"; break;
                case '\n': out += "\\n"; break;
                case '\r': out += "\\r"; break;
                case '\t': out += "\\t"; break;
                case '\b': out += "\\b"; break;
                case '\f': out += "\\f"; break;
                default:
                    if (c < 0x20)
                    {
                        char buf[8];
                        std::snprintf(buf, sizeof(buf), "\\u%04x", c);
                        out += buf;
                    }
                    else
                        out += static_cast<char>(c);
                }
            }
            out += '"';
        }

        void AppendReal(std::string& out, double d)
        {
            if (!std::isfinite(d)) { out += "null"; return; }
            char buf[40];
            std::snprintf(buf, sizeof(buf), "%.9g", d);
            out += buf;
        }

        void Indent(std::string& out, int depth) { out.append(static_cast<size_t>(depth) * 2, ' '); }

        void Emit(std::string& out, const Json::Value& v, int depth, bool topLevel)
        {
            switch (v.type())
            {
            case Json::nullValue:    out += "null"; break;
            case Json::intValue:     out += std::to_string(v.asInt64()); break;
            case Json::uintValue:    out += std::to_string(v.asUInt64()); break;
            case Json::realValue:    AppendReal(out, v.asDouble()); break;
            case Json::stringValue:  AppendString(out, v.asString()); break;
            case Json::booleanValue: out += v.asBool() ? "true" : "false"; break;
            case Json::arrayValue:
            {
                if (v.empty()) { out += "[]"; break; }
                out += "[\n";
                for (Json::ArrayIndex i = 0; i < v.size(); ++i)
                {
                    Indent(out, depth + 1);
                    Emit(out, v[i], depth + 1, false);
                    out += (i + 1 < v.size()) ? ",\n" : "\n";
                }
                Indent(out, depth);
                out += "]";
                break;
            }
            case Json::objectValue:
            {
                if (v.empty()) { out += "{}"; break; }
                std::vector<std::string> keys = v.getMemberNames();
                std::sort(keys.begin(), keys.end());
                if (topLevel)
                {
                    // Envelope keys lead the document, in this order, when present.
                    std::stable_partition(keys.begin(), keys.end(), [](const std::string& k) { return k == "version"; });
                    std::stable_partition(keys.begin(), keys.end(), [](const std::string& k) { return k == "format"; });
                }
                out += "{\n";
                for (size_t i = 0; i < keys.size(); ++i)
                {
                    Indent(out, depth + 1);
                    AppendString(out, keys[i]);
                    out += ": ";
                    Emit(out, v[keys[i]], depth + 1, false);
                    out += (i + 1 < keys.size()) ? ",\n" : "\n";
                }
                Indent(out, depth);
                out += "}";
                break;
            }
            }
        }
    }

    std::string SerialiseStable(const Json::Value& root)
    {
        std::string out;
        Emit(out, root, 0, true);
        out += '\n';
        return out;
    }
}
