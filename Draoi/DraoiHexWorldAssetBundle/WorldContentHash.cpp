#include <DraoiHexWorldAssetBundle/WorldContentHash.h>
#include <DiaCore/Json/external/json/json.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <vector>

namespace Draoi::HexWorld::AssetBundle
{
    namespace
    {
        // Canonical rendering: null/true/false literals; signed and unsigned integers as plain
        // decimal integers; doubles via "%.17g" (round-trip); strings JSON-escaped (", \, control
        // characters as \b \f \n \r \t or \u00XX; all other bytes verbatim).
        void WriteString(const std::string& s, std::string& out)
        {
            out.push_back('"');
            for (const char ch : s)
            {
                const unsigned char c = static_cast<unsigned char>(ch);
                switch (c)
                {
                case '"':  out += "\\\""; break;
                case '\\': out += "\\\\"; break;
                case '\b': out += "\\b"; break;
                case '\f': out += "\\f"; break;
                case '\n': out += "\\n"; break;
                case '\r': out += "\\r"; break;
                case '\t': out += "\\t"; break;
                default:
                    if (c < 0x20)
                    {
                        char buf[8];
                        std::snprintf(buf, sizeof(buf), "\\u%04x", static_cast<unsigned>(c));
                        out += buf;
                    }
                    else
                    {
                        out.push_back(ch);
                    }
                }
            }
            out.push_back('"');
        }

        void WriteCanonical(const Json::Value& v, std::string& out)
        {
            switch (v.type())
            {
            case Json::nullValue:
                out += "null";
                break;
            case Json::intValue:
                out += std::to_string(v.asInt64());
                break;
            case Json::uintValue:
                out += std::to_string(v.asUInt64());
                break;
            case Json::realValue:
            {
                char buf[40];
                std::snprintf(buf, sizeof(buf), "%.17g", v.asDouble());
                out += buf;
                break;
            }
            case Json::stringValue:
                WriteString(v.asString(), out);
                break;
            case Json::booleanValue:
                out += v.asBool() ? "true" : "false";
                break;
            case Json::arrayValue:
            {
                out.push_back('[');
                for (Json::ArrayIndex i = 0; i < v.size(); ++i)
                {
                    if (i > 0) { out.push_back(','); }
                    WriteCanonical(v[i], out);
                }
                out.push_back(']');
                break;
            }
            case Json::objectValue:
            {
                std::vector<std::string> keys = v.getMemberNames();
                std::sort(keys.begin(), keys.end());
                out.push_back('{');
                bool first = true;
                for (const std::string& key : keys)
                {
                    if (!first) { out.push_back(','); }
                    first = false;
                    WriteString(key, out);
                    out.push_back(':');
                    WriteCanonical(v[key], out);
                }
                out.push_back('}');
                break;
            }
            }
        }
    }

    std::string WorldContentHash(const Json::Value& doc)
    {
        std::string text;
        WriteCanonical(doc, text);

        constexpr std::uint64_t kOffsetBasis = 0xcbf29ce484222325ull;
        constexpr std::uint64_t kPrime = 0x100000001b3ull;
        std::uint64_t hash = kOffsetBasis;
        for (const char ch : text)
        {
            hash ^= static_cast<std::uint8_t>(ch);
            hash *= kPrime;
        }

        char buf[17];
        std::snprintf(buf, sizeof(buf), "%016llx", static_cast<unsigned long long>(hash));
        return std::string(buf);
    }
}
