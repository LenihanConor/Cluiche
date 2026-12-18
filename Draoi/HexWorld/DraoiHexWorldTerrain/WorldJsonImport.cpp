// S-1 World Generation: JSON import of a WorldStructure. See WorldJson.h.
#include <DraoiHexWorldTerrain/WorldJson.h>
#include <DraoiHexWorld/BiomeRegistry.h>

#include <DiaObservation/Log/DiaLog.h>

#include <DraoiHexWorldTerrain/RegionRepair.h>
#include <DraoiHexWorldTerrain/WorldShapePreset.h>

#include <DiaGeometry2D/Grid/HexTopology.h>

#include <DiaCore/Json/external/json/json.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <memory>

namespace Draoi {
namespace HexWorld {

namespace
{
    // Thrown-free early exit: every check returns false after filling `issue`.
    struct Importer
    {
        const WorldJsonContext& context;
        JsonIssue               issue;
        std::vector<std::string> warnings;
        size_t                  suppressed = 0;

        explicit Importer(const WorldJsonContext& c) : context(c) {}

        bool Fail(const std::string& field, const std::string& message)
        {
            issue.field = field;
            issue.message = message;
            return false;
        }

        void Warn(const std::string& text)
        {
            if (warnings.size() < kMaxImportWarnings) { warnings.push_back(text); }
            else { ++suppressed; }
        }

        void WarnUnknownFields(const Json::Value& obj, const std::string& path, std::initializer_list<const char*> known)
        {
            for (const std::string& name : obj.getMemberNames())
            {
                bool isKnown = false;
                for (const char* k : known) { isKnown = isKnown || name == k; }
                if (!isKnown) { Warn(path + "." + name + ": unknown field ignored"); }
            }
        }

        // ---- typed readers (all return false with the issue filled) -----------------------------------------------
        bool RequireMember(const Json::Value& obj, const char* key, const std::string& path)
        {
            if (!obj.isMember(key)) { return Fail(path + "." + key, "required field is missing"); }
            return true;
        }

        bool ReadInt(const Json::Value& obj, const char* key, const std::string& path, int64_t lo, int64_t hi, int64_t& out)
        {
            if (!RequireMember(obj, key, path)) { return false; }
            const Json::Value& v = obj[key];
            const std::string field = path + "." + key;
            if (!v.isNumeric() || v.isBool() || !v.isIntegral()) { return Fail(field, "must be an integer"); }
            if (!v.isUInt64() && !v.isInt64()) { return Fail(field, "must be an integer"); }
            const std::string range = std::to_string(lo) + ".." + std::to_string(hi);
            int64_t value = 0;
            if (v.isUInt64())   // every non-negative integer is a UInt64 in jsoncpp
            {
                const uint64_t u = v.asUInt64();
                if (u > static_cast<uint64_t>(hi)) { return Fail(field, "value " + std::to_string(u) + " is out of range " + range); }
                value = static_cast<int64_t>(u);
            }
            else
            {
                value = v.asInt64();   // negative
            }
            if (value < lo) { return Fail(field, "value " + std::to_string(value) + " is out of range " + range); }
            out = value;
            return true;
        }

        bool ReadUnit(const Json::Value& obj, const char* key, const std::string& path, float& out)
        {
            if (!RequireMember(obj, key, path)) { return false; }
            const Json::Value& v = obj[key];
            const std::string field = path + "." + key;
            if (!v.isNumeric() || v.isBool()) { return Fail(field, "must be a number"); }
            const double d = v.asDouble();
            if (!std::isfinite(d)) { return Fail(field, "must be finite"); }
            if (d < 0.0 || d > 1.0) { return Fail(field, "value is outside [0, 1]"); }
            out = static_cast<float>(d);
            return true;
        }

        bool ReadString(const Json::Value& obj, const char* key, const std::string& path, std::string& out)
        {
            if (!RequireMember(obj, key, path)) { return false; }
            if (!obj[key].isString()) { return Fail(path + "." + key, "must be a string"); }
            out = obj[key].asString();
            return true;
        }

        bool ReadObject(const Json::Value& obj, const char* key, const std::string& path, const Json::Value*& out)
        {
            if (!RequireMember(obj, key, path)) { return false; }
            if (!obj[key].isObject()) { return Fail(path + "." + key, "must be an object"); }
            out = &obj[key];
            return true;
        }

        bool ReadArray(const Json::Value& obj, const char* key, const std::string& path, const Json::Value*& out)
        {
            if (!RequireMember(obj, key, path)) { return false; }
            if (!obj[key].isArray()) { return Fail(path + "." + key, "must be an array"); }
            out = &obj[key];
            return true;
        }

        // A biome id string resolved through the registry; unknown ids become the fallback biome (the registry warns).
        bool ReadBiome(const Json::Value& obj, const char* key, const std::string& path, Draoi::HexWorld::BiomeIndex& out)
        {
            std::string text;
            if (!ReadString(obj, key, path, text)) { return false; }
            out = context.biomes->ResolveOrFallback(Dia::Core::StringCRC(text.c_str()));
            return true;
        }

        template <typename Enum, typename ParseFn>
        bool ReadEnum(const Json::Value& obj, const char* key, const std::string& path, ParseFn parse, const char* what, Enum& out)
        {
            std::string text;
            if (!ReadString(obj, key, path, text)) { return false; }
            if (!parse(text, out)) { return Fail(path + "." + key, std::string("unknown ") + what + " \"" + text + "\""); }
            return true;
        }
    };

    std::string Index(const std::string& path, size_t i) { return path + "[" + std::to_string(i) + "]"; }

    bool ParseCrcKey(const std::string& key, uint32_t& crc)
    {
        if (key.size() != 12 || key.compare(0, 4, "crc:") != 0) { return false; }
        uint32_t value = 0;
        for (size_t i = 4; i < 12; ++i)
        {
            const char c = key[i];
            uint32_t digit;
            if (c >= '0' && c <= '9') { digit = static_cast<uint32_t>(c - '0'); }
            else if (c >= 'a' && c <= 'f') { digit = static_cast<uint32_t>(c - 'a' + 10); }
            else { return false; }
            value = (value << 4) | digit;
        }
        crc = value;
        return true;
    }

    bool IsRegisteredKind(const SiteRegistry* registry, uint32_t crc)
    {
        if (registry == nullptr) { return NodeKindIds{}.IsBuiltin(crc); }   // no registry: neutral ids
        if (registry->NodeKinds().IsBuiltin(crc)) { return true; }
        for (const SiteKindInfo& info : ListSiteKinds(*registry))
        {
            if (info.kindCrc == crc) { return true; }
        }
        return false;
    }

    // jsoncpp's failIfExtra lets some trailing garbage through, so find the end of the root value ourselves
    // (string- and escape-aware, iterative) and require only whitespace after it.
    bool OnlyWhitespaceAfterRoot(const std::string& text)
    {
        size_t i = 0;
        while (i < text.size() && (text[i] == ' ' || text[i] == '\t' || text[i] == '\n' || text[i] == '\r')) { ++i; }
        if (i >= text.size() || text[i] != '{') { return true; }   // not an object: the parser reports it
        int depth = 0;
        bool inString = false, escaped = false;
        for (; i < text.size(); ++i)
        {
            const char c = text[i];
            if (inString)
            {
                if (escaped) { escaped = false; }
                else if (c == '\\') { escaped = true; }
                else if (c == '"') { inString = false; }
                continue;
            }
            if (c == '"') { inString = true; }
            else if (c == '{' || c == '[') { ++depth; }
            else if (c == '}' || c == ']')
            {
                if (--depth == 0) { ++i; break; }
            }
        }
        for (; i < text.size(); ++i)
        {
            const char c = text[i];
            if (!(c == ' ' || c == '\t' || c == '\n' || c == '\r')) { return false; }
        }
        return true;
    }

    bool ParseText(const std::string& text, Json::Value& root, std::string& errors)
    {
        Json::CharReaderBuilder builder;
        Json::CharReaderBuilder::strictMode(&builder.settings_);   // no comments, no NaN/Inf, no trailing garbage
        builder["rejectDupKeys"] = true;
        std::unique_ptr<Json::CharReader> reader(builder.newCharReader());
        try
        {
            if (!reader->parse(text.data(), text.data() + text.size(), &root, &errors)) { return false; }
        }
        catch (const std::exception& e)   // e.g. "Exceeded stackLimit" on absurd nesting
        {
            errors = e.what();
            return false;
        }
        if (!OnlyWhitespaceAfterRoot(text))
        {
            errors = "unexpected text after the end of the JSON document";
            return false;
        }
        return true;
    }

    bool ImportProvenance(Importer& im, const Json::Value& root, WorldProvenance& prov)
    {
        prov = WorldProvenance{};
        if (!root.isMember("provenance"))
        {
            im.Warn("provenance: missing; the world has no recipe (seed 0, default shape)");
            prov.generatorVersion = 0;
            prov.rulesVersion = 0;
            return true;
        }
        const Json::Value* p = nullptr;
        if (!im.ReadObject(root, "provenance", "", p)) { im.issue.field = "provenance"; return false; }
        const std::string path = "provenance";
        im.WarnUnknownFields(*p, path, { "seed", "generator_version", "rules_version", "biome_registry_hash", "preset_id", "params" });

        int64_t seedSigned = 0;
        if (!p->isMember("seed")) { return im.Fail(path + ".seed", "required field is missing"); }
        {
            const Json::Value& v = (*p)["seed"];
            if (!v.isNumeric() || v.isBool() || !v.isIntegral() || !(v.isUInt64())) { return im.Fail(path + ".seed", "must be a non-negative integer"); }
            prov.seed = v.asUInt64();
        }
        (void)seedSigned;
        int64_t gen = 0, rules = 0;
        if (!im.ReadInt(*p, "generator_version", path, 0, 0xFFFFFFFFll, gen)) { return false; }
        if (!im.ReadInt(*p, "rules_version", path, 0, 0xFFFFFFFFll, rules)) { return false; }
        prov.generatorVersion = static_cast<uint32_t>(gen);
        prov.rulesVersion = static_cast<uint32_t>(rules);

        std::string preset;
        if (!im.ReadString(*p, "preset_id", path, preset)) { return false; }
        if (preset.size() >= sizeof(prov.presetId)) { return im.Fail(path + ".preset_id", "longer than 32 characters"); }
        std::memcpy(prov.presetId, preset.c_str(), preset.size());

        const Json::Value* params = nullptr;
        if (!im.ReadObject(*p, "params", path, params)) { return false; }
        Json::Value presetRoot(Json::objectValue);
        presetRoot["format"] = kWorldShapePresetFormat;
        presetRoot["version"] = static_cast<Json::UInt>(kWorldShapePresetVersion);
        presetRoot["id"] = "provenance";
        presetRoot["displayName"] = "provenance";
        presetRoot["params"] = *params;
        WorldShapePreset parsed;
        RuleWarnings ruleWarnings;
        const PresetResult r = ParsePreset(presetRoot, "", parsed, ruleWarnings);
        if (!r.Ok()) { return im.Fail(path + ".params", r.message); }
        for (unsigned i = 0; i < ruleWarnings.Size(); ++i)
        {
            im.Warn(path + ".params: " + ruleWarnings[i].AsChar());
        }
        prov.shape = parsed.params;

        if (gen != static_cast<int64_t>(kTerrainGeneratorVersion))
        {
            im.Warn("provenance.generator_version: file " + std::to_string(gen) + ", this build " + std::to_string(kTerrainGeneratorVersion) +
                    "; regenerating may not reproduce the world");
        }
        if (im.context.rulesVersion != 0 && rules != static_cast<int64_t>(im.context.rulesVersion))
        {
            im.Warn("provenance.rules_version: file " + std::to_string(rules) + ", this build " + std::to_string(im.context.rulesVersion) +
                    "; regenerating may not reproduce the world");
        }
        // Additive field (older exports lack it): a different registry is a warning, never a failure.
        if (p->isMember("biome_registry_hash"))
        {
            const Json::Value& h = (*p)["biome_registry_hash"];
            char mine[17];
            std::snprintf(mine, sizeof(mine), "%016llx", static_cast<unsigned long long>(im.context.biomes->Hash()));
            if (!h.isString()) { return im.Fail(path + ".biome_registry_hash", "must be a hex string"); }
            if (h.asString() != mine)
            {
                const std::string text = path + ".biome_registry_hash: file " + h.asString() + ", this build " + mine +
                                         "; biome ids that are not in this registry import as the fallback biome";
                DIA_LOG_WARNING("HexWorld", "World file %s", text.c_str());
                im.Warn(text);
            }
        }
        return true;
    }
}

static WorldImportResult ImportWorldTextImpl(const std::string& text, const WorldJsonContext& context, WorldStructure& out)
{
    WorldImportResult result;
    Importer im(context);

    auto finish = [&](bool ok) -> WorldImportResult
    {
        result.ok = ok;
        if (!ok) { result.error = im.issue; }
        else
        {
            result.warnings = std::move(im.warnings);
            if (im.suppressed > 0) { result.warnings.push_back("... and " + std::to_string(im.suppressed) + " more warnings"); }
        }
        return result;
    };

    if (context.biomes == nullptr || context.biomes->Count() == 0) { im.Fail("", "no biome registry is loaded"); return finish(false); }
    if (text.empty()) { im.Fail("", "file is empty"); return finish(false); }
    if (text.size() > kMaxWorldJsonBytes) { im.Fail("", "file is larger than " + std::to_string(kMaxWorldJsonBytes) + " bytes"); return finish(false); }

    Json::Value root;
    std::string parseErrors;
    if (!ParseText(text, root, parseErrors))
    {
        while (!parseErrors.empty() && (parseErrors.back() == '\n' || parseErrors.back() == '\r')) { parseErrors.pop_back(); }
        im.Fail("", "JSON parse error: " + parseErrors);
        // JsonCpp formats each error as "* Line N, Column M"; the first one is the position of the first problem.
        const size_t at = parseErrors.find("Line ");
        if (at != std::string::npos)
        {
            unsigned line = 0, column = 0;
            if (std::sscanf(parseErrors.c_str() + at, "Line %u, Column %u", &line, &column) == 2)
            {
                im.issue.line = line;
                im.issue.column = column;
            }
        }
        return finish(false);
    }
    if (!root.isObject()) { im.Fail("", "the document must be a JSON object"); return finish(false); }

    // Envelope.
    if (!root.isMember("format") || !root["format"].isString()) { im.Fail("format", "required string field is missing"); return finish(false); }
    if (root["format"].asString() != kWorldJsonFormat)
    {
        im.Fail("format", "Unsupported format \"" + root["format"].asString() + "\" (expected \"" + kWorldJsonFormat + "\")");
        return finish(false);
    }
    if (!root.isMember("version") || !root["version"].isNumeric() || root["version"].isBool() || !root["version"].isIntegral())
    {
        im.Fail("version", "required integer field is missing");
        return finish(false);
    }
    {
        const Json::Value& v = root["version"];
        // Version 2 (no bed / basin table) is still read; version 1 (depth_zone) is a hard cutover.
        const int64_t kOldestReadable = 2;
        if (!(v.isInt64() && v.asInt64() >= kOldestReadable && v.asInt64() <= static_cast<int64_t>(kWorldJsonVersion)))
        {
            const std::string shown = v.isInt64() ? std::to_string(v.asInt64()) : (v.isUInt64() ? std::to_string(v.asUInt64()) : std::string("?"));
            im.Fail("version", "Unsupported cow.world version: " + shown);
            return finish(false);
        }
    }
    im.WarnUnknownFields(root, "", { "format", "version", "provenance", "world" });

    WorldStructure world;   // scratch: the caller's world is untouched unless everything validates

    if (!ImportProvenance(im, root, world.provenance)) { return finish(false); }

    const Json::Value* w = nullptr;
    if (!im.ReadObject(root, "world", "", w)) { im.issue.field = "world"; return finish(false); }
    const bool hasBedAndBasins = root["version"].asInt64() >= 3;
    im.WarnUnknownFields(*w, "world", { "topology", "dimensions", "main_landmass", "cells", "strata_sets", "regions", "region_table",
                                        "bed_elevation", "basin_table", "sites" });

    std::string topology;
    if (!im.ReadString(*w, "topology", "world", topology)) { return finish(false); }
    if (topology != kWorldJsonTopology)
    {
        im.Fail("world.topology", "unsupported topology \"" + topology + "\" (only \"" + kWorldJsonTopology + "\")");
        return finish(false);
    }

    const Json::Value* dims = nullptr;
    if (!im.ReadObject(*w, "dimensions", "world", dims)) { return finish(false); }
    int64_t width = 0, height = 0;
    if (!im.ReadInt(*dims, "width", "world.dimensions", 1, kMaxWorldJsonDimension, width)) { return finish(false); }
    if (!im.ReadInt(*dims, "height", "world.dimensions", 1, kMaxWorldJsonDimension, height)) { return finish(false); }
    if (width * height > kMaxWorldJsonCells)
    {
        im.Fail("world.dimensions", "grid has " + std::to_string(width * height) + " cells; the limit is " + std::to_string(kMaxWorldJsonCells));
        return finish(false);
    }
    int64_t mainLandmass = 0;
    if (!im.ReadInt(*w, "main_landmass", "world", 0, 255, mainLandmass)) { return finish(false); }

    const Json::Value* cellsJson = nullptr;
    if (!im.ReadArray(*w, "cells", "world", cellsJson)) { return finish(false); }
    const size_t expectedCells = static_cast<size_t>(width * height);
    if (cellsJson->size() != expectedCells)
    {
        im.Fail("world.cells", "Cell count mismatch: expected " + std::to_string(expectedCells) + " (" + std::to_string(width) + " x " +
                std::to_string(height) + "), got " + std::to_string(cellsJson->size()));
        return finish(false);
    }

    // Regions first (cells validate their region ids against the count).
    const Json::Value* regionsJson = nullptr;
    if (!im.ReadArray(*w, "regions", "world", regionsJson)) { return finish(false); }
    if (regionsJson->size() > RegionTable::kMaxRegions)
    {
        im.Fail("world.regions", "more than " + std::to_string(RegionTable::kMaxRegions) + " regions");
        return finish(false);
    }
    const unsigned regionCount = regionsJson->size();

    world.Resize(GridDimensions{ static_cast<int>(width), static_cast<int>(height) });
    world.mainLandmass = static_cast<uint8_t>(mainLandmass);   // Resize keeps provenance (it only clears cells, regions, sites)

    // Cells.
    bool anyWater = false;
    Cell* cells = world.Cells();
    const auto parseStratum = [&](const std::string& text, StratumIndex& out) { return WorldJsonParseStratum(context.biomes->Strata(), text, out); };
    for (size_t i = 0; i < expectedCells; ++i)
    {
        const std::string path = Index("world.cells", i);
        const Json::Value& cj = (*cellsJson)[static_cast<Json::ArrayIndex>(i)];
        if (!cj.isObject()) { im.Fail(path, "must be an object"); return finish(false); }
        if (i < 8) { im.WarnUnknownFields(cj, path, { "biome", "terrain", "region", "elevation", "latitude", "water_source", "stratum", "landmass", "terrain_flags", "downstream" }); }

        Cell c;
        std::memset(&c, 0, sizeof(Cell));
        int64_t region = 0, landmass = 0, flags = 0, downstream = 0;
        if (!im.ReadBiome(cj, "biome", path, c.biome)) { return finish(false); }
        if (!im.ReadEnum<TerrainType>(cj, "terrain", path, WorldJsonParseTerrain, "terrain", c.terrain)) { return finish(false); }
        if (!im.ReadInt(cj, "region", path, 0, 255, region)) { return finish(false); }
        if (region > static_cast<int64_t>(regionCount))
        {
            im.Fail(path + ".region", "region " + std::to_string(region) + " does not exist (the world has " + std::to_string(regionCount) + " regions)");
            return finish(false);
        }
        if (!im.ReadUnit(cj, "elevation", path, c.elevation)) { return finish(false); }
        if (!im.ReadUnit(cj, "latitude", path, c.latitude)) { return finish(false); }
        if (!im.ReadEnum<WaterSource>(cj, "water_source", path, WorldJsonParseWaterSource, "water source", c.waterSource)) { return finish(false); }
        if (!im.ReadEnum<StratumIndex>(cj, "stratum", path, parseStratum, "stratum", c.stratum)) { return finish(false); }
        if (!im.ReadInt(cj, "landmass", path, 0, 255, landmass)) { return finish(false); }
        if (!im.ReadInt(cj, "terrain_flags", path, 0, 63, flags)) { return finish(false); }
        if (!im.ReadInt(cj, "downstream", path, 0, 7, downstream)) { return finish(false); }
        if (downstream == 6) { im.Fail(path + ".downstream", "must be a direction 0..5 or 7 (none)"); return finish(false); }
        c.region = static_cast<RegionId>(region);
        c.landmass = static_cast<uint8_t>(landmass);
        c.terrainFlags = static_cast<uint8_t>(flags);
        c.downstream = static_cast<uint8_t>(downstream);
        anyWater = anyWater || c.waterSource != WaterSource::None;
        std::memcpy(&cells[i], &c, sizeof(Cell));
    }
    if (!anyWater) { im.Warn("world: no water cell; weather (A4) cannot run on this world"); }

    // Extra stratum sets (optional key). Each id must be a non-depth set of the current table; each cell a stratum name of it.
    if (w->isMember("strata_sets"))
    {
        const Json::Value* setsJson = nullptr;
        if (!im.ReadArray(*w, "strata_sets", "world", setsJson)) { return finish(false); }
        for (Json::ArrayIndex e = 0; e < setsJson->size(); ++e)
        {
            const std::string path = Index("world.strata_sets", e);
            const Json::Value& sj = (*setsJson)[e];
            if (!sj.isObject()) { im.Fail(path, "must be an object"); return finish(false); }
            im.WarnUnknownFields(sj, path, { "id", "cells" });
            std::string id;
            if (!im.ReadString(sj, "id", path, id)) { return finish(false); }
            const Draoi::HexWorld::StratumSetSpec* set = context.biomes->Strata().FindSet(id.c_str());
            if (set == nullptr)
            {
                im.Fail(path + ".id", "unknown stratum set \"" + id + "\" (the stratum table does not declare it)");
                return finish(false);
            }
            if (id == Draoi::HexWorld::StratumTable::kDepthSetId)
            {
                im.Fail(path + ".id", "the depth set is stored in the cells' \"stratum\" field, not as an extra set");
                return finish(false);
            }
            if (world.FindExtraStrata(id.c_str()) != nullptr)
            {
                im.Fail(path + ".id", "stratum set \"" + id + "\" appears twice");
                return finish(false);
            }
            const Json::Value* setCells = nullptr;
            if (!im.ReadArray(sj, "cells", path, setCells)) { return finish(false); }
            if (setCells->size() != expectedCells)
            {
                im.Fail(path + ".cells", "Cell count mismatch: expected " + std::to_string(expectedCells) + ", got " + std::to_string(setCells->size()));
                return finish(false);
            }
            ExtraStratumLayer layer;
            std::memcpy(layer.setId, id.c_str(), id.size());   // set ids fit (the table enforces 31 characters)
            layer.cells.resize(expectedCells);
            for (size_t i = 0; i < expectedCells; ++i)
            {
                const Json::Value& v = (*setCells)[static_cast<Json::ArrayIndex>(i)];
                const std::string cpath = Index(path + ".cells", i);
                if (!v.isString()) { im.Fail(cpath, "must be a stratum name"); return finish(false); }
                const int index = Draoi::HexWorld::StratumTable::IndexIn(*set, v.asString().c_str());
                if (index < 0)
                {
                    im.Fail(cpath, "unknown stratum \"" + v.asString() + "\" in set \"" + id + "\"");
                    return finish(false);
                }
                layer.cells[i] = static_cast<uint8_t>(index);
            }
            world.extraStrata.push_back(std::move(layer));
        }
    }

    // Regions: identity from the file, summaries recomputed below.
    struct FileSummary { int64_t cellCount, centreCell; Draoi::HexWorld::BiomeIndex primary; float purity; std::vector<int64_t> neighbours; };
    std::vector<FileSummary> fileSummaries;
    for (unsigned r = 0; r < regionCount; ++r)
    {
        const std::string path = Index("world.regions", r);
        const Json::Value& rj = (*regionsJson)[static_cast<Json::ArrayIndex>(r)];
        if (!rj.isObject()) { im.Fail(path, "must be an object"); return finish(false); }
        im.WarnUnknownFields(rj, path, { "id", "stratum", "landmass", "is_island", "primary_biome", "purity", "cell_count", "centre_cell", "neighbours" });

        RegionRecord rec;
        int64_t id = 0, landmass = 0;
        FileSummary fs{};
        if (!im.ReadInt(rj, "id", path, 1, RegionTable::kMaxRegions, id)) { return finish(false); }
        if (id != static_cast<int64_t>(r) + 1)
        {
            im.Fail(path + ".id", "region ids must run 1, 2, 3, ... in order (expected " + std::to_string(r + 1) + ", got " + std::to_string(id) + ")");
            return finish(false);
        }
        if (!im.ReadEnum<StratumIndex>(rj, "stratum", path, parseStratum, "stratum", rec.stratum)) { return finish(false); }
        if (!im.ReadInt(rj, "landmass", path, 0, 255, landmass)) { return finish(false); }
        if (!rj.isMember("is_island")) { im.Fail(path + ".is_island", "required field is missing"); return finish(false); }
        if (!rj["is_island"].isBool()) { im.Fail(path + ".is_island", "must be true or false"); return finish(false); }
        if (!im.ReadBiome(rj, "primary_biome", path, fs.primary)) { return finish(false); }
        if (!im.ReadUnit(rj, "purity", path, fs.purity)) { return finish(false); }
        if (!im.ReadInt(rj, "cell_count", path, 0, 65535, fs.cellCount)) { return finish(false); }
        if (!im.ReadInt(rj, "centre_cell", path, 0, static_cast<int64_t>(expectedCells) - 1, fs.centreCell)) { return finish(false); }
        const Json::Value* neighbours = nullptr;
        if (!im.ReadArray(rj, "neighbours", path, neighbours)) { return finish(false); }
        for (Json::ArrayIndex k = 0; k < neighbours->size(); ++k)
        {
            const Json::Value& nj = (*neighbours)[k];
            const std::string npath = Index(path + ".neighbours", k);
            if (!nj.isNumeric() || nj.isBool() || !nj.isIntegral() || !nj.isInt64()) { im.Fail(npath, "must be a region id"); return finish(false); }
            const int64_t nb = nj.asInt64();
            if (nb < 1 || nb > static_cast<int64_t>(regionCount)) { im.Fail(npath, "region " + std::to_string(nb) + " does not exist"); return finish(false); }
            fs.neighbours.push_back(nb);
        }
        rec.id = static_cast<RegionId>(id);
        rec.landmass = static_cast<uint8_t>(landmass);
        rec.isIsland = rj["is_island"].asBool();
        world.regions.AddRegion(rec);
        fileSummaries.push_back(std::move(fs));
    }

    // Region table fields that cannot be derived from cells.
    if (!w->isMember("region_table"))
    {
        if (regionCount > 0) { im.Warn("world.region_table: missing; absorbed/fragment cells 0, not terrain-limited"); }
    }
    else
    {
        const Json::Value* t = nullptr;
        if (!im.ReadObject(*w, "region_table", "world", t)) { return finish(false); }
        im.WarnUnknownFields(*t, "world.region_table", { "absorbed_cells", "fragment_cells", "limited_by" });
        int64_t absorbed = 0, fragment = 0;
        if (!im.ReadInt(*t, "absorbed_cells", "world.region_table", 0, 65535, absorbed)) { return finish(false); }
        if (!im.ReadInt(*t, "fragment_cells", "world.region_table", 0, 65535, fragment)) { return finish(false); }
        if (!im.ReadEnum<StratumIndex>(*t, "limited_by", "world.region_table", parseStratum, "stratum", world.regions.limitedBy)) { return finish(false); }
        world.regions.absorbedCells = static_cast<uint16_t>(absorbed);
        world.regions.fragmentCells = static_cast<uint16_t>(fragment);
    }

    // Derived summaries: recompute with the generator's arithmetic; the recomputed value wins.
    RecomputeRegionRecords(world, *context.biomes);
    for (unsigned r = 0; r < regionCount; ++r)
    {
        const std::string path = Index("world.regions", r);
        const RegionRecord& rec = world.regions.regions[r];
        const FileSummary& fs = fileSummaries[r];
        if (rec.cellCount == 0) { im.Warn(path + ": region has no cells"); }
        if (fs.cellCount != static_cast<int64_t>(rec.cellCount))
        {
            im.Warn(path + ".cell_count: file " + std::to_string(fs.cellCount) + ", recomputed " + std::to_string(rec.cellCount));
        }
        if (fs.primary != rec.primaryBiome)
        {
            im.Warn(path + ".primary_biome: file " + context.biomes->IdText(fs.primary) + ", recomputed " + context.biomes->IdText(rec.primaryBiome));
        }
        if (fs.purity != rec.purity)
        {
            char buffer[96];
            std::snprintf(buffer, sizeof(buffer), ".purity: file %.9g, recomputed %.9g", static_cast<double>(fs.purity), static_cast<double>(rec.purity));
            im.Warn(path + buffer);
        }
        if (fs.centreCell != static_cast<int64_t>(rec.centreCell))
        {
            im.Warn(path + ".centre_cell: file " + std::to_string(fs.centreCell) + ", recomputed " + std::to_string(rec.centreCell));
        }
        bool sameNeighbours = fs.neighbours.size() == rec.neighbours.Size();
        for (size_t k = 0; sameNeighbours && k < fs.neighbours.size(); ++k)
        {
            sameNeighbours = fs.neighbours[k] == static_cast<int64_t>(rec.neighbours[static_cast<unsigned>(k)]);
        }
        if (!sameNeighbours) { im.Warn(path + ".neighbours: file list differs from the cells; recomputed list used"); }
    }

    // Bed elevation and basin table (version 3). Version 2 files carry neither: bed = surface, and the table is rebuilt
    // from the lakes alone (flag true) with one warning, so a v2 world still feeds hydrology.
    if (!hasBedAndBasins)
    {
        world.bedElevation.resize(expectedCells);
        for (size_t i = 0; i < expectedCells; ++i) { world.bedElevation[i] = cells[i].elevation; }
        BuildLakeOnlyBasins(world);
        im.Warn(std::string("world file ") + (context.sourceName.empty() ? "(unnamed)" : "\"" + context.sourceName + "\"") +
                " predates basin data (cow.world version 2); basins are lakes-only");
    }
    else
    {
        const Json::Value* bedJson = nullptr;
        if (!im.ReadArray(*w, "bed_elevation", "world", bedJson)) { return finish(false); }
        if (bedJson->size() != expectedCells)
        {
            im.Fail("world.bed_elevation", "Cell count mismatch: expected " + std::to_string(expectedCells) + ", got " + std::to_string(bedJson->size()));
            return finish(false);
        }
        world.bedElevation.resize(expectedCells);
        for (size_t i = 0; i < expectedCells; ++i)
        {
            const Json::Value& bv = (*bedJson)[static_cast<Json::ArrayIndex>(i)];
            const std::string bpath = Index("world.bed_elevation", i);
            if (!bv.isNumeric() || bv.isBool()) { im.Fail(bpath, "must be a number"); return finish(false); }
            const double d = bv.asDouble();
            if (!std::isfinite(d)) { im.Fail(bpath, "must be finite"); return finish(false); }
            if (d < 0.0 || d > 1.0) { im.Fail(bpath, "value is outside [0, 1]"); return finish(false); }
            world.bedElevation[i] = static_cast<float>(d);
        }

        const Json::Value* table = nullptr;
        if (!im.ReadObject(*w, "basin_table", "world", table)) { return finish(false); }
        im.WarnUnknownFields(*table, "world.basin_table", { "from_lakes_only", "basins" });
        if (!im.RequireMember(*table, "from_lakes_only", "world.basin_table")) { return finish(false); }
        if (!(*table)["from_lakes_only"].isBool()) { im.Fail("world.basin_table.from_lakes_only", "must be true or false"); return finish(false); }
        world.basinsFromLakesOnly = (*table)["from_lakes_only"].asBool();
        const Json::Value* basinsJson = nullptr;
        if (!im.ReadArray(*table, "basins", "world.basin_table", basinsJson)) { return finish(false); }
        const int64_t last = static_cast<int64_t>(expectedCells) - 1;
        for (Json::ArrayIndex b = 0; b < basinsJson->size(); ++b)
        {
            const std::string bpath = Index("world.basin_table.basins", b);
            const Json::Value& bj = (*basinsJson)[b];
            if (!bj.isObject()) { im.Fail(bpath, "must be an object"); return finish(false); }
            im.WarnUnknownFields(bj, bpath, { "cells", "spill_height", "spill_cell" });
            WorldBasin basin;
            const Json::Value* bc = nullptr;
            if (!im.ReadArray(bj, "cells", bpath, bc)) { return finish(false); }
            if (bc->empty()) { im.Fail(bpath + ".cells", "a basin must have at least one cell"); return finish(false); }
            for (Json::ArrayIndex k = 0; k < bc->size(); ++k)
            {
                const Json::Value& cv = (*bc)[k];
                const std::string cpath = Index(bpath + ".cells", k);
                if (!cv.isNumeric() || cv.isBool() || !cv.isIntegral() || !cv.isInt64()) { im.Fail(cpath, "must be a cell index"); return finish(false); }
                const int64_t ci = cv.asInt64();
                if (ci < 0 || ci > last) { im.Fail(cpath, "cell " + std::to_string(ci) + " is outside the grid (0.." + std::to_string(last) + ")"); return finish(false); }
                if (!basin.cells.empty() && ci <= basin.cells.back()) { im.Fail(cpath, "basin cells must be ascending with no duplicates"); return finish(false); }
                basin.cells.push_back(static_cast<int>(ci));
            }
            if (!im.RequireMember(bj, "spill_height", bpath)) { return finish(false); }
            const Json::Value& sh = bj["spill_height"];
            if (!sh.isNumeric() || sh.isBool()) { im.Fail(bpath + ".spill_height", "must be a number"); return finish(false); }
            if (!std::isfinite(sh.asDouble())) { im.Fail(bpath + ".spill_height", "must be finite"); return finish(false); }
            basin.spillHeight = static_cast<float>(sh.asDouble());
            int64_t spill = 0;
            if (!im.ReadInt(bj, "spill_cell", bpath, -1, last, spill)) { return finish(false); }
            if (spill >= 0 && std::binary_search(basin.cells.begin(), basin.cells.end(), static_cast<int>(spill)))
            {
                im.Fail(bpath + ".spill_cell", "spill cell " + std::to_string(spill) + " is inside the basin; the pour point lies outside it");
                return finish(false);
            }
            basin.spillCell = static_cast<int>(spill);
            world.basins.push_back(std::move(basin));
        }
    }

    // Sites.
    const Json::Value* sitesJson = nullptr;
    if (!im.ReadObject(*w, "sites", "world", sitesJson)) { return finish(false); }
    for (const std::string& key : sitesJson->getMemberNames())
    {
        const std::string kpath = "world.sites." + key;
        if (key.empty()) { im.Fail("world.sites", "site kind names must not be empty"); return finish(false); }
        if (key.size() > 63) { im.Fail(kpath.substr(0, 40) + "...", "site kind name is longer than 63 characters"); return finish(false); }
        uint32_t crc = 0;
        bool named = true;
        if (ParseCrcKey(key, crc)) { named = false; }
        else { crc = Dia::Core::StringCRC(key.c_str()).Value(); }

        const Json::Value& list = (*sitesJson)[key];
        if (!list.isArray()) { im.Fail(kpath, "must be an array of sites"); return finish(false); }
        if (!list.empty() && !named) { /* crc: keys carry no name */ }
        if (!IsRegisteredKind(context.registry, crc))
        {
            im.Warn(kpath + ": kind is not registered in this build; its sites are kept unchanged");
        }
        if (named && !world.sites.RememberKindName(crc, key))
        {
            im.Fail(kpath, "site kind name cannot be stored");
            return finish(false);
        }
        for (Json::ArrayIndex k = 0; k < list.size(); ++k)
        {
            const std::string spath = Index(kpath, k);
            const Json::Value& sj = list[k];
            if (!sj.isObject()) { im.Fail(spath, "must be an object"); return finish(false); }
            im.WarnUnknownFields(sj, spath, { "cell", "region", "variant", "flags" });
            int64_t cell = 0, region = 0, variant = 0, siteFlags = 0;
            if (!im.ReadInt(sj, "cell", spath, 0, static_cast<int64_t>(expectedCells) - 1, cell)) { return finish(false); }
            if (!im.ReadInt(sj, "region", spath, 0, 255, region)) { return finish(false); }
            if (region > static_cast<int64_t>(regionCount))
            {
                im.Fail(spath + ".region", "region " + std::to_string(region) + " does not exist (the world has " + std::to_string(regionCount) + " regions)");
                return finish(false);
            }
            if (!im.ReadInt(sj, "variant", spath, 0, 65535, variant)) { return finish(false); }
            if (!im.ReadInt(sj, "flags", spath, 0, 65535, siteFlags)) { return finish(false); }
            Site site;
            site.kindCrc = crc;
            site.cell = static_cast<uint32_t>(cell);
            site.region = static_cast<RegionId>(region);
            site.variant = static_cast<uint16_t>(variant);
            site.flags = static_cast<uint16_t>(siteFlags);
            if (!world.sites.Add(site))
            {
                im.Fail(spath + ".cell", "a site of kind " + key + " already exists at cell " + std::to_string(cell));
                return finish(false);
            }
            if (cells[cell].region != site.region)
            {
                im.Warn(spath + ".region: site says region " + std::to_string(region) + " but its cell is in region " + std::to_string(cells[cell].region));
            }
        }
    }

    out = std::move(world);
    return finish(true);
}

void BuildLakeOnlyBasins(WorldStructure& world)
{
    world.basins.clear();
    world.basinsFromLakesOnly = true;
    const int w = world.dimensions.width, h = world.dimensions.height;
    if (w <= 0 || h <= 0) { return; }
    const size_t n = static_cast<size_t>(w) * static_cast<size_t>(h);
    const Cell* cells = world.Cells();
    const Dia::Geometry2D::HexTopology topo(w, h);
    const auto neighbour = [&](size_t c, uint32_t d) -> int
    {
        const uint32_t nb = topo.NeighbourAt(static_cast<uint32_t>(c), d);
        return nb == Dia::Geometry2D::kNoCell ? -1 : static_cast<int>(nb);
    };
    const auto isLake = [&](size_t c) { return cells[c].waterSource == WaterSource::Lake; };

    std::vector<uint8_t> seen(n, 0);
    for (size_t start = 0; start < n; ++start)   // ascending start = components ordered by lowest cell index
    {
        if (!isLake(start) || seen[start] != 0) { continue; }
        WorldBasin basin;
        std::vector<size_t> stack{ start };
        seen[start] = 1;
        while (!stack.empty())
        {
            const size_t c = stack.back();
            stack.pop_back();
            basin.cells.push_back(static_cast<int>(c));
            for (uint32_t d = 0; d < 6; ++d)
            {
                const int nb = neighbour(c, d);
                if (nb >= 0 && isLake(static_cast<size_t>(nb)) && seen[static_cast<size_t>(nb)] == 0)
                {
                    seen[static_cast<size_t>(nb)] = 1;
                    stack.push_back(static_cast<size_t>(nb));
                }
            }
        }
        std::sort(basin.cells.begin(), basin.cells.end());
        basin.spillHeight = cells[basin.cells[0]].elevation;
        for (int c : basin.cells) { basin.spillHeight = std::max(basin.spillHeight, cells[c].elevation); }

        // Outflow rule (the generator's Lake.spillCell is the pour point just outside the lake, where the flow path to
        // the sea begins; the file keeps flow directions on river cells only). Candidates: non-lake neighbours of the
        // lake that are Ocean cells, or River cells whose own downstream does not point back into the lake. The lowest
        // elevation wins, ties go to the lowest cell index. No candidate: -1. Never a cell inside the lake.
        int best = -1;
        for (int c : basin.cells)
        {
            for (uint32_t d = 0; d < 6; ++d)
            {
                const int nb = neighbour(static_cast<size_t>(c), d);
                if (nb < 0 || isLake(static_cast<size_t>(nb))) { continue; }
                const Cell& nc = cells[nb];
                bool candidate = nc.waterSource == WaterSource::Ocean;
                if (nc.waterSource == WaterSource::River)
                {
                    candidate = true;
                    if (nc.downstream < 6)
                    {
                        const int down = neighbour(static_cast<size_t>(nb), nc.downstream);
                        candidate = !(down >= 0 && isLake(static_cast<size_t>(down)));
                    }
                }
                if (!candidate) { continue; }
                if (best < 0 || nc.elevation < cells[best].elevation || (nc.elevation == cells[best].elevation && nb < best)) { best = nb; }
            }
        }
        basin.spillCell = best;
        world.basins.push_back(std::move(basin));
    }
}

WorldImportResult ImportWorldText(const std::string& text, const WorldJsonContext& context, WorldStructure& out)
{
    // Last line of defence: hostile input must produce an error, never an exception out of the loader.
    try
    {
        return ImportWorldTextImpl(text, context, out);
    }
    catch (const std::exception& e)
    {
        WorldImportResult result;
        result.ok = false;
        result.error.field = "";
        result.error.message = std::string("internal error while reading the world: ") + e.what();
        return result;
    }
}

} // namespace HexWorld
} // namespace Draoi
