#include <DraoiHexWorldWeather/WeatherPreset.h>

#include <DiaCore/CRC/StringCRC.h>
#include <DraoiHexWorld/WorldCellFields.h>

#include <cmath>
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <string>
#include <utility>

namespace Draoi {
namespace HexWorld {
namespace Weather {

using Dia::Core::StringCRC;

namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kTwoPi = 2.0 * kPi;

struct FieldInfo
{
    const char* name;
    float       minValue;
    float       maxValue;
};

// TODO: replace with the weather layer sidecar entries (Global/Weather/weather_layers.schema.json) once Draoi has a sidecar accessor.
const FieldInfo kFields[kWeatherFieldCount] = {
    { "moisture",        0.0f, 1.0f },
    { "temperature",     0.0f, 1.0f },
    { "pressure",        0.0f, 1.0f },
    { "windDirection",   0.0f, static_cast<float>(kTwoPi) },   // upper bound exclusive
    { "windSpeed",       0.0f, 1.0f },
    { "precipitation",   0.0f, 1.0f },
    { "cloudCover",      0.0f, 1.0f },
    { "waterToGround",   0.0f, 2.0f },
    { "snowPack",        0.0f, 1.0f },
    { "pressureAnomaly", -0.5f, 0.5f },
};

struct KindInfo
{
    const char* name;
    ForcingKind kind;
};

const KindInfo kKinds[kForcingKindCount] = {
    { "PressureHold", ForcingKind::PressureHold },
    { "MoistureHold", ForcingKind::MoistureHold },
    { "Rain",         ForcingKind::Rain },
    { "WindOverride", ForcingKind::WindOverride },
};

const char* const kSeasonNames[kSeasonCount] = { "Spring", "Summer", "Autumn", "Winter" };

float ZeroFloat(const void*, uint32_t) { return 0.0f; }
bool  ZeroBool(const void*, uint32_t) { return false; }

bool Fail(PresetError& err, const std::string& key, const std::string& reason)
{
    err.key.SetText(key.c_str());
    err.reason.SetText(reason.c_str());
    return false;
}

std::string Index(const char* array, uint32_t i)
{
    return std::string(array) + "[" + std::to_string(i) + "]";
}

// Every member of `obj` must be one of `allowed`. Names the first unknown key.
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

bool ReadNumber(const Json::Value& v, const std::string& key, double& out, PresetError& err)
{
    if (!v.isNumeric()) return Fail(err, key, "'" + key + "' must be a number");
    out = v.asDouble();
    if (!std::isfinite(out)) return Fail(err, key, "'" + key + "' must be finite");
    return true;
}

// weeks: integer in [0, 65535].
bool ReadWeeks(const Json::Value& v, const std::string& key, uint16_t& out, PresetError& err)
{
    if (!v.isIntegral()) return Fail(err, key, "'" + key + "' must be an integer");
    const Json::Int64 w = v.asInt64();
    if (w < 0 || w > 0xFFFF) return Fail(err, key, "'" + key + "' must be in [0, 65535], got " + std::to_string(w));
    out = static_cast<uint16_t>(w);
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

float DegreesToRadians(double degrees)
{
    double r = std::fmod(degrees * kPi / 180.0, kTwoPi);
    if (r < 0.0) r += kTwoPi;
    float f = static_cast<float>(r);
    if (f >= static_cast<float>(kTwoPi)) f = 0.0f;
    return f;
}

bool LoadFills(const Json::Value& arr, const CellSelectorSet& set, WeatherPreset& out, PresetError& err)
{
    static const char* const kAllowed[] = { "field", "value", "where" };
    if (!arr.isArray()) return Fail(err, "fills", "'fills' must be an array");
    out.fills.Reserve(arr.size());   // DynamicArray does not grow on Add
    for (uint32_t i = 0; i < arr.size(); ++i)
    {
        const std::string path = Index("fills", i);
        const Json::Value& f = arr[i];
        if (!f.isObject()) return Fail(err, path, "'" + path + "' must be an object");
        if (!CheckKeys(f, kAllowed, 3, path, err)) return false;

        PresetFill fill;
        if (!f.isMember("field")) return Fail(err, path + ".field", "missing key 'field'");
        if (!f["field"].isString()) return Fail(err, path + ".field", "'field' must be a string");
        const std::string fieldName = f["field"].asString();
        int fieldIndex = -1;
        for (uint32_t k = 0; k < kWeatherFieldCount; ++k)
            if (fieldName == kFields[k].name) { fieldIndex = static_cast<int>(k); break; }
        if (fieldIndex < 0) return Fail(err, path + ".field", "unknown field '" + fieldName + "'");
        fill.field = static_cast<WeatherField>(fieldIndex);

        if (!f.isMember("value")) return Fail(err, path + ".value", "missing key 'value'");
        double value = 0.0;
        if (!ReadNumber(f["value"], path + ".value", value, err)) return false;
        if (!FillValueInRange(fill.field, static_cast<float>(value)))
            return Fail(err, path + ".value", "value " + std::to_string(value) + " is out of range for field '" + fieldName + "'");
        fill.value = static_cast<float>(value);

        if (!f.isMember("where")) return Fail(err, path + ".where", "missing key 'where'");
        if (!ReadSelector(f["where"], set, path + ".where", fill.selector, fill.selectorName, err)) return false;
        out.fills.Add(fill);
    }
    return true;
}

bool LoadForcings(const Json::Value& arr, const CellSelectorSet& set, WeatherPreset& out, PresetError& err)
{
    static const char* const kAllowed[] = { "kind", "where", "value", "angleDegrees", "direction", "speed", "weeks" };
    if (!arr.isArray()) return Fail(err, "forcings", "'forcings' must be an array");
    out.forcings.Reserve(arr.size());   // DynamicArray does not grow on Add
    for (uint32_t i = 0; i < arr.size(); ++i)
    {
        const std::string path = Index("forcings", i);
        const Json::Value& f = arr[i];
        if (!f.isObject()) return Fail(err, path, "'" + path + "' must be an object");
        if (!CheckKeys(f, kAllowed, 7, path, err)) return false;

        PresetForcing forcing;
        if (!f.isMember("kind")) return Fail(err, path + ".kind", "missing key 'kind'");
        if (!f["kind"].isString()) return Fail(err, path + ".kind", "'kind' must be a string");
        const std::string kindName = f["kind"].asString();
        bool kindFound = false;
        for (const KindInfo& k : kKinds)
            if (kindName == k.name) { forcing.kind = k.kind; kindFound = true; break; }
        if (!kindFound) return Fail(err, path + ".kind", "unknown forcing kind '" + kindName + "'");

        if (!f.isMember("where")) return Fail(err, path + ".where", "missing key 'where'");
        if (!ReadSelector(f["where"], set, path + ".where", forcing.selector, forcing.selectorName, err)) return false;

        if (!f.isMember("weeks")) return Fail(err, path + ".weeks", "missing key 'weeks'");
        if (!ReadWeeks(f["weeks"], path + ".weeks", forcing.weeks, err)) return false;

        if (forcing.kind == ForcingKind::WindOverride)
        {
            if (f.isMember("value")) return Fail(err, path + ".value", "'value' is not valid for a WindOverride (use angleDegrees or direction, and speed)");
            const bool hasAngle = f.isMember("angleDegrees");
            const bool hasDirection = f.isMember("direction");
            if (hasAngle && hasDirection)
                return Fail(err, path + ".direction", "a WindOverride takes angleDegrees or direction, not both");
            if (!hasAngle && !hasDirection)
                return Fail(err, path + ".direction", "a WindOverride needs angleDegrees or direction");
            if (hasAngle)
            {
                double degrees = 0.0;
                if (!ReadNumber(f["angleDegrees"], path + ".angleDegrees", degrees, err)) return false;
                forcing.direction = WindDirectionSpec::Absolute;
                forcing.angleRadians = DegreesToRadians(degrees);
            }
            else
            {
                if (!f["direction"].isString()) return Fail(err, path + ".direction", "'direction' must be \"inland\" or \"seaward\"");
                const std::string d = f["direction"].asString();
                if (d == "inland") forcing.direction = WindDirectionSpec::Inland;
                else if (d == "seaward") forcing.direction = WindDirectionSpec::Seaward;
                else return Fail(err, path + ".direction", "'direction' must be \"inland\" or \"seaward\", got '" + d + "'");
            }
            if (!f.isMember("speed")) return Fail(err, path + ".speed", "missing key 'speed'");
            double speed = 0.0;
            if (!ReadNumber(f["speed"], path + ".speed", speed, err)) return false;
            if (speed < 0.0 || speed > 1.0) return Fail(err, path + ".speed", "speed must be in [0, 1], got " + std::to_string(speed));
            forcing.speed = static_cast<float>(speed);
        }
        else
        {
            for (const char* banned : { "angleDegrees", "direction", "speed" })
                if (f.isMember(banned))
                    return Fail(err, path + "." + banned, std::string("'") + banned + "' is only valid for a WindOverride");
            if (forcing.weeks == 0) return Fail(err, path + ".weeks", "weeks must be >= 1 for kind '" + kindName + "'");
            if (!f.isMember("value")) return Fail(err, path + ".value", "missing key 'value'");
            double value = 0.0;
            if (!ReadNumber(f["value"], path + ".value", value, err)) return false;
            if (value < 0.0 || value > 1.0) return Fail(err, path + ".value", "value must be in [0, 1], got " + std::to_string(value));
            forcing.value = static_cast<float>(value);
        }
        out.forcings.Add(forcing);
    }
    return true;
}

// climate: { "cycles": { "<id>": { "enabled": bool, "pinned_phase_days": uint32 } } }. Ids are checked against the loaded
// cycle file at apply time, not here.
bool LoadClimateBlock(const Json::Value& block, WeatherPreset& local, PresetError& err)
{
    static const char* const kClimateKeys[] = { "cycles" };
    static const char* const kCycleKeys[] = { "enabled", "pinned_phase_days" };
    if (!block.isObject()) return Fail(err, "climate", "'climate' must be an object");
    if (!CheckKeys(block, kClimateKeys, 1, "climate", err)) return false;
    local.hasClimate = true;
    if (!block.isMember("cycles")) return true;
    const Json::Value& cycles = block["cycles"];
    if (!cycles.isObject()) return Fail(err, "climate.cycles", "'climate.cycles' must be an object");
    local.cycles.Reserve(static_cast<unsigned int>(cycles.size()));
    for (const std::string& id : cycles.getMemberNames())
    {
        const std::string path = "climate.cycles." + id;
        if (id.empty() || id.size() > 31) return Fail(err, path, "a cycle id must be 1-31 characters");
        const Json::Value& entry = cycles[id];
        if (!entry.isObject()) return Fail(err, path, "'" + path + "' must be an object");
        if (!CheckKeys(entry, kCycleKeys, 2, path, err)) return false;
        PresetCycle c;
        std::snprintf(c.idText, sizeof(c.idText), "%s", id.c_str());
        c.id = Dia::Core::StringCRC(c.idText);
        if (entry.isMember("enabled"))
        {
            if (!entry["enabled"].isBool()) return Fail(err, path + ".enabled", "'enabled' must be a boolean");
            c.enabled = entry["enabled"].asBool();
        }
        if (entry.isMember("pinned_phase_days"))
        {
            const Json::Value& v = entry["pinned_phase_days"];
            if (!v.isIntegral() || v.asInt64() < 0 || v.asInt64() > 4294967295LL)
                return Fail(err, path + ".pinned_phase_days", "'pinned_phase_days' must be an integer in [0, 4294967295]");
            c.hasPinned = true;
            c.pinnedPhaseDays = static_cast<uint32_t>(v.asInt64());
        }
        local.cycles.Add(c);
    }
    return true;
}


} // namespace

const char* WeatherFieldName(WeatherField field)
{
    return kFields[static_cast<uint32_t>(field)].name;
}

void WeatherFieldRange(WeatherField field, float& outMin, float& outMax)
{
    outMin = kFields[static_cast<uint32_t>(field)].minValue;
    outMax = kFields[static_cast<uint32_t>(field)].maxValue;
}

bool FillValueInRange(WeatherField field, float value)
{
    float lo = 0.0f, hi = 0.0f;
    WeatherFieldRange(field, lo, hi);
    if (!(value >= lo)) return false;                       // also rejects NaN
    if (field == WeatherField::WindDirection) return value < hi;
    return value <= hi;
}

void RegisterPresetFieldVocabulary(WorldCellFields& fields)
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
}

bool LoadWeatherPreset(const Json::Value& doc, const WorldCellFields& baseFields, WeatherPreset& out, PresetError& err)
{
    static const char* const kTopKeys[] = { "format", "version", "name", "season", "derived", "selectors", "fills", "forcings", "parameters", "climate" };

    if (!doc.isObject()) return Fail(err, "$", "a weather preset must be a JSON object");
    if (!CheckKeys(doc, kTopKeys, 10, "", err)) return false;

    if (!doc["format"].isString() || doc["format"].asString() != kWeatherPresetFormat)
        return Fail(err, "format", std::string("'format' must be \"") + kWeatherPresetFormat + "\"");
    if (!doc["version"].isIntegral() || doc["version"].asInt64() != kWeatherPresetVersion)
        return Fail(err, "version", "'version' must be " + std::to_string(kWeatherPresetVersion));

    WeatherPreset local;

    if (!doc["name"].isString()) return Fail(err, "name", "'name' must be a string");
    const std::string name = doc["name"].asString();
    if (name.empty() || name.size() >= Dia::Core::Containers::String64::Capacity())
        return Fail(err, "name", "'name' must be 1-63 characters");
    local.name.SetText(name.c_str());

    if (!doc["season"].isString()) return Fail(err, "season", "'season' must be one of Spring, Summer, Autumn, Winter");
    {
        const std::string s = doc["season"].asString();
        bool found = false;
        for (uint32_t i = 0; i < kSeasonCount; ++i)
            if (s == kSeasonNames[i]) { local.season = static_cast<Season>(i); found = true; break; }
        if (!found) return Fail(err, "season", "unknown season '" + s + "'");
    }

    // The kit owns the selector grammar and its validation (slots/fields, derived cycles, caps).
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
    if (doc.isMember("forcings") && !LoadForcings(doc["forcings"], local.selectors, local, err)) return false;

    if (doc.isMember("parameters"))
    {
        if (!doc["parameters"].isObject()) return Fail(err, "parameters", "'parameters' must be an object");
        local.parameters = doc["parameters"];   // opaque sparse pack, applied later (ApplyPack)
    }

    if (doc.isMember("climate") && !LoadClimateBlock(doc["climate"], local, err)) return false;

    out = std::move(local);
    return true;
}

bool LoadWeatherPreset(const Json::Value& doc, WeatherPreset& out, PresetError& err)
{
    WorldCellFields fields;
    RegisterPresetFieldVocabulary(fields);
    return LoadWeatherPreset(doc, fields, out, err);
}

} // namespace Weather
} // namespace HexWorld
} // namespace Draoi
