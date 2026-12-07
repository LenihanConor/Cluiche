#include "DiagameEditor.h"
#include "pch.h"

#include <DiaCore/Json/external/json/json.h>

#include <cstdio>
#include <vector>

namespace CoW {

namespace {

struct Member
{
    std::string key;   // raw text between the quotes
    size_t keyStart;   // position of the opening quote
    size_t valStart;
    size_t valEnd;     // one past the value
};

class Scanner
{
public:
    explicit Scanner(const std::string& s) : mS(s) {}

    void SkipWs(size_t& p) const
    {
        while (p < mS.size() && (mS[p] == ' ' || mS[p] == '\t' || mS[p] == '\r' || mS[p] == '\n')) ++p;
    }

    // p at opening quote; on success p is one past the closing quote.
    bool String(size_t& p, std::string* raw = nullptr) const
    {
        if (p >= mS.size() || mS[p] != '"') return false;
        size_t i = p + 1;
        while (i < mS.size())
        {
            const char c = mS[i];
            if (c == '\\') { i += 2; continue; }
            if (c == '"')
            {
                if (raw) *raw = mS.substr(p + 1, i - p - 1);
                p = i + 1;
                return true;
            }
            if (static_cast<unsigned char>(c) < 0x20) return false;
            ++i;
        }
        return false;
    }

    // Strict structural skip of one value. p at first non-ws char of the value.
    bool Value(size_t& p, int depth = 0) const
    {
        if (depth > 64 || p >= mS.size()) return false;
        const char c = mS[p];
        if (c == '"') return String(p);
        if (c == '{') return Object(p, nullptr, depth + 1);
        if (c == '[') return Array(p, depth + 1);
        const size_t start = p;
        while (p < mS.size() && std::string(",}] \t\r\n").find(mS[p]) == std::string::npos) ++p;
        return p > start;
    }

    // p at '{'; on success p is one past '}'. Optionally collects the members.
    bool Object(size_t& p, std::vector<Member>* members, int depth = 0) const
    {
        if (p >= mS.size() || mS[p] != '{') return false;
        ++p;
        SkipWs(p);
        if (p < mS.size() && mS[p] == '}') { ++p; return true; }
        for (;;)
        {
            SkipWs(p);
            Member m;
            m.keyStart = p;
            if (!String(p, &m.key)) return false;
            SkipWs(p);
            if (p >= mS.size() || mS[p] != ':') return false;
            ++p;
            SkipWs(p);
            m.valStart = p;
            if (!Value(p, depth)) return false;
            m.valEnd = p;
            if (members) members->push_back(m);
            SkipWs(p);
            if (p >= mS.size()) return false;
            if (mS[p] == ',') { ++p; continue; }
            if (mS[p] == '}') { ++p; return true; }
            return false;
        }
    }

    bool Array(size_t& p, int depth) const
    {
        if (p >= mS.size() || mS[p] != '[') return false;
        ++p;
        SkipWs(p);
        if (p < mS.size() && mS[p] == ']') { ++p; return true; }
        for (;;)
        {
            SkipWs(p);
            if (!Value(p, depth)) return false;
            SkipWs(p);
            if (p >= mS.size()) return false;
            if (mS[p] == ',') { ++p; continue; }
            if (mS[p] == ']') { ++p; return true; }
            return false;
        }
    }

private:
    const std::string& mS;
};

std::string EscapeJson(const std::string& s)
{
    std::string out = "\"";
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
            {
                out += static_cast<char>(c);
            }
        }
    }
    return out + "\"";
}

bool Refuse(std::string& error, const char* msg)
{
    error = msg;
    return false;
}

} // namespace

bool DiagameEditor::SetDefaultWorld(const std::string& text, const std::string& bundleId,
                                    std::string& outText, std::string& error)
{
    Json::Value original;
    {
        Json::Reader reader;
        if (!reader.parse(text, original)) return Refuse(error, "cow.diagame is not valid JSON");
    }

    const Scanner scan(text);
    size_t p = 0;
    scan.SkipWs(p);
    std::vector<Member> top;
    if (!scan.Object(p, &top)) return Refuse(error, "cow.diagame is not a well-formed JSON object (trailing comma or unsupported syntax)");
    scan.SkipWs(p);
    if (p != text.size()) return Refuse(error, "cow.diagame has content after the root object");

    const Member* config = nullptr;
    for (const Member& m : top)
        if (m.key == "config") { config = &m; break; }
    if (!config) return Refuse(error, "cow.diagame has no config object");
    if (text[config->valStart] != '{') return Refuse(error, "cow.diagame config is not an object");

    std::vector<Member> members;
    size_t q = config->valStart;
    if (!scan.Object(q, &members, 1)) return Refuse(error, "cow.diagame config is malformed");
    if (members.empty()) return Refuse(error, "cow.diagame config has no members to anchor the edit");

    const std::string value = EscapeJson(bundleId);
    std::string result;

    const Member* existing = nullptr;
    for (const Member& m : members)
        if (m.key == "default_world") { existing = &m; break; }

    if (existing)
    {
        if (text[existing->valStart] != '"') return Refuse(error, "config.default_world is not a string");
        result = text.substr(0, existing->valStart) + value + text.substr(existing->valEnd);
    }
    else
    {
        const Member& last = members.back();
        // The last member must start its own line so indentation and line ending can be copied.
        size_t ls = last.keyStart;
        while (ls > 0 && (text[ls - 1] == ' ' || text[ls - 1] == '\t')) --ls;
        if (ls == 0 || text[ls - 1] != '\n') return Refuse(error, "cow.diagame config members are not one per line");
        const std::string indent = text.substr(ls, last.keyStart - ls);
        const std::string eol = (ls >= 2 && text[ls - 2] == '\r') ? "\r\n" : "\n";
        // The closing brace must also be on a later line (config not inline).
        const size_t configEnd = q;
        if (text.find('\n', last.valEnd) == std::string::npos || text.find('\n', last.valEnd) >= configEnd)
            return Refuse(error, "cow.diagame config closing brace is not on its own line");
        result = text.substr(0, last.valEnd) + "," + eol + indent + "\"default_world\": " + value + text.substr(last.valEnd);
    }

    // Post-check: only config.default_world may differ.
    Json::Value expected = original;
    expected["config"]["default_world"] = bundleId;
    Json::Value actual;
    {
        Json::Reader reader;
        if (!reader.parse(result, actual) || !(actual == expected))
            return Refuse(error, "cow.diagame edit would change more than config.default_world; discarded");
    }

    outText = result;
    return true;
}

} // namespace CoW
