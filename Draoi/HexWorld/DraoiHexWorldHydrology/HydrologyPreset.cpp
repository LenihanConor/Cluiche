#include <DraoiHexWorldHydrology/HydrologyPreset.h>

#include <DiaCore/CRC/StringCRC.h>
#include <DraoiHexWorld/WorldCellFields.h>

#include <cmath>
#include <string>
#include <utility>

namespace Draoi {
namespace HexWorld {
namespace Hydrology {

using Dia::Core::StringCRC;

namespace {

const char* const kFillNames[kHydroFillFieldCount] = { "soilMoisture", "groundWater", "surfaceWater", "glacier", "ice" };

float ZeroFloat(const void*, uint32_t) { return 0.0f; }
bool  ZeroBool(const void*, uint32_t) { return false; }

bool Fail(PresetError& err, const std::string& key, const std::string& reason)
{
    err.key.SetText(key.c_str());
    err.reason.SetText(reason.c_str());
    return false;
}

std::string Index(const std::string& array, uint32_t i)
{
    return array + "[" + std::to_string(i) + "]";
}

bool CheckKeys(const Json::Value& obj, const char* const* allowed, uint32_t count, const std::string& path, PresetError& err)
{
    for (const std::string& name : obj.getMemberNames())
    {
        bool known = false;
        for (uint32_t i = 0; i < count; ++i)
            if (name == allowed[i]) { known = true; break; }
        if (!known)
            return Fail(err, path.empty() ? name : path + "." + name, "unknown key '" + name + "'");
    }
    return true;
}

bool ReadFloat(const Json::Value& v, const std::string& key, float& out, PresetError& err)
{
    if (!v.isNumeric()) return Fail(err, key, "'" + key + "' must be a number");
    const double d = v.asDouble();
    if (!std::isfinite(d)) return Fail(err, key, "'" + key + "' must be finite");
    out = static_cast<float>(d);
    return true;
}

// Fill bounds: fractions are in [0, 1]; absolute values are >= 0 and <= kMaxFillAbsolute.
constexpr float kMaxFillAbsolute = 10000.0f;

bool ReadRanged(const Json::Value& v, const std::string& key, float lo, float hi, float& out, PresetError& err)
{
    if (!ReadFloat(v, key, out, err)) return false;
    if (out < lo || out > hi)
        return Fail(err, key, "'" + key + "' must be in [" + std::to_string(lo) + ", " + std::to_string(hi) + "], got " + std::to_string(out));
    return true;
}

bool ReadWeeks(const Json::Value& v, const std::string& key, uint32_t& out, PresetError& err)
{
    if (!v.isIntegral()) return Fail(err, key, "'" + key + "' must be an integer");
    const Json::Int64 w = v.asInt64();
    if (w < 1 || w > kMaxPresetWeeks) return Fail(err, key, "'" + key + "' must be in [1, 5200], got " + std::to_string(w));
    out = static_cast<uint32_t>(w);
    return true;
}

bool ReadSelector(const Json::Value& v, const CellSelectorSet& set, const std::string& key, uint32_t& index,
                  Dia::Core::Containers::String64& name, PresetError& err)
{
    if (!v.isString()) return Fail(err, key, "'" + key + "' must be a selector name string");
    const std::string s = v.asString();
    const int found = set.FindSelector(StringCRC(s.c_str()));
    if (found < 0) return Fail(err, key, "unknown selector '" + s + "' named by '" + key + "'");
    index = static_cast<uint32_t>(found);
    name.SetText(s.c_str());
    return true;
}

bool LoadFills(const Json::Value& arr, const CellSelectorSet& set, HydrologyPreset& out, PresetError& err)
{
    static const char* const kAllowed[] = { "field", "value", "fraction", "where" };
    if (!arr.isArray()) return Fail(err, "fills", "'fills' must be an array");
    if (arr.size() > kMaxPresetFills) return Fail(err, "fills", "at most 16 fills");
    out.fills.Reserve(arr.size());
    for (uint32_t i = 0; i < arr.size(); ++i)
    {
        const std::string path = Index("fills", i);
        const Json::Value& f = arr[i];
        if (!f.isObject()) return Fail(err, path, "'" + path + "' must be an object");
        if (!CheckKeys(f, kAllowed, 4, path, err)) return false;

        PresetFill fill;
        if (!f.isMember("field")) return Fail(err, path + ".field", "missing key 'field'");
        if (!f["field"].isString()) return Fail(err, path + ".field", "'field' must be a string");
        const std::string fieldName = f["field"].asString();
        int fieldIndex = -1;
        for (uint32_t k = 0; k < kHydroFillFieldCount; ++k)
            if (fieldName == kFillNames[k]) { fieldIndex = static_cast<int>(k); break; }
        if (fieldIndex < 0) return Fail(err, path + ".field", "unknown field '" + fieldName + "'");
        fill.field = static_cast<HydroFillField>(fieldIndex);

        const bool hasValue = f.isMember("value");
        const bool hasFraction = f.isMember("fraction");
        if (hasValue == hasFraction) return Fail(err, path + ".value", "a fill needs exactly one of 'value' or 'fraction'");
        if (hasFraction)
        {
            if (fill.field != HydroFillField::SoilMoisture && fill.field != HydroFillField::GroundWater)
                return Fail(err, path + ".fraction", "'fraction' is only valid for soilMoisture and groundWater");
            fill.isFraction = true;
            if (!ReadRanged(f["fraction"], path + ".fraction", 0.0f, 1.0f, fill.value, err)) return false;
        }
        else if (!ReadRanged(f["value"], path + ".value", 0.0f, kMaxFillAbsolute, fill.value, err)) return false;

        if (!f.isMember("where")) return Fail(err, path + ".where", "missing key 'where'");
        if (!ReadSelector(f["where"], set, path + ".where", fill.selector, fill.selectorName, err)) return false;
        out.fills.Add(fill);
    }
    return true;
}

bool LoadBasinFills(const Json::Value& arr, const CellSelectorSet& set, HydrologyPreset& out, PresetError& err)
{
    static const char* const kAllowed[] = { "where", "fraction" };
    if (!arr.isArray()) return Fail(err, "basinFill", "'basinFill' must be an array");
    out.basinFills.Reserve(arr.size());
    for (uint32_t i = 0; i < arr.size(); ++i)
    {
        const std::string path = Index("basinFill", i);
        const Json::Value& f = arr[i];
        if (!f.isObject()) return Fail(err, path, "'" + path + "' must be an object");
        if (!CheckKeys(f, kAllowed, 2, path, err)) return false;
        PresetBasinFill b;
        if (!f.isMember("where")) return Fail(err, path + ".where", "missing key 'where'");
        if (!ReadSelector(f["where"], set, path + ".where", b.selector, b.selectorName, err)) return false;
        if (!f.isMember("fraction")) return Fail(err, path + ".fraction", "missing key 'fraction'");
        if (!ReadRanged(f["fraction"], path + ".fraction", 0.0f, 1.0f, b.fraction, err)) return false;
        out.basinFills.Add(b);
    }
    return true;
}

bool LoadInput(const Json::Value& v, bool allowAmplitude, const CellSelectorSet& set, const std::string& path,
               PhaseInput& out, PresetError& err)
{
    static const char* const kAllowed[] = { "base", "where", "seasonAmplitude" };
    if (!v.isObject()) return Fail(err, path, "'" + path + "' must be an object");
    if (!CheckKeys(v, kAllowed, 3, path, err)) return false;
    out.present = true;
    if (!v.isMember("base")) return Fail(err, path + ".base", "missing key 'base'");
    if (!ReadFloat(v["base"], path + ".base", out.base, err)) return false;
    if (v.isMember("seasonAmplitude"))
    {
        if (!allowAmplitude) return Fail(err, path + ".seasonAmplitude", "'seasonAmplitude' is only valid for temperature and waterToGround");
        out.hasSeasonAmplitude = true;
        if (!ReadFloat(v["seasonAmplitude"], path + ".seasonAmplitude", out.seasonAmplitude, err)) return false;
    }
    if (v.isMember("where"))
    {
        const Json::Value& w = v["where"];
        if (!w.isArray()) return Fail(err, path + ".where", "'where' must be an array");
        if (w.size() > kMaxInputWhere) return Fail(err, path + ".where", "at most 8 'where' entries");
        for (uint32_t i = 0; i < w.size(); ++i)
        {
            static const char* const kWhereKeys[] = { "selector", "value" };
            const std::string wp = Index(path + ".where", i);
            if (!w[i].isObject()) return Fail(err, wp, "'" + wp + "' must be an object");
            if (!CheckKeys(w[i], kWhereKeys, 2, wp, err)) return false;
            PresetWhere& e = out.where[i];
            if (!w[i].isMember("selector")) return Fail(err, wp + ".selector", "missing key 'selector'");
            if (!ReadSelector(w[i]["selector"], set, wp + ".selector", e.selector, e.selectorName, err)) return false;
            if (!w[i].isMember("value")) return Fail(err, wp + ".value", "missing key 'value'");
            if (!ReadFloat(w[i]["value"], wp + ".value", e.value, err)) return false;
            out.whereCount = i + 1;
        }
    }
    return true;
}

bool LoadMelt(const Json::Value& v, const CellSelectorSet& set, const std::string& path, PresetMelt& out, PresetError& err)
{
    static const char* const kAllowed[] = { "where", "perWeek", "weeks" };
    if (!v.isObject()) return Fail(err, path, "'" + path + "' must be an object");
    if (!CheckKeys(v, kAllowed, 3, path, err)) return false;
    out.present = true;
    if (!v.isMember("where")) return Fail(err, path + ".where", "missing key 'where'");
    if (!ReadSelector(v["where"], set, path + ".where", out.selector, out.selectorName, err)) return false;
    if (!v.isMember("perWeek")) return Fail(err, path + ".perWeek", "missing key 'perWeek'");
    if (!ReadFloat(v["perWeek"], path + ".perWeek", out.perWeek, err)) return false;
    if (!v.isMember("weeks")) return Fail(err, path + ".weeks", "missing key 'weeks'");
    return ReadWeeks(v["weeks"], path + ".weeks", out.weeks, err);
}

bool LoadPhases(const Json::Value& arr, const CellSelectorSet& set, HydrologyPreset& out, PresetError& err)
{
    static const char* const kAllowed[] = { "weeks", "waterToGround", "temperature", "snowPack", "glacierInput", "melt" };
    if (!arr.isArray()) return Fail(err, "phases", "'phases' must be an array");
    if (arr.size() > kMaxPresetPhases) return Fail(err, "phases", "at most 16 phases");
    out.phases.Reserve(arr.size());
    for (uint32_t i = 0; i < arr.size(); ++i)
    {
        const std::string path = Index("phases", i);
        const Json::Value& p = arr[i];
        if (!p.isObject()) return Fail(err, path, "'" + path + "' must be an object");
        if (!CheckKeys(p, kAllowed, 6, path, err)) return false;

        PresetPhase phase;
        if (!p.isMember("weeks")) return Fail(err, path + ".weeks", "missing key 'weeks'");
        if (!ReadWeeks(p["weeks"], path + ".weeks", phase.weeks, err)) return false;
        if (p.isMember("waterToGround") && !LoadInput(p["waterToGround"], true, set, path + ".waterToGround", phase.waterToGround, err)) return false;
        if (p.isMember("temperature") && !LoadInput(p["temperature"], true, set, path + ".temperature", phase.temperature, err)) return false;
        if (p.isMember("snowPack") && !LoadInput(p["snowPack"], false, set, path + ".snowPack", phase.snowPack, err)) return false;
        if (p.isMember("glacierInput") && !LoadInput(p["glacierInput"], false, set, path + ".glacierInput", phase.glacierInput, err)) return false;
        if (p.isMember("melt") && !LoadMelt(p["melt"], set, path + ".melt", phase.melt, err)) return false;
        out.phases.Add(phase);
    }
    return true;
}

} // namespace

const char* HydroFillFieldName(HydroFillField field)
{
    return kFillNames[static_cast<uint32_t>(field)];
}

void RegisterHydrologyPresetFieldVocabulary(WorldCellFields& fields)
{
    FieldReader f{};
    f.getFloat = &ZeroFloat;
    FieldReader b{};
    b.getBool = &ZeroBool;
    const StringCRC terrain("terrain");
    fields.Register(terrain, StringCRC("elevation"), f);
    fields.Register(terrain, StringCRC("latitude"), f);
    fields.Register(terrain, StringCRC("water_source"), f);
    fields.Register(terrain, StringCRC("flow_direction"), f);
    fields.Register(terrain, StringCRC("is_river"), b);
    fields.Register(terrain, StringCRC("is_protected"), b);

    const StringCRC hydro("hydro");
    for (const char* name : { "surface_water", "soil_moisture", "ground_water", "river_flow", "open_water", "ice",
                              "glacier", "passability", "basin_kind" })
        fields.Register(hydro, StringCRC(name), f);
    FieldReader flooded{};
    flooded.getFloat = &ZeroFloat;
    flooded.getBool = &ZeroBool;
    fields.Register(hydro, StringCRC("flooded"), flooded);
}

bool LoadHydrologyPreset(const Json::Value& doc, const WorldCellFields& baseFields, HydrologyPreset& out, PresetError& err)
{
    static const char* const kTopKeys[] = { "format", "version", "name", "startWeek", "derived", "selectors", "fills", "basinFill", "phases" };

    if (!doc.isObject()) return Fail(err, "$", "a hydrology preset must be a JSON object");
    if (!CheckKeys(doc, kTopKeys, 9, "", err)) return false;

    if (!doc["format"].isString() || doc["format"].asString() != kHydrologyPresetFormat)
        return Fail(err, "format", std::string("'format' must be \"") + kHydrologyPresetFormat + "\"");
    if (!doc["version"].isIntegral() || doc["version"].asInt64() != kHydrologyPresetVersion)
        return Fail(err, "version", "'version' must be " + std::to_string(kHydrologyPresetVersion));

    HydrologyPreset local;

    if (!doc["name"].isString()) return Fail(err, "name", "'name' must be a string");
    const std::string name = doc["name"].asString();
    if (name.empty() || name.size() >= Dia::Core::Containers::String64::Capacity())
        return Fail(err, "name", "'name' must be 1-63 characters");
    local.name.SetText(name.c_str());

    if (doc.isMember("startWeek"))
    {
        if (!doc["startWeek"].isIntegral()) return Fail(err, "startWeek", "'startWeek' must be an integer");
        const Json::Int64 w = doc["startWeek"].asInt64();
        if (w < 0 || w > 51) return Fail(err, "startWeek", "'startWeek' must be in [0, 51]");
        local.startWeek = static_cast<uint32_t>(w);
    }

    {
        Json::Value block(Json::objectValue);
        if (doc.isMember("derived")) block["derived"] = doc["derived"];
        if (doc.isMember("selectors")) block["selectors"] = doc["selectors"];
        SelectorError se;
        if (!local.selectors.Load(block, baseFields, se))
        {
            const std::string kind = se.kind.AsCStr();
            const std::string item = se.item.AsCStr();
            const std::string prefix = kind == "derived" ? "derived" : "selectors";
            const std::string key = (kind == "block" || item == prefix || item.empty()) ? prefix : prefix + "." + item;
            return Fail(err, key, se.reason.AsCStr());
        }
    }

    if (doc.isMember("fills") && !LoadFills(doc["fills"], local.selectors, local, err)) return false;
    if (doc.isMember("basinFill") && !LoadBasinFills(doc["basinFill"], local.selectors, local, err)) return false;
    if (doc.isMember("phases") && !LoadPhases(doc["phases"], local.selectors, local, err)) return false;
    if (local.TotalWeeks() > kMaxPresetWeeks)
        return Fail(err, "phases", "total phase weeks must be at most 5200, got " + std::to_string(local.TotalWeeks()));

    out = std::move(local);
    return true;
}

bool LoadHydrologyPreset(const Json::Value& doc, HydrologyPreset& out, PresetError& err)
{
    WorldCellFields fields;
    RegisterHydrologyPresetFieldVocabulary(fields);
    return LoadHydrologyPreset(doc, fields, out, err);
}

} // namespace Hydrology
} // namespace HexWorld
} // namespace Draoi
