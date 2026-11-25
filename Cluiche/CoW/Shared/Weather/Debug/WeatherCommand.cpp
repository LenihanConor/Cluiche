// A4 weather debug typed command model (Feature 5): parser and forcing builders.
#include "WeatherCommand.h"

#include <cmath>
#include <cstring>

namespace CoW {
namespace Weather {

namespace {

// Local degrees-to-radians helper (Draoi has one in WeatherPreset.cpp but it's not public; see task notes).
constexpr double kPi = 3.14159265358979323846;
constexpr double kTwoPi = 2.0 * kPi;

float DegreesToRadians(double degrees)
{
    double r = std::fmod(degrees * kPi / 180.0, kTwoPi);
    if (r < 0.0) r += kTwoPi;
    float f = static_cast<float>(r);
    if (f >= static_cast<float>(kTwoPi)) f = 0.0f;
    return f;
}

bool IsValidFileName(const char* name)
{
    if (name == nullptr || name[0] == '\0') { return false; }
    // No path separators, no ".."
    if (std::strstr(name, "..") != nullptr) { return false; }
    if (std::strchr(name, '/') != nullptr || std::strchr(name, '\\') != nullptr) { return false; }
    return true;
}

bool GetString(const Json::Value& obj, const char* key, Dia::Core::Containers::String64& out, CommandError& err)
{
    if (!obj.isMember(key) || !obj[key].isString())
    {
        err.Set(key, "missing or not a string");
        return false;
    }
    out.SetText(obj[key].asCString());
    return true;
}

bool GetStringOpt(const Json::Value& obj, const char* key, Dia::Core::Containers::String64& out)
{
    if (obj.isMember(key) && obj[key].isString())
    {
        out.SetText(obj[key].asCString());
        return true;
    }
    return false;
}

bool GetUInt(const Json::Value& obj, const char* key, uint32_t& out, CommandError& err)
{
    if (!obj.isMember(key))
    {
        err.Set(key, "missing");
        return false;
    }
    if (!obj[key].isNumeric())
    {
        err.Set(key, "not numeric");
        return false;
    }
    const double v = obj[key].asDouble();
    if (v < 0.0 || v > static_cast<double>(UINT32_MAX))
    {
        err.Set(key, "out of range");
        return false;
    }
    out = static_cast<uint32_t>(v);
    return true;
}

bool GetFloat(const Json::Value& obj, const char* key, float& out, CommandError& err)
{
    if (!obj.isMember(key))
    {
        err.Set(key, "missing");
        return false;
    }
    if (!obj[key].isNumeric())
    {
        err.Set(key, "not numeric");
        return false;
    }
    out = obj[key].asFloat();
    return true;
}

bool GetFloatRange(const Json::Value& obj, const char* key, float& out, float min, float max, CommandError& err)
{
    if (!GetFloat(obj, key, out, err)) { return false; }
    if (out < min || out > max)
    {
        char msg[128];
        snprintf(msg, sizeof(msg), "out of range [%.2f, %.2f]", min, max);
        err.Set(key, msg);
        return false;
    }
    return true;
}

bool GetUIntRange(const Json::Value& obj, const char* key, uint32_t& out, uint32_t min, uint32_t max, CommandError& err)
{
    if (!GetUInt(obj, key, out, err)) { return false; }
    if (out < min || out > max)
    {
        char msg[128];
        snprintf(msg, sizeof(msg), "out of range [%u, %u]", min, max);
        err.Set(key, msg);
        return false;
    }
    return true;
}

bool ParseForce(const Json::Value& args, const WeatherCommandContext& ctx, WeatherCommand& out, CommandError& err)
{
    Dia::Core::Containers::String64 action;
    if (!GetString(args, "action", action, err)) { return false; }

    if (strcmp(action.AsCStr(), "storm") == 0)
    {
        out.kind = WeatherCommandKind::ForceStorm;
        if (!GetUInt(args, "cell", out.cell, err)) { return false; }
        if (out.cell >= ctx.cellCount) { err.Set("cell", "out of range"); return false; }
        if (!GetFloatRange(args, "intensity", out.intensity, 0.0f, 1.0f, err)) { return false; }
        // weeks is optional for a storm: default 4 (the influence lifetime)
        uint32_t w = 4;
        if (args.isMember("weeks"))
        {
            if (!GetUIntRange(args, "weeks", w, 1, 13, err)) { return false; }
        }
        out.weeks = static_cast<uint16_t>(w);
        // radius is optional, default 3
        uint32_t r = 3;
        if (args.isMember("radius"))
        {
            if (!GetUIntRange(args, "radius", r, 1, 1000, err)) { return false; }
        }
        out.radius = static_cast<uint16_t>(r);
        return true;
    }
    else if (strcmp(action.AsCStr(), "high_pressure") == 0)
    {
        out.kind = WeatherCommandKind::ForceHighPressure;
        if (!GetUInt(args, "cell", out.cell, err)) { return false; }
        if (out.cell >= ctx.cellCount) { err.Set("cell", "out of range"); return false; }
        if (!GetFloatRange(args, "intensity", out.intensity, 0.0f, 1.0f, err)) { return false; }
        uint32_t w;
        if (!GetUIntRange(args, "weeks", w, 1, 52, err)) { return false; }
        out.weeks = static_cast<uint16_t>(w);
        return true;
    }
    else if (strcmp(action.AsCStr(), "rain") == 0)
    {
        out.kind = WeatherCommandKind::ForceRain;
        if (!GetUInt(args, "cell", out.cell, err)) { return false; }
        if (out.cell >= ctx.cellCount) { err.Set("cell", "out of range"); return false; }
        if (!GetFloatRange(args, "amount", out.amount, 0.0f, 1.0f, err)) { return false; }
        out.weeks = 1;   // always 1 week for rain
        return true;
    }
    else
    {
        err.Set("action", "unknown action (expected storm, high_pressure, or rain)");
        return false;
    }
}

bool ParseWind(const Json::Value& args, const WeatherCommandContext& ctx, WeatherCommand& out, CommandError& err)
{
    Dia::Core::Containers::String64 action;
    if (!GetString(args, "action", action, err)) { return false; }

    if (strcmp(action.AsCStr(), "set") == 0)
    {
        out.kind = WeatherCommandKind::WindSet;
        if (!GetUInt(args, "cell", out.cell, err)) { return false; }
        if (out.cell >= ctx.cellCount) { err.Set("cell", "out of range"); return false; }
        if (!GetFloatRange(args, "degrees", out.degrees, 0.0f, 360.0f, err)) { return false; }
        if (!GetFloatRange(args, "speed", out.speed, 0.0f, 1.0f, err)) { return false; }
        out.radians = DegreesToRadians(out.degrees);
        return true;
    }
    else if (strcmp(action.AsCStr(), "set_region") == 0)
    {
        out.kind = WeatherCommandKind::WindSetRegion;
        // Accept either "selector" or "region" field (spec amendment: region is an alias for selector)
        if (!GetStringOpt(args, "selector", out.selectorName))
        {
            if (!GetString(args, "region", out.selectorName, err)) { return false; }
        }
        if (!GetFloatRange(args, "degrees", out.degrees, 0.0f, 360.0f, err)) { return false; }
        if (!GetFloatRange(args, "speed", out.speed, 0.0f, 1.0f, err)) { return false; }
        out.radians = DegreesToRadians(out.degrees);

        // Resolve the selector
        if (!ctx.resolveSelector)
        {
            err.Set("selector", "no resolver available");
            return false;
        }
        // Resolver fills out.resolvedCells: hand it an empty array with room for every cell.
        out.resolvedCells.RemoveAll();
        if (out.resolvedCells.Capacity() < ctx.cellCount) { out.resolvedCells.Reserve(ctx.cellCount); }
        if (!ctx.resolveSelector(out.selectorName.AsCStr(), out.resolvedCells))
        {
            err.Set("selector", "unknown selector or region");
            return false;
        }
        return true;
    }
    else if (strcmp(action.AsCStr(), "clear") == 0)
    {
        out.kind = WeatherCommandKind::WindClear;
        return true;
    }
    else
    {
        err.Set("action", "unknown action (expected set, set_region, or clear)");
        return false;
    }
}

bool ParseState(const Json::Value& args, const WeatherCommandContext& /*ctx*/, WeatherCommand& out, CommandError& err)
{
    Dia::Core::Containers::String64 action;
    if (!GetString(args, "action", action, err)) { return false; }

    if (strcmp(action.AsCStr(), "export") == 0)
    {
        out.kind = WeatherCommandKind::StateExport;
        Dia::Core::Containers::String64 file;
        if (!GetString(args, "file", file, err)) { return false; }
        if (!IsValidFileName(file.AsCStr()))
        {
            err.Set("file", "invalid file name (no path separators or ..)");
            return false;
        }
        out.fileName.SetText(file.AsCStr());
        return true;
    }
    else if (strcmp(action.AsCStr(), "import") == 0)
    {
        out.kind = WeatherCommandKind::StateImport;
        Dia::Core::Containers::String64 file;
        if (!GetString(args, "file", file, err)) { return false; }
        if (!IsValidFileName(file.AsCStr()))
        {
            err.Set("file", "invalid file name (no path separators or ..)");
            return false;
        }
        out.fileName.SetText(file.AsCStr());
        return true;
    }
    else
    {
        err.Set("action", "unknown action (expected export or import)");
        return false;
    }
}

bool ParseLoadPreset(const Json::Value& args, const WeatherCommandContext& ctx, WeatherCommand& out, CommandError& err)
{
    out.kind = WeatherCommandKind::LoadPreset;
    if (!GetString(args, "name", out.presetName, err)) { return false; }

    // Check if preset exists (if checker is available)
    if (ctx.checkPreset)
    {
        Dia::Core::Containers::DynamicArray<Dia::Core::Containers::String64> available(WeatherCommandContext::kMaxPresetNames);
        if (!ctx.checkPreset(out.presetName.AsCStr(), available))
        {
            // Build error message listing available names
            char msg[256];
            int pos = snprintf(msg, sizeof(msg), "unknown preset (available: ");
            for (uint32_t i = 0; i < available.Size(); ++i)
            {
                if (i > 0) { pos += snprintf(msg + pos, sizeof(msg) - pos, ", "); }
                pos += snprintf(msg + pos, sizeof(msg) - pos, "%s", available[i].AsCStr());
                if (pos >= static_cast<int>(sizeof(msg)) - 1) { break; }
            }
            snprintf(msg + pos, sizeof(msg) - pos, ")");
            err.Set("name", msg);
            return false;
        }
    }
    return true;
}

bool ParseFind(const Json::Value& args, const WeatherCommandContext& ctx, WeatherCommand& out, CommandError& err)
{
    Dia::Core::Containers::String64 what;
    if (!GetString(args, "what", what, err)) { return false; }

    if (strcmp(what.AsCStr(), "storms") == 0)
    {
        out.kind = WeatherCommandKind::FindStorms;
        return true;
    }
    else if (strcmp(what.AsCStr(), "droughts") == 0)
    {
        out.kind = WeatherCommandKind::FindDroughts;
        if (!GetUIntRange(args, "weeks", out.findWeeks, 1, 1000, err)) { return false; }
        return true;
    }
    else if (strcmp(what.AsCStr(), "rain_shadow") == 0)
    {
        out.kind = WeatherCommandKind::FindRainShadow;
        if (!GetUInt(args, "cell", out.findCell, err)) { return false; }
        if (out.findCell >= ctx.cellCount) { err.Set("cell", "out of range"); return false; }
        return true;
    }
    else
    {
        err.Set("what", "unknown query (expected storms, droughts, or rain_shadow)");
        return false;
    }
}

bool ParseInfo(const Json::Value& args, const WeatherCommandContext& /*ctx*/, WeatherCommand& out, CommandError& err)
{
    Dia::Core::Containers::String64 what;
    if (!GetString(args, "what", what, err)) { return false; }

    if (strcmp(what.AsCStr(), "profile") == 0)
    {
        out.kind = WeatherCommandKind::InfoProfile;
        return true;
    }
    else if (strcmp(what.AsCStr(), "memory") == 0)
    {
        out.kind = WeatherCommandKind::InfoMemory;
        return true;
    }
    else
    {
        err.Set("what", "unknown query (expected profile or memory)");
        return false;
    }
}

bool ParseParamsCycle(const Json::Value& args, const WeatherCommandContext& ctx, WeatherCommand& out, CommandError& err)
{
    out.kind = WeatherCommandKind::ParamsCycle;
    if (!GetString(args, "id", out.cycleId, err)) { return false; }

    // Check if cycle exists (if checker is available)
    if (ctx.checkCycle)
    {
        if (!ctx.checkCycle(out.cycleId.AsCStr()))
        {
            err.Set("id", "unknown cycle id");
            return false;
        }
    }

    // Exactly one of: enabled, pin, unpin, start
    int count = 0;
    if (args.isMember("enabled"))
    {
        if (!args["enabled"].isBool())
        {
            err.Set("enabled", "not a boolean");
            return false;
        }
        out.cycleEnabled = args["enabled"].asBool();
        ++count;
    }
    if (args.isMember("pin"))
    {
        if (!args["pin"].isNumeric())
        {
            err.Set("pin", "not numeric");
            return false;
        }
        out.cycleDays = args["pin"].asInt();
        out.cyclePin = true;
        ++count;
    }
    if (args.isMember("unpin"))
    {
        if (!args["unpin"].isBool())
        {
            err.Set("unpin", "not a boolean");
            return false;
        }
        if (args["unpin"].asBool())
        {
            out.cycleUnpin = true;
            ++count;
        }
    }
    if (args.isMember("start"))
    {
        if (!args["start"].isNumeric())
        {
            err.Set("start", "not numeric");
            return false;
        }
        out.cycleDays = args["start"].asInt();
        out.cycleStart = true;
        ++count;
    }

    if (count == 0)
    {
        err.Set("id", "missing one of: enabled, pin, unpin, start");
        return false;
    }
    if (count > 1)
    {
        err.Set("id", "only one of enabled, pin, unpin, start allowed");
        return false;
    }

    return true;
}

}  // namespace

bool ParseWeatherCommand(WeatherVerb verb, const Json::Value& args, const WeatherCommandContext& ctx,
                         WeatherCommand& out, CommandError& err)
{
    // Reset error
    err.field.SetText("");
    err.message.SetText("");

    if (!args.isObject())
    {
        err.Set("args", "not an object");
        return false;
    }

    switch (verb)
    {
        case WeatherVerb::Force:        return ParseForce(args, ctx, out, err);
        case WeatherVerb::Wind:         return ParseWind(args, ctx, out, err);
        case WeatherVerb::State:        return ParseState(args, ctx, out, err);
        case WeatherVerb::LoadPreset:   return ParseLoadPreset(args, ctx, out, err);
        case WeatherVerb::Find:         return ParseFind(args, ctx, out, err);
        case WeatherVerb::Info:         return ParseInfo(args, ctx, out, err);
        case WeatherVerb::ParamsCycle:  return ParseParamsCycle(args, ctx, out, err);
        default:
            err.Set("verb", "unknown verb");
            return false;
    }
}

uint32_t BuildForcingsFromCommand(const WeatherCommand& cmd, Draoi::HexWorld::Weather::WeatherForcing* forcingsOut,
                                   uint32_t maxForcings)
{
    using Draoi::HexWorld::Weather::ForcingKind;
    using Draoi::HexWorld::Weather::WeatherForcing;

    uint32_t count = 0;

    switch (cmd.kind)
    {
        case WeatherCommandKind::ForceStorm:
        {
            // Storm (interim until Feature 7): PressureHold + MoistureHold at the centre cell.
            // Note: Feature 7 will add AddInfluence instead; see spec.
            if (count + 2 > maxForcings) { return count; }
            forcingsOut[count].kind = ForcingKind::PressureHold;
            forcingsOut[count].cell = cmd.cell;
            forcingsOut[count].value = 0.3f * (1.0f - cmd.intensity);
            forcingsOut[count].weeksRemaining = cmd.weeks;
            ++count;
            forcingsOut[count].kind = ForcingKind::MoistureHold;
            forcingsOut[count].cell = cmd.cell;
            forcingsOut[count].value = 0.6f + 0.4f * cmd.intensity;
            forcingsOut[count].weeksRemaining = cmd.weeks;
            ++count;
            break;
        }
        case WeatherCommandKind::ForceHighPressure:
        {
            // High pressure: PressureHold + MoistureHold
            if (count + 2 > maxForcings) { return count; }
            forcingsOut[count].kind = ForcingKind::PressureHold;
            forcingsOut[count].cell = cmd.cell;
            forcingsOut[count].value = 0.7f + 0.3f * cmd.intensity;
            forcingsOut[count].weeksRemaining = cmd.weeks;
            ++count;
            forcingsOut[count].kind = ForcingKind::MoistureHold;
            forcingsOut[count].cell = cmd.cell;
            forcingsOut[count].value = 0.3f * (1.0f - cmd.intensity);
            forcingsOut[count].weeksRemaining = cmd.weeks;
            ++count;
            break;
        }
        case WeatherCommandKind::ForceRain:
        {
            // Rain: one-week Rain forcing
            if (count >= maxForcings) { return count; }
            forcingsOut[count].kind = ForcingKind::Rain;
            forcingsOut[count].cell = cmd.cell;
            forcingsOut[count].value = cmd.amount;
            forcingsOut[count].weeksRemaining = 1;
            ++count;
            break;
        }
        case WeatherCommandKind::WindSet:
        {
            // Wind set: one WindOverride at the cell, until cleared (weeksRemaining=0)
            if (count >= maxForcings) { return count; }
            forcingsOut[count].kind = ForcingKind::WindOverride;
            forcingsOut[count].cell = cmd.cell;
            forcingsOut[count].value = cmd.radians;
            forcingsOut[count].value2 = cmd.speed;
            forcingsOut[count].weeksRemaining = 0;   // until cleared
            ++count;
            break;
        }
        case WeatherCommandKind::WindSetRegion:
            // Wind set_region is not built through this function; the sinks call QueueRegionForcing/RegisterCellSet directly.
            // Return 0 forcings (the caller handles region forcings separately).
            break;
        default:
            // Other kinds (clear, params, state, queries) don't produce forcings
            break;
    }

    return count;
}

}  // namespace Weather
}  // namespace CoW
