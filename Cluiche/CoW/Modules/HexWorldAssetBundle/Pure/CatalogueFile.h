#pragma once

#include <map>
#include <memory>
#include <string>
#include <vector>

namespace CoW {

// Minimal JSON document for the asset catalogue. Numbers keep their source text (integers stay exact).
struct CatalogueValue
{
    enum class Kind { Null, Bool, Number, String, Array, Object };

    Kind kind = Kind::Null;
    bool boolValue = false;
    std::string text; // Number: source token; String: decoded UTF-8
    std::vector<CatalogueValue> items;
    std::map<std::string, CatalogueValue> members; // sorted by code point (UTF-8 byte order)

    static CatalogueValue MakeString(const std::string& s);
    static CatalogueValue MakeInt(long long v);
    static CatalogueValue MakeArray();
    static CatalogueValue MakeObject();
};

// Reader/writer reproducing Python json.dumps(indent=4, sort_keys=True, ensure_ascii=True), with the
// remembered line ending and final-newline flag. A new document defaults to LF + final newline.
class CatalogueFile
{
public:
    enum class LineEnding { LF, CRLF };

    // Returns false (and fills error) on malformed input; the document is left unchanged.
    bool Parse(const std::string& text, std::string* error = nullptr);
    std::string Write() const;

    CatalogueValue& Root() { return mRoot; }
    const CatalogueValue& Root() const { return mRoot; }
    LineEnding GetLineEnding() const { return mLineEnding; }
    bool HasFinalNewline() const { return mFinalNewline; }
    void SetLineEnding(LineEnding e) { mLineEnding = e; }
    void SetFinalNewline(bool v) { mFinalNewline = v; }

private:
    CatalogueValue mRoot = CatalogueValue::MakeObject();
    LineEnding mLineEnding = LineEnding::LF;
    bool mFinalNewline = true;
};

} // namespace CoW
