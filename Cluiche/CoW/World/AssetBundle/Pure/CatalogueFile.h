#pragma once

#include <map>
#include <memory>
#include <string>
#include <vector>

#include "World/AssetBundle/SourceWriter.h"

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

// What a save wants recorded for one asset. Game records only; the shape is fixed by Upsert.
struct CatalogueRecordSpec
{
    std::string id;                     // already formed, e.g. MakeRecordId("draoi.weather_params", "lush")
    std::string type;                   // format id
    std::string sourcePath;             // "Global/<folder>/<file>"
    std::string displayName;            // written only when non-empty
    std::vector<std::string> contains;  // bundle: part record ids -> {target, type:"contains"} references
    bool hasValidated = false;          // baked world: write "validated"
    bool validated = false;
    std::string terrainHash;            // baked world: written as a string when non-empty
};

// "draoi.weather_params" + "lush" -> "draoi.weather_params_lush" (formatId + "_" + assetId; one dot).
std::string MakeRecordId(const std::string& formatId, const std::string& assetId);

// Reader/writer reproducing Python json.dumps(indent=4, sort_keys=True, ensure_ascii=True), with the
// remembered line ending and final-newline flag. A new document defaults to LF + final newline.
class CatalogueFile
{
public:
    enum class LineEnding { LF, CRLF };

    // Returns false (and fills error) on malformed input; the document is left unchanged.
    bool Parse(const std::string& text, std::string* error = nullptr);
    std::string Write() const;

    // NoRecord / GameOwned (author "game") / HandAuthored (record without author: never changed).
    CatalogueOwnership Ownership(const std::string& id) const;

    // Structural problems that make saving a record unsafe: the root is not an object, `assets` exists but is not
    // an array, or more than one record carries `recordId`. Empty = fine. Upsert refuses with this text and the
    // save preflight reports the same text, so a save and its preview agree.
    std::string Validate(const std::string& recordId) const;

    // Adds a missing record (appended), replaces a game-owned one in place, refuses a hand-authored one
    // (returns false, error names the record id) and a catalogue that fails Validate. Idempotent.
    bool Upsert(const CatalogueRecordSpec& spec, std::string* error = nullptr);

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
