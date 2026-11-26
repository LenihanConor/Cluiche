#include <DraoiHexWorldWeather/ClimateCycleFile.h>

#include <DiaObservation/Log/DiaLog.h>

#include <cmath>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>

namespace Draoi {
namespace HexWorld {
namespace Weather {

namespace
{
    struct Range { double min = 0.0; double max = 0.0; double def = 0.0; };

    // Thrown-free early exit: every check returns false after filling the error.
    struct Ctx
    {
        const Json::Value& sidecar;
        const char*        file;
        ClimateCycleError& err;

        bool Fail(const std::string& path, const char* reason)
        {
            err.file.SetText(file != nullptr ? file : "");
            err.path.SetText(path.c_str());
            err.reason.SetText(reason);
            return false;
        }

        // Range of sidecar entry `climate_cycles[].<column>`.
        bool Lookup(const char* column, Range& out)
        {
            const std::string key = std::string("climate_cycles[].") + column;
            const Json::Value& entries = sidecar["entries"];
            if (entries.isArray())
            {
                for (const Json::Value& e : entries)
                {
                    if (e.isObject() && e["key"].isString() && e["key"].asString() == key)
                    {
                        if (!e["min"].isNumeric() || !e["max"].isNumeric()) { break; }
                        out.min = e["min"].asDouble();
                        out.max = e["max"].asDouble();
                        out.def = e["default"].isNumeric() ? e["default"].asDouble() : 0.0;
                        return true;
                    }
                }
            }
            return Fail("sidecar", (std::string("sidecar has no range for ") + key).c_str());
        }

        // A finite JSON number inside the sidecar range of `column`.
        bool Number(const Json::Value& v, const std::string& path, const char* column, double& out, bool integer)
        {
            Range r;
            if (!Lookup(column, r)) { return false; }
            if (!v.isNumeric()) { return Fail(path, "value is not a number"); }
            const double d = v.asDouble();
            if (!std::isfinite(d)) { return Fail(path, "value is not finite"); }
            if (integer && d != std::floor(d)) { return Fail(path, "value must be an integer"); }
            if (d < r.min || d > r.max) { return Fail(path, "value outside the sidecar range"); }
            out = d;
            return true;
        }

        bool NoUnknownKeys(const Json::Value& obj, const std::string& path, const char* const* known, size_t count)
        {
            for (const std::string& k : obj.getMemberNames())
            {
                bool ok = false;
                for (size_t i = 0; i < count; ++i) { if (k == known[i]) { ok = true; break; } }
                if (!ok) { return Fail(path.empty() ? k : path + "." + k, "unknown key"); }
            }
            return true;
        }
    };

    bool ValidId(const std::string& s)
    {
        if (s.empty() || s.size() > kMaxCycleIdLength) { return false; }
        for (char c : s)
        {
            if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_')) { return false; }
        }
        return true;
    }

    bool ParseShape(Ctx& c, const Json::Value& rec, const std::string& rp, ClimateCycleDef& def)
    {
        const std::string sp = rp + ".shape";
        if (!rec.isMember("shape")) { return c.Fail(sp, "shape is required"); }
        const Json::Value& js = rec["shape"];
        if (!js.isString()) { return c.Fail(sp, "shape must be a string (SINE or KEYFRAME)"); }

        const std::string kp = rp + ".keyframes";
        if (js.asString() == "SINE")
        {
            def.shape = CycleShape::Sine;
            if (rec.isMember("keyframes")) { return c.Fail(kp, "a SINE shape takes no keyframes"); }
            return true;
        }
        if (js.asString() != "KEYFRAME") { return c.Fail(sp, "unknown shape (expected SINE or KEYFRAME)"); }
        def.shape = CycleShape::Keyframe;

        if (!rec.isMember("keyframes")) { return c.Fail(kp, "a KEYFRAME shape needs a keyframes array"); }
        const std::string pp = kp;
        if (!rec["keyframes"].isArray()) { return c.Fail(pp, "keyframes must be an array of {u, value} records"); }
        const Json::Value& pts = rec["keyframes"];
        if (pts.size() < kMinCycleKeyframes || pts.size() > kMaxCycleKeyframes) { return c.Fail(pp, "keyframe count must be 2 to 64"); }

        double prevU = 0.0;
        for (Json::ArrayIndex i = 0; i < pts.size(); ++i)
        {
            const std::string ip = pp + "[" + std::to_string(i) + "]";
            const Json::Value& pt = pts[i];
            if (!pt.isObject()) { return c.Fail(ip, "a keyframe must be an object {u, value}"); }
            static const char* const kPointKeys[] = { "u", "value" };
            if (!c.NoUnknownKeys(pt, ip, kPointKeys, 2)) { return c.Fail(ip, "a keyframe has only the keys u and value"); }

            if (!pt.isMember("u") || !pt["u"].isNumeric() || !std::isfinite(pt["u"].asDouble())) { return c.Fail(ip + ".u", "u must be a finite number"); }
            double u = pt["u"].asDouble();
            double value = 0.0;
            if (!pt.isMember("value")) { return c.Fail(ip + ".value", "value is required"); }
            if (!c.Number(pt["value"], ip + ".value", "keyframes[].value", value, false)) { return false; }

            if (i == 0 && u != 0.0) { return c.Fail(ip + ".u", "first u must be 0"); }
            if (i > 0 && !(u > prevU)) { return c.Fail(ip + ".u", "u must be strictly increasing"); }
            if (u > 1.0) { return c.Fail(ip + ".u", "u must not exceed 1"); }
            if (i + 1 == pts.size() && u != 1.0) { return c.Fail(ip + ".u", "last u must be 1"); }
            prevU = u;

            CycleKeyframe kf;
            kf.u = static_cast<float>(u);
            kf.value = static_cast<float>(value);
            def.keyframes.Add(kf);
        }
        if (def.keyframes.Front().value != def.keyframes.Back().value)
        {
            return c.Fail(pp + "[" + std::to_string(pts.size() - 1) + "].value", "last value must equal the first (the curve must close)");
        }
        return true;
    }

    bool ParsePattern(Ctx& c, const Json::Value& rec, const std::string& rp, ClimateCycleDef& def)
    {
        if (!rec.isMember("pattern")) { return true; }   // omitted = GLOBAL
        const std::string pp = rp + ".pattern";
        const Json::Value& jp = rec["pattern"];
        if (!jp.isObject()) { return c.Fail(pp, "pattern must be an object"); }
        if (!jp["type"].isString()) { return c.Fail(pp + ".type", "pattern type is required"); }

        const std::string type = jp["type"].asString();
        CyclePattern& pat = def.pattern;
        const char* const kGlobal[]   = { "type" };
        const char* const kLatitude[] = { "type", "weight_at_equator", "weight_at_pole" };
        const char* const kCoast[]    = { "type", "coast", "inland" };
        const char* const kRegions[]  = { "type", "ids", "weight" };

        auto weight = [&](const char* key, float& dst) -> bool
        {
            Range r;
            if (!c.Lookup((std::string("pattern.") + key).c_str(), r)) { return false; }
            double v = r.def;
            if (jp.isMember(key) && !c.Number(jp[key], pp + "." + key, (std::string("pattern.") + key).c_str(), v, false)) { return false; }
            dst = static_cast<float>(v);
            return true;
        };

        if (type == "GLOBAL")
        {
            pat.type = CyclePatternType::Global;
            return c.NoUnknownKeys(jp, pp, kGlobal, 1);
        }
        if (type == "LATITUDE")
        {
            pat.type = CyclePatternType::Latitude;
            return c.NoUnknownKeys(jp, pp, kLatitude, 3) && weight("weight_at_equator", pat.a) && weight("weight_at_pole", pat.b);
        }
        if (type == "COAST_INLAND")
        {
            pat.type = CyclePatternType::CoastInland;
            return c.NoUnknownKeys(jp, pp, kCoast, 3) && weight("coast", pat.a) && weight("inland", pat.b);
        }
        if (type == "REGIONS")
        {
            pat.type = CyclePatternType::Regions;
            if (!c.NoUnknownKeys(jp, pp, kRegions, 3) || !weight("weight", pat.a)) { return false; }
            pat.b = 0.0f;
            if (!jp["ids"].isArray()) { return c.Fail(pp + ".ids", "ids must be an array of region ids"); }
            if (jp["ids"].size() > kMaxCycleRegionIds) { return c.Fail(pp + ".ids", "too many region ids"); }
            for (Json::ArrayIndex i = 0; i < jp["ids"].size(); ++i)
            {
                double id = 0.0;
                if (!c.Number(jp["ids"][i], pp + ".ids[" + std::to_string(i) + "]", "pattern.ids[]", id, true)) { return false; }
                pat.regionIds.Add(static_cast<uint16_t>(id));
            }
            return true;
        }
        return c.Fail(pp + ".type", "unknown pattern type");
    }

    bool ParseRecord(Ctx& c, const Json::Value& rec, uint32_t index, const ClimateCycleSet& soFar, ClimateCycleDef& def)
    {
        const std::string rp = "climate_cycles[" + std::to_string(index) + "]";
        if (!rec.isObject()) { return c.Fail(rp, "record must be an object"); }

        static const char* const kKeys[] = { "id", "enabled", "period_days", "phase_days", "shape", "amplitude", "pattern", "pinned_phase_days", "keyframes" };
        if (!c.NoUnknownKeys(rec, rp, kKeys, 9)) { return false; }

        if (!rec["id"].isString()) { return c.Fail(rp + ".id", "id is required (a string)"); }
        const std::string id = rec["id"].asString();
        if (!ValidId(id)) { return c.Fail(rp + ".id", "id must be 1 to 31 characters of a-z, 0-9 and _"); }
        for (unsigned i = 0; i < soFar.cycles.Size(); ++i)
        {
            if (id == soFar.cycles[i].idText) { return c.Fail(rp + ".id", "duplicate id"); }
        }
        std::strncpy(def.idText, id.c_str(), sizeof(def.idText) - 1);
        def.idText[sizeof(def.idText) - 1] = '\0';
        def.id = Dia::Core::StringCRC(id.c_str());

        if (rec.isMember("enabled"))
        {
            if (!rec["enabled"].isBool()) { return c.Fail(rp + ".enabled", "enabled must be a boolean"); }
            def.enabled = rec["enabled"].asBool();
        }

        double period = 0.0;
        if (!rec.isMember("period_days")) { return c.Fail(rp + ".period_days", "period_days is required"); }
        if (!c.Number(rec["period_days"], rp + ".period_days", "period_days", period, true)) { return false; }
        def.periodDays = static_cast<uint32_t>(period);

        if (rec.isMember("phase_days"))
        {
            double phase = 0.0;
            if (!c.Number(rec["phase_days"], rp + ".phase_days", "phase_days", phase, true)) { return false; }
            if (phase >= period) { return c.Fail(rp + ".phase_days", "phase_days must be below period_days"); }
            def.phaseDays = static_cast<uint32_t>(phase);
        }

        if (rec.isMember("pinned_phase_days"))
        {
            double pinned = 0.0;
            if (!c.Number(rec["pinned_phase_days"], rp + ".pinned_phase_days", "pinned_phase_days", pinned, true)) { return false; }
            def.hasPinned = true;
            def.pinnedPhaseDays = static_cast<uint32_t>(pinned);
        }

        if (!ParseShape(c, rec, rp, def)) { return false; }

        if (rec.isMember("amplitude"))
        {
            const Json::Value& ja = rec["amplitude"];
            const std::string ap = rp + ".amplitude";
            if (!ja.isObject()) { return c.Fail(ap, "amplitude must be an object"); }
            static const char* const kAmpKeys[] = { "temperature", "evaporation", "wind_latitude_shift" };
            if (!c.NoUnknownKeys(ja, ap, kAmpKeys, 3)) { return false; }
            struct Col { const char* key; float CycleAmplitude::* member; };
            const Col cols[] = { { "temperature", &CycleAmplitude::temperature }, { "evaporation", &CycleAmplitude::evaporation },
                                 { "wind_latitude_shift", &CycleAmplitude::windLatitudeShift } };
            for (const Col& col : cols)
            {
                if (!ja.isMember(col.key)) { continue; }
                double v = 0.0;
                if (!c.Number(ja[col.key], ap + "." + col.key, (std::string("amplitude.") + col.key).c_str(), v, false)) { return false; }
                def.amplitude.*(col.member) = static_cast<float>(v);
            }
        }

        return ParsePattern(c, rec, rp, def);
    }
}

Dia::Core::Containers::String256 ClimateCycleError::Message() const
{
    Dia::Core::Containers::String256 m;
    m.FormatArgs("%s: %s: %s", file.AsCStr(), path.AsCStr(), reason.AsCStr());
    return m;
}

bool LoadClimateCycles(const Json::Value& data, const Json::Value& sidecar, const char* fileName,
                       ClimateCycleSet& out, ClimateCycleError& err)
{
    out.cycles.RemoveAll();
    Ctx c{ sidecar, fileName, err };

    if (!sidecar.isObject() || !sidecar["entries"].isArray()) { return c.Fail("sidecar", "sidecar missing or has no entries"); }
    if (!data.isObject() || !data["format"].isString() || data["format"].asString() != "cow.climate_cycles")
    {
        return c.Fail("format", "format must be 'cow.climate_cycles'");
    }
    if (!data["version"].isInt() || data["version"].asInt() != 1) { return c.Fail("version", "version must be 1"); }
    static const char* const kRootKeys[] = { "format", "version", "climate_cycles" };
    if (!c.NoUnknownKeys(data, "", kRootKeys, 3)) { return false; }

    const Json::Value& list = data["climate_cycles"];
    if (!list.isArray()) { return c.Fail("climate_cycles", "climate_cycles must be an array"); }
    if (list.size() > kMaxClimateCycles) { return c.Fail("climate_cycles", "at most 16 cycles"); }

    ClimateCycleSet built;
    for (Json::ArrayIndex i = 0; i < list.size(); ++i)
    {
        ClimateCycleDef def;
        if (!ParseRecord(c, list[i], i, built, def)) { return false; }
        built.cycles.Add(def);
    }
    out = built;
    return true;
}

ClimateCycleLoadStatus LoadClimateCyclesFile(const char* dataPath, const char* sidecarPath,
                                             ClimateCycleSet& out, ClimateCycleError& err)
{
    out.cycles.RemoveAll();
    Ctx c{ Json::Value(), dataPath, err };

    std::ifstream dataIn(dataPath, std::ios::binary);
    if (!dataIn.is_open()) { return ClimateCycleLoadStatus::Missing; }

    auto parse = [](std::ifstream& in, Json::Value& v, std::string& errs)
    {
        std::stringstream ss;
        ss << in.rdbuf();
        std::istringstream text(ss.str());
        Json::CharReaderBuilder b;
        return Json::parseFromStream(b, text, &v, &errs);
    };

    Json::Value data;
    std::string errs;
    if (!parse(dataIn, data, errs)) { c.Fail("", ("file is not valid JSON: " + errs).c_str()); return ClimateCycleLoadStatus::Invalid; }

    std::ifstream sideIn(sidecarPath, std::ios::binary);
    Json::Value sidecar;
    if (!sideIn.is_open() || !parse(sideIn, sidecar, errs)) { c.Fail("sidecar", "sidecar missing or not valid JSON"); return ClimateCycleLoadStatus::Invalid; }

    return LoadClimateCycles(data, sidecar, dataPath, out, err) ? ClimateCycleLoadStatus::Loaded : ClimateCycleLoadStatus::Invalid;
}

ClimateCycleSet DefaultCycles()
{
    ClimateCycleSet set;

    ClimateCycleDef osc;
    osc.id = Dia::Core::StringCRC("oscillation_4y");
    std::strcpy(osc.idText, "oscillation_4y");
    osc.periodDays = 1456;
    osc.shape = CycleShape::Sine;
    osc.amplitude.temperature = 0.03f;
    osc.amplitude.evaporation = 0.15f;
    osc.amplitude.windLatitudeShift = 0.03f;
    osc.pattern.type = CyclePatternType::CoastInland;
    osc.pattern.a = 1.0f;   // coast
    osc.pattern.b = 0.5f;   // inland
    set.cycles.Add(osc);

    ClimateCycleDef ice;
    ice.id = Dia::Core::StringCRC("ice_age_40y");
    std::strcpy(ice.idText, "ice_age_40y");
    ice.periodDays = 14560;
    ice.shape = CycleShape::Keyframe;
    const CycleKeyframe pts[] = { { 0.0f, 0.0f }, { 0.6f, 1.0f }, { 1.0f, 0.0f } };
    for (const CycleKeyframe& p : pts) { ice.keyframes.Add(p); }
    ice.amplitude.temperature = -0.12f;
    ice.amplitude.evaporation = -0.2f;
    ice.amplitude.windLatitudeShift = -0.05f;
    ice.pattern.type = CyclePatternType::Latitude;
    ice.pattern.a = 0.6f;   // weight at equator
    ice.pattern.b = 1.0f;   // weight at pole
    set.cycles.Add(ice);

    return set;
}

namespace
{
    uint64_t Fnv1a64Step(uint64_t h, uint8_t byte)
    {
        return (h ^ byte) * 1099511628211ull;
    }
}

uint32_t ApplyClimateStart(ClimateCycleSet& set, const ClimateStartSpec& spec, uint64_t worldSeed)
{
    uint32_t unknown = 0;
    if (spec.mode == ClimateStartMode::Seeded)
    {
        for (unsigned i = 0; i < set.cycles.Size(); ++i)
        {
            ClimateCycleDef& c = set.cycles[i];
            if (c.periodDays == 0) { continue; }
            uint64_t h = 14695981039346656037ull;
            for (int b = 0; b < 8; ++b) { h = Fnv1a64Step(h, static_cast<uint8_t>((worldSeed >> (8 * b)) & 0xFFu)); }
            for (const char* p = c.idText; *p != '\0'; ++p) { h = Fnv1a64Step(h, static_cast<uint8_t>(*p)); }
            c.phaseDays = static_cast<uint32_t>(h % c.periodDays);
        }
    }
    else if (spec.mode == ClimateStartMode::Fraction)
    {
        for (unsigned k = 0; k < spec.ids.Size() && k < spec.fractions.Size(); ++k)
        {
            bool found = false;
            for (unsigned i = 0; i < set.cycles.Size(); ++i)
            {
                ClimateCycleDef& c = set.cycles[i];
                if (!(c.id == spec.ids[k]) || c.periodDays == 0) { continue; }
                const double days = std::floor(static_cast<double>(spec.fractions[k]) * c.periodDays + 0.5);
                c.phaseDays = static_cast<uint32_t>(days) % c.periodDays;
                found = true;
            }
            if (!found) { ++unknown; }
        }
    }
    return unknown;
}

const ClimateStartSpec* ChooseStartSpec(const ClimateStartSpec* preset, const ClimateStartSpec* config)
{
    return preset != nullptr ? preset : config;
}

bool ParseClimateConfig(const Json::Value& block, ClimateConfig& out, ClimateCycleError& err)
{
    out = ClimateConfig();
    if (block.isNull()) { return true; }

    auto fail = [&](const std::string& path, const char* reason)
    {
        out = ClimateConfig();
        err.file.SetText("climate");
        err.path.SetText(path.c_str());
        err.reason.SetText(reason);
        return false;
    };

    if (!block.isObject()) { return fail("climate", "climate must be an object"); }
    for (const std::string& k : block.getMemberNames())
    {
        if (k != "file" && k != "start") { return fail("climate." + k, "unknown key"); }
    }
    if (!block.isMember("file") || !block["file"].isString()) { return fail("climate.file", "file is required (a string)"); }

    ClimateConfig built;
    built.present = true;
    built.file.SetText(block["file"].asString().c_str());

    if (block.isMember("start"))
    {
        const Json::Value& s = block["start"];
        built.hasStart = true;
        if (s.isString())
        {
            if (s.asString() == "warm") { built.start.mode = ClimateStartMode::Warm; }
            else if (s.asString() == "seeded") { built.start.mode = ClimateStartMode::Seeded; }
            else { return fail("climate.start", "start must be \"warm\", \"seeded\" or an object of fractions"); }
        }
        else if (s.isObject())
        {
            built.start.mode = ClimateStartMode::Fraction;
            if (s.size() > kMaxClimateCycles) { return fail("climate.start", "at most 16 cycle fractions"); }
            for (const std::string& id : s.getMemberNames())
            {
                const Json::Value& f = s[id];
                if (!f.isNumeric()) { return fail("climate.start." + id, "fraction must be a number"); }
                const double d = f.asDouble();
                if (!(d >= 0.0 && d <= 1.0)) { return fail("climate.start." + id, "fraction must be in [0, 1]"); }
                built.start.ids.Add(Dia::Core::StringCRC(id.c_str()));
                built.start.fractions.Add(static_cast<float>(d));
            }
        }
        else { return fail("climate.start", "start must be \"warm\", \"seeded\" or an object of fractions"); }
    }
    out = built;
    return true;
}

namespace
{
    struct Hasher
    {
        uint64_t h = 14695981039346656037ull;
        void Bytes(const void* p, size_t n)
        {
            const uint8_t* b = static_cast<const uint8_t*>(p);
            for (size_t i = 0; i < n; ++i) { h = Fnv1a64Step(h, b[i]); }
        }
        void U8(uint8_t v) { h = Fnv1a64Step(h, v); }
        void U32(uint32_t v) { for (int i = 0; i < 4; ++i) { h = Fnv1a64Step(h, static_cast<uint8_t>((v >> (8 * i)) & 0xFFu)); } }
        void F32(float f) { uint32_t bits = 0; std::memcpy(&bits, &f, sizeof(bits)); U32(bits); }
    };

    // Guards: a new member changes these sizes, which fails the build until HashClimateCycles covers it.
    static_assert(sizeof(CycleKeyframe) == 8, "CycleKeyframe changed: update HashClimateCycles and its test");
    static_assert(sizeof(CycleAmplitude) == 12, "CycleAmplitude changed: update HashClimateCycles and its test");
}

uint64_t HashClimateCycles(const ClimateCycleSet& set)
{
    Hasher x;
    x.U32(set.cycles.Size());
    for (unsigned i = 0; i < set.cycles.Size(); ++i)
    {
        const ClimateCycleDef& c = set.cycles[i];
        size_t len = 0;
        while (len < sizeof(c.idText) && c.idText[len] != '\0') { ++len; }
        x.U32(static_cast<uint32_t>(len));
        x.Bytes(c.idText, len);
        x.U32(c.id.Value());
        x.U8(c.enabled ? 1 : 0);
        x.U32(c.periodDays);
        x.U32(c.phaseDays);
        x.U8(c.hasPinned ? 1 : 0);
        x.U32(c.pinnedPhaseDays);
        x.U8(static_cast<uint8_t>(c.shape));
        x.U32(c.keyframes.Size());
        for (unsigned k = 0; k < c.keyframes.Size(); ++k) { x.F32(c.keyframes[k].u); x.F32(c.keyframes[k].value); }
        x.F32(c.amplitude.temperature);
        x.F32(c.amplitude.evaporation);
        x.F32(c.amplitude.windLatitudeShift);
        x.U8(static_cast<uint8_t>(c.pattern.type));
        x.F32(c.pattern.a);
        x.F32(c.pattern.b);
        x.U32(c.pattern.regionIds.Size());
        for (unsigned r = 0; r < c.pattern.regionIds.Size(); ++r) { x.U32(c.pattern.regionIds[r]); }
    }
    return x.h;
}

bool ReloadClimateCycles(const Json::Value& data, const Json::Value& sidecar, const char* fileName,
                         ClimateCycleSet& active, ClimateCycleError& err)
{
    ClimateCycleSet staged;
    if (!LoadClimateCycles(data, sidecar, fileName, staged, err))
    {
        DIA_LOG_WARNING("Weather", "ClimateCycles reload rejected, previous cycles stay active: %s", err.Message().AsCStr());
        return false;
    }
    active = staged;
    return true;
}

namespace
{
    bool CodecFail(ClimateCodecError& err, const std::string& key, const char* reason)
    {
        err.key.SetText(key.c_str());
        err.reason.SetText(reason);
        return false;
    }

    std::string CycleKey(uint32_t i, const char* sub)
    {
        std::string k = "cycles[" + std::to_string(i) + "]";
        if (sub[0] != '\0') { k += "."; k += sub; }
        return k;
    }
}

Dia::Core::Containers::String256 ClimateCodecError::Message() const
{
    Dia::Core::Containers::String256 m;
    m.FormatArgs("climate: key '%s': %s", key.AsCStr(), reason.AsCStr());
    return m;
}

void EncodeClimateState(const ClimateCycles& cycles, const ClimateCycleSet& defs, uint64_t cyclesHash, Json::Value& out)
{
    out = Json::Value(Json::objectValue);
    out["cycles_hash"] = Json::Value(static_cast<Json::UInt64>(cyclesHash));
    Json::Value list(Json::arrayValue);
    for (uint32_t i = 0; i < cycles.GetCycleCount(); ++i)
    {
        const ClimatePhaseState s = cycles.GetPhaseState(i);
        const char* text = "";
        for (unsigned d = 0; d < defs.cycles.Size(); ++d)
        {
            if (defs.cycles[d].id == s.id) { text = defs.cycles[d].idText; break; }
        }
        Json::Value j(Json::objectValue);
        j["id"] = Json::Value(text);
        j["enabled"] = Json::Value(s.enabled);
        j["phase_days"] = Json::Value(static_cast<Json::UInt>(s.phaseDays));
        if (s.pinned) { j["pinned_phase_days"] = Json::Value(static_cast<Json::UInt>(s.pinnedPhaseDays)); }
        list.append(j);
    }
    out["cycles"] = list;
}

bool ValidateClimateState(const Json::Value& json, ClimateCodecError& err)
{
    if (json.isNull()) { return true; }
    if (!json.isObject()) { return CodecFail(err, "climate", "must be an object"); }
    if (!json["cycles_hash"].isUInt64()) { return CodecFail(err, "cycles_hash", "must be a non-negative integer"); }
    if (!json["cycles"].isArray()) { return CodecFail(err, "cycles", "must be an array"); }
    const Json::Value& list = json["cycles"];
    if (list.size() > kMaxClimateCycles) { return CodecFail(err, "cycles", "more than 16 cycles"); }

    for (Json::ArrayIndex i = 0; i < list.size(); ++i)
    {
        const Json::Value& j = list[i];
        if (!j.isObject()) { return CodecFail(err, CycleKey(i, ""), "must be an object"); }
        if (!j["id"].isString()) { return CodecFail(err, CycleKey(i, "id"), "must be a string"); }
        const std::string id = j["id"].asString();
        if (id.empty() || id.size() > kMaxCycleIdLength) { return CodecFail(err, CycleKey(i, "id"), "id must be 1 to 31 characters"); }
        for (Json::ArrayIndex p = 0; p < i; ++p)
        {
            if (list[p]["id"].isString() && list[p]["id"].asString() == id) { return CodecFail(err, CycleKey(i, "id"), "duplicate id"); }
        }
        if (!j["enabled"].isBool()) { return CodecFail(err, CycleKey(i, "enabled"), "must be a boolean"); }
        if (!j["phase_days"].isUInt()) { return CodecFail(err, CycleKey(i, "phase_days"), "must be a non-negative integer"); }
        if (j.isMember("pinned_phase_days") && !j["pinned_phase_days"].isUInt())
        {
            return CodecFail(err, CycleKey(i, "pinned_phase_days"), "must be a non-negative integer");
        }
    }
    return true;
}

bool DecodeClimateState(const Json::Value& json, uint64_t currentHash, const ClimateCycleSet& defs,
                        ClimateCycles& cycles, ClimateRestoreReport& report, ClimateCodecError& err)
{
    if (!ValidateClimateState(json, err))
    {
        DIA_LOG_WARNING("Weather", "Climate save rejected: %s", err.Message().AsCStr());
        return false;
    }
    report = ClimateRestoreReport();
    if (json.isNull()) { cycles.DisableAll(); return true; }   // no active cycles, no warning

    report.hashMismatch = json["cycles_hash"].asUInt64() != currentHash;
    const Json::Value& list = json["cycles"];
    for (Json::ArrayIndex i = 0; i < list.size(); ++i)
    {
        const Json::Value& j = list[i];
        const std::string id = j["id"].asString();
        const Dia::Core::StringCRC crc(id.c_str());

        const ClimateCycleDef* def = nullptr;
        for (unsigned d = 0; d < defs.cycles.Size(); ++d)
        {
            if (defs.cycles[d].id == crc) { def = &defs.cycles[d]; break; }
        }
        bool inCycles = false;
        for (uint32_t c = 0; c < cycles.GetCycleCount(); ++c)
        {
            if (cycles.GetPhaseState(c).id == crc) { inCycles = true; break; }
        }
        if (def == nullptr || !inCycles) { ++report.droppedIds; continue; }

        ClimatePhaseState s;
        s.id = crc;
        s.enabled = j["enabled"].asBool();
        s.phaseDays = j["phase_days"].asUInt();
        s.pinned = j.isMember("pinned_phase_days");
        s.pinnedPhaseDays = s.pinned ? j["pinned_phase_days"].asUInt() : 0u;
        if (def->periodDays > 0)
        {
            bool reduced = false;
            if (s.phaseDays >= def->periodDays) { s.phaseDays %= def->periodDays; reduced = true; }
            if (s.pinned && s.pinnedPhaseDays >= def->periodDays) { s.pinnedPhaseDays %= def->periodDays; reduced = true; }
            if (reduced) { ++report.reducedPhases; }
        }
        cycles.RestorePhaseState(s);
    }
    return true;
}

}  // namespace Weather
}  // namespace HexWorld
}  // namespace Draoi
