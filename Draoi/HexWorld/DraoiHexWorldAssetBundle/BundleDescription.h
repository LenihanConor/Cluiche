#pragma once

#include <DraoiHexWorldAssetBundle/CheckBundle.h>
#include <DiaCore/Json/external/json/json.h>

#include <cstddef>
#include <string>
#include <vector>

namespace Draoi::HexWorld::AssetBundle
{
    // Read-only description of a loaded bundle (parent spec ODQ 5). Plain data: the library fills it from a
    // prepared bundle plus data the caller passes in. It never opens a path and names no game participant.
    enum class PartState
    {
        Absent,    // the bundle names no file for this part
        Applied,   // the part was handed to its participant
        Skipped,   // named, but not applied (no participant, or the load stopped before it)
        Dropped    // named, but discarded (a start state recorded for another terrain)
    };

    const char* PartStateName(PartState state);

    struct PartDescription
    {
        std::string name;                  // "weather", "ecology", "hydro", "startState"
        std::string path;                  // as written in the bundle; empty when absent
        PartState   state = PartState::Absent;
        bool        stale = false;         // its `basedOn` differs from the live sidecar
        std::string staleReason;           // empty unless stale
    };

    // One parameter whose live value differs from its sidecar default, or that the pack named and the load
    // changed or discarded.
    struct OverrideRow
    {
        std::string part;
        std::string key;                   // dotted: `<key>` or `<key>.<mapKey>`
        Json::Value defaultValue;          // null when the default is unknown
        Json::Value overrideValue;         // the value in force (or, when dropped, the value the pack asked for)
        bool        clamped = false;       // the pack's value was out of range and the live value differs
        bool        dropped = false;       // the pack named it but it is not in force (unknown key or reverted)
        bool        stale = false;         // its part is stale
    };

    struct BundleDescription
    {
        std::string                  bundleId;        // empty when none is loaded
        std::string                  terrainSource;
        std::vector<PartDescription> parts;
        bool                         stale = false;   // any part stale
        std::string                  staleReason;     // the first stale part's reason
        std::vector<OverrideRow>     overrides;       // sorted by part order, then key
    };

    // What the caller knows about one part. `pack` is the document as the bundle names it, `live` is
    // ParameterFile::ToJson(Diff) for the part now, `defaults` is the sidecar defaults (Full shape, or a flat
    // object of key to default). Any of the three may be null: with no `pack` there is nothing to compare
    // clamping against; with no `defaults` a pack key missing from `live` cannot be told from a default and is
    // not reported.
    struct PartInput
    {
        std::string name;
        std::string path;
        bool        applied = false;
        bool        dropped = false;
        bool        stale = false;
        std::string staleReason;
        Json::Value pack;
        Json::Value live;
        Json::Value defaults;
    };

    struct DescriptionInput
    {
        std::string            bundleId;
        std::string            terrainSource;
        std::vector<PartInput> parts;
    };

    BundleDescription BuildBundleDescription(const DescriptionInput& input);

    // Convenience: part names, paths and flags from a prepared bundle (weather, ecology, hydro, startState, in
    // that order). Pack, live and defaults stay null; the caller fills them in.
    DescriptionInput InputFromCheckedBundle(const std::string& bundleId, const CheckBundleResult& checked);

    // Override rows of one part (envelope keys format, version and basedOn are never rows).
    std::vector<OverrideRow> BuildOverrideRows(const PartInput& part);

    // ---- pagination ----
    // Pages hold a fixed number of override rows so a page stays under the ~15 KB sim-hosted reply cap
    // (16 KB event limit). Page 0 also carries the header and parts. Pages are 0-based.
    inline constexpr size_t kDescribeRowsPerPage = 16;

    size_t DescriptionPageCount(const BundleDescription& description);   // at least 1, even when empty
    // False (out empty) when `page` is out of range. Otherwise `out` is
    // { page, pageCount, rowsPerPage, totalRows, [bundle, terrain, stale, staleReason, parts (page 0 only)], rows }.
    bool DescriptionPageToJson(const BundleDescription& description, size_t page, Json::Value& out);
}
