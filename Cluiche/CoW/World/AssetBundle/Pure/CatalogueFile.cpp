#include "CatalogueFile.h"

#include <cstdio>

namespace CoW {

CatalogueValue CatalogueValue::MakeString(const std::string& s)
{
    CatalogueValue v; v.kind = Kind::String; v.text = s; return v;
}
CatalogueValue CatalogueValue::MakeInt(long long n)
{
    CatalogueValue v; v.kind = Kind::Number; v.text = std::to_string(n); return v;
}
CatalogueValue CatalogueValue::MakeArray()
{
    CatalogueValue v; v.kind = Kind::Array; return v;
}
CatalogueValue CatalogueValue::MakeObject()
{
    CatalogueValue v; v.kind = Kind::Object; return v;
}

namespace {

void AppendUtf8(std::string& out, unsigned cp)
{
    if (cp < 0x80) out += static_cast<char>(cp);
    else if (cp < 0x800) { out += static_cast<char>(0xC0 | (cp >> 6)); out += static_cast<char>(0x80 | (cp & 0x3F)); }
    else if (cp < 0x10000)
    {
        out += static_cast<char>(0xE0 | (cp >> 12));
        out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (cp & 0x3F));
    }
    else
    {
        out += static_cast<char>(0xF0 | (cp >> 18));
        out += static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
        out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (cp & 0x3F));
    }
}

class Parser
{
public:
    Parser(const std::string& s) : mS(s) {}

    bool ParseDocument(CatalogueValue& out, std::string& err)
    {
        SkipWs();
        if (!ParseValue(out, 0)) { err = mErr; return false; }
        SkipWs();
        if (mPos != mS.size()) { err = Fail("unexpected trailing content"); return false; }
        return true;
    }

private:
    const std::string& mS;
    size_t mPos = 0;
    std::string mErr;

    std::string Fail(const char* msg)
    {
        mErr = std::string(msg) + " at offset " + std::to_string(mPos);
        return mErr;
    }
    bool Bad(const char* msg) { Fail(msg); return false; }
    void SkipWs()
    {
        while (mPos < mS.size() && (mS[mPos] == ' ' || mS[mPos] == '\t' || mS[mPos] == '\n' || mS[mPos] == '\r')) ++mPos;
    }
    bool Lit(const char* word)
    {
        size_t n = 0; while (word[n]) ++n;
        if (mS.compare(mPos, n, word) != 0) return false;
        mPos += n; return true;
    }

    bool ParseValue(CatalogueValue& v, int depth)
    {
        if (depth > 200) return Bad("nesting too deep");
        if (mPos >= mS.size()) return Bad("unexpected end of input");
        const char c = mS[mPos];
        if (c == '{') return ParseObject(v, depth);
        if (c == '[') return ParseArray(v, depth);
        if (c == '"') { v = CatalogueValue(); v.kind = CatalogueValue::Kind::String; return ParseString(v.text); }
        if (c == 't') { if (!Lit("true")) return Bad("invalid literal"); v = CatalogueValue(); v.kind = CatalogueValue::Kind::Bool; v.boolValue = true; return true; }
        if (c == 'f') { if (!Lit("false")) return Bad("invalid literal"); v = CatalogueValue(); v.kind = CatalogueValue::Kind::Bool; return true; }
        if (c == 'n') { if (!Lit("null")) return Bad("invalid literal"); v = CatalogueValue(); return true; }
        if (c == '-' || (c >= '0' && c <= '9')) return ParseNumber(v);
        return Bad("unexpected character");
    }

    bool ParseNumber(CatalogueValue& v)
    {
        const size_t start = mPos;
        if (mS[mPos] == '-') ++mPos;
        if (mPos >= mS.size() || mS[mPos] < '0' || mS[mPos] > '9') return Bad("invalid number");
        if (mS[mPos] == '0') ++mPos;
        else while (mPos < mS.size() && mS[mPos] >= '0' && mS[mPos] <= '9') ++mPos;
        if (mPos < mS.size() && mS[mPos] == '.')
        {
            ++mPos;
            if (mPos >= mS.size() || mS[mPos] < '0' || mS[mPos] > '9') return Bad("invalid number");
            while (mPos < mS.size() && mS[mPos] >= '0' && mS[mPos] <= '9') ++mPos;
        }
        if (mPos < mS.size() && (mS[mPos] == 'e' || mS[mPos] == 'E'))
        {
            ++mPos;
            if (mPos < mS.size() && (mS[mPos] == '+' || mS[mPos] == '-')) ++mPos;
            if (mPos >= mS.size() || mS[mPos] < '0' || mS[mPos] > '9') return Bad("invalid number");
            while (mPos < mS.size() && mS[mPos] >= '0' && mS[mPos] <= '9') ++mPos;
        }
        v = CatalogueValue();
        v.kind = CatalogueValue::Kind::Number;
        v.text = mS.substr(start, mPos - start);
        return true;
    }

    bool Hex4(unsigned& out)
    {
        if (mPos + 4 > mS.size()) return Bad("truncated \\u escape");
        out = 0;
        for (int i = 0; i < 4; ++i)
        {
            const char c = mS[mPos++];
            out <<= 4;
            if (c >= '0' && c <= '9') out |= static_cast<unsigned>(c - '0');
            else if (c >= 'a' && c <= 'f') out |= static_cast<unsigned>(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F') out |= static_cast<unsigned>(c - 'A' + 10);
            else return Bad("invalid \\u escape");
        }
        return true;
    }

    bool ParseString(std::string& out)
    {
        out.clear();
        ++mPos; // opening quote
        while (true)
        {
            if (mPos >= mS.size()) return Bad("unterminated string");
            const unsigned char c = static_cast<unsigned char>(mS[mPos++]);
            if (c == '"') return true;
            if (c < 0x20) return Bad("control character in string");
            if (c != '\\') { out += static_cast<char>(c); continue; }
            if (mPos >= mS.size()) return Bad("unterminated string");
            const char e = mS[mPos++];
            switch (e)
            {
            case '"': out += '"'; break;
            case '\\': out += '\\'; break;
            case '/': out += '/'; break;
            case 'b': out += '\b'; break;
            case 'f': out += '\f'; break;
            case 'n': out += '\n'; break;
            case 'r': out += '\r'; break;
            case 't': out += '\t'; break;
            case 'u':
            {
                unsigned cp = 0;
                if (!Hex4(cp)) return false;
                if (cp >= 0xD800 && cp <= 0xDBFF)
                {
                    if (mPos + 1 >= mS.size() || mS[mPos] != '\\' || mS[mPos + 1] != 'u') return Bad("unpaired surrogate");
                    mPos += 2;
                    unsigned lo = 0;
                    if (!Hex4(lo)) return false;
                    if (lo < 0xDC00 || lo > 0xDFFF) return Bad("invalid surrogate pair");
                    cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                }
                else if (cp >= 0xDC00 && cp <= 0xDFFF) return Bad("unpaired surrogate");
                AppendUtf8(out, cp);
                break;
            }
            default: return Bad("invalid escape");
            }
        }
    }

    bool ParseArray(CatalogueValue& v, int depth)
    {
        v = CatalogueValue::MakeArray();
        ++mPos;
        SkipWs();
        if (mPos < mS.size() && mS[mPos] == ']') { ++mPos; return true; }
        while (true)
        {
            SkipWs();
            CatalogueValue item;
            if (!ParseValue(item, depth + 1)) return false;
            v.items.push_back(std::move(item));
            SkipWs();
            if (mPos >= mS.size()) return Bad("unterminated array");
            if (mS[mPos] == ',') { ++mPos; continue; }
            if (mS[mPos] == ']') { ++mPos; return true; }
            return Bad("expected ',' or ']'");
        }
    }

    bool ParseObject(CatalogueValue& v, int depth)
    {
        v = CatalogueValue::MakeObject();
        ++mPos;
        SkipWs();
        if (mPos < mS.size() && mS[mPos] == '}') { ++mPos; return true; }
        while (true)
        {
            SkipWs();
            if (mPos >= mS.size() || mS[mPos] != '"') return Bad("expected string key");
            std::string key;
            if (!ParseString(key)) return false;
            SkipWs();
            if (mPos >= mS.size() || mS[mPos] != ':') return Bad("expected ':'");
            ++mPos;
            SkipWs();
            CatalogueValue item;
            if (!ParseValue(item, depth + 1)) return false;
            v.members[key] = std::move(item);
            SkipWs();
            if (mPos >= mS.size()) return Bad("unterminated object");
            if (mS[mPos] == ',') { ++mPos; continue; }
            if (mS[mPos] == '}') { ++mPos; return true; }
            return Bad("expected ',' or '}'");
        }
    }
};

void AppendU16(std::string& out, unsigned u)
{
    char buf[8];
    std::snprintf(buf, sizeof(buf), "\\u%04x", u);
    out += buf;
}

void WriteString(std::string& out, const std::string& s)
{
    out += '"';
    size_t i = 0;
    while (i < s.size())
    {
        const unsigned char c = static_cast<unsigned char>(s[i]);
        if (c < 0x80)
        {
            ++i;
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
                if (c < 0x20) AppendU16(out, c);
                else out += static_cast<char>(c);
            }
            continue;
        }
        // Decode UTF-8 sequence; invalid bytes become U+FFFD.
        unsigned cp = 0xFFFD;
        int len = 1;
        if ((c & 0xE0) == 0xC0) len = 2;
        else if ((c & 0xF0) == 0xE0) len = 3;
        else if ((c & 0xF8) == 0xF0) len = 4;
        if (len > 1 && i + len <= s.size())
        {
            unsigned v = c & (0xFF >> (len + 1));
            bool ok = true;
            for (int k = 1; k < len; ++k)
            {
                const unsigned char cc = static_cast<unsigned char>(s[i + k]);
                if ((cc & 0xC0) != 0x80) { ok = false; break; }
                v = (v << 6) | (cc & 0x3F);
            }
            if (ok) { cp = v; i += len; }
            else ++i;
        }
        else ++i;
        if (cp >= 0x10000)
        {
            cp -= 0x10000;
            AppendU16(out, 0xD800 + (cp >> 10));
            AppendU16(out, 0xDC00 + (cp & 0x3FF));
        }
        else AppendU16(out, cp);
    }
    out += '"';
}

void WriteValue(std::string& out, const CatalogueValue& v, int indent, const std::string& nl)
{
    using K = CatalogueValue::Kind;
    switch (v.kind)
    {
    case K::Null: out += "null"; break;
    case K::Bool: out += v.boolValue ? "true" : "false"; break;
    case K::Number: out += v.text; break;
    case K::String: WriteString(out, v.text); break;
    case K::Array:
    {
        if (v.items.empty()) { out += "[]"; break; }
        out += '[';
        const std::string pad(static_cast<size_t>(indent + 4), ' ');
        for (size_t i = 0; i < v.items.size(); ++i)
        {
            out += (i ? "," : "");
            out += nl; out += pad;
            WriteValue(out, v.items[i], indent + 4, nl);
        }
        out += nl; out += std::string(static_cast<size_t>(indent), ' '); out += ']';
        break;
    }
    case K::Object:
    {
        if (v.members.empty()) { out += "{}"; break; }
        out += '{';
        const std::string pad(static_cast<size_t>(indent + 4), ' ');
        bool first = true;
        for (const auto& kv : v.members)
        {
            out += (first ? "" : ",");
            first = false;
            out += nl; out += pad;
            WriteString(out, kv.first);
            out += ": ";
            WriteValue(out, kv.second, indent + 4, nl);
        }
        out += nl; out += std::string(static_cast<size_t>(indent), ' '); out += '}';
        break;
    }
    }
}

} // namespace

std::string MakeRecordId(const std::string& formatId, const std::string& assetId)
{
    return formatId + "_" + assetId;
}

namespace {

CatalogueValue Str(const std::string& s) { return CatalogueValue::MakeString(s); }

CatalogueValue BuildRecord(const CatalogueRecordSpec& s)
{
    CatalogueValue r = CatalogueValue::MakeObject();
    r.members["author"] = Str("game");
    r.members["content_hash"] = CatalogueValue::MakeInt(0);
    r.members["id"] = Str(s.id);
    CatalogueValue refs = CatalogueValue::MakeArray();
    for (const std::string& target : s.contains)
    {
        CatalogueValue ref = CatalogueValue::MakeObject();
        ref.members["target"] = Str(target);
        ref.members["type"] = Str("contains");
        refs.items.push_back(std::move(ref));
    }
    r.members["references"] = std::move(refs);
    r.members["scope"] = Str("global");
    r.members["source_path"] = Str(s.sourcePath);
    r.members["stage_name"] = Str("");
    r.members["status"] = Str("active");
    CatalogueValue tags = CatalogueValue::MakeArray();
    tags.items.push_back(Str("world"));
    r.members["tags"] = std::move(tags);
    r.members["type"] = Str(s.type);
    if (!s.displayName.empty()) r.members["display_name"] = Str(s.displayName);
    if (s.hasValidated)
    {
        CatalogueValue b; b.kind = CatalogueValue::Kind::Bool; b.boolValue = s.validated;
        r.members["validated"] = b;
    }
    if (!s.terrainHash.empty()) r.members["terrain_hash"] = Str(s.terrainHash);
    return r;
}

} // namespace

CatalogueOwnership CatalogueFile::Ownership(const std::string& id) const
{
    const auto assets = mRoot.members.find("assets");
    if (assets == mRoot.members.end() || assets->second.kind != CatalogueValue::Kind::Array)
        return CatalogueOwnership::NoRecord;
    for (const CatalogueValue& rec : assets->second.items)
    {
        if (rec.kind != CatalogueValue::Kind::Object) continue;
        const auto idIt = rec.members.find("id");
        if (idIt == rec.members.end() || idIt->second.text != id) continue;
        const auto author = rec.members.find("author");
        if (author != rec.members.end() && author->second.kind == CatalogueValue::Kind::String && author->second.text == "game")
            return CatalogueOwnership::GameOwned;
        return CatalogueOwnership::HandAuthored;
    }
    return CatalogueOwnership::NoRecord;
}

std::string CatalogueFile::Validate(const std::string& recordId) const
{
    if (mRoot.kind != CatalogueValue::Kind::Object) return "the catalogue root is not an object";
    const auto assets = mRoot.members.find("assets");
    if (assets == mRoot.members.end()) return std::string();
    if (assets->second.kind != CatalogueValue::Kind::Array) return "the catalogue `assets` is not an array";
    int count = 0;
    for (const CatalogueValue& rec : assets->second.items)
    {
        if (rec.kind != CatalogueValue::Kind::Object) continue;
        const auto idIt = rec.members.find("id");
        if (idIt != rec.members.end() && idIt->second.text == recordId) ++count;
    }
    if (count > 1)
        return "the catalogue has " + std::to_string(count) + " records with id `" + recordId + "`: remove the duplicates by hand";
    return std::string();
}

bool CatalogueFile::Upsert(const CatalogueRecordSpec& spec, std::string* error)
{
    const std::string invalid = Validate(spec.id);
    if (!invalid.empty())
    {
        if (error) *error = invalid;
        return false;
    }
    if (Ownership(spec.id) == CatalogueOwnership::HandAuthored)
    {
        if (error) *error = "catalogue record '" + spec.id + "' is hand-authored and is never changed";
        return false;
    }
    CatalogueValue& assets = mRoot.members["assets"];
    if (assets.kind != CatalogueValue::Kind::Array) assets = CatalogueValue::MakeArray();
    CatalogueValue record = BuildRecord(spec);
    for (CatalogueValue& rec : assets.items)
    {
        if (rec.kind != CatalogueValue::Kind::Object) continue;
        const auto idIt = rec.members.find("id");
        if (idIt != rec.members.end() && idIt->second.text == spec.id)
        {
            rec = std::move(record);
            return true;
        }
    }
    assets.items.push_back(std::move(record));
    return true;
}

bool CatalogueFile::Parse(const std::string& text, std::string* error)
{
    CatalogueValue root;
    std::string err;
    Parser p(text);
    if (!p.ParseDocument(root, err))
    {
        if (error) *error = err;
        return false;
    }
    mRoot = std::move(root);
    mLineEnding = text.find("\r\n") != std::string::npos ? LineEnding::CRLF : LineEnding::LF;
    mFinalNewline = !text.empty() && text.back() == '\n';
    return true;
}

std::string CatalogueFile::Write() const
{
    const std::string nl = mLineEnding == LineEnding::CRLF ? "\r\n" : "\n";
    std::string out;
    WriteValue(out, mRoot, 0, nl);
    if (mFinalNewline) out += nl;
    return out;
}

} // namespace CoW
