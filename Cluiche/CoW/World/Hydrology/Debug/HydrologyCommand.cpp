// Hydrology debug typed command model (Feature 5): parser.
#include "HydrologyCommand.h"

#include <cstring>

namespace CoW {
namespace Hydrology {

namespace {

typedef HydrologyCommandError Err;

// Reads an optional unsigned integer in [min, max]. Returns false (err set) on a non-integer or out-of-range value.
bool GetUIntRange(const Json::Value& v, const char* key, uint32_t min, uint32_t max, uint32_t& out, Err& err)
{
    if (!v.isNumeric())
    {
        err.Set(key, "not numeric");
        return false;
    }
    const double d = v.asDouble();
    if (d < static_cast<double>(min) || d > static_cast<double>(max) || d != static_cast<double>(static_cast<uint32_t>(d)))
    {
        char msg[96];
        snprintf(msg, sizeof(msg), "out of range [%u, %u]", min, max);
        err.Set(key, msg);
        return false;
    }
    out = static_cast<uint32_t>(d);
    return true;
}

// Rejects any key not in the allowed list (nullptr terminated).
bool CheckKnownKeys(const Json::Value& args, const char* const* allowed, Err& err)
{
    const Json::Value::Members names = args.getMemberNames();
    for (const std::string& n : names)
    {
        bool known = false;
        for (const char* const* a = allowed; *a != nullptr; ++a)
        {
            if (n == *a) { known = true; break; }
        }
        if (!known)
        {
            err.Set(n.c_str(), "unknown argument");
            return false;
        }
    }
    return true;
}

bool GetLimit(const Json::Value& args, uint32_t& out, Err& err)
{
    out = kDefaultLimit;
    if (!args.isMember("limit")) { return true; }
    return GetUIntRange(args["limit"], "limit", kMinLimit, kMaxLimit, out, err);
}

bool ParseState(const Json::Value& args, const HydrologyCommandContext& ctx, HydrologyCommand& out, Err& err)
{
    static const char* const kKeys[] = { "cell", nullptr };
    if (!CheckKnownKeys(args, kKeys, err)) { return false; }
    out.kind = HydrologyCommandKind::State;
    if (!args.isMember("cell")) { return true; }

    const Json::Value& c = args["cell"];
    uint32_t index = 0;
    if (c.isObject())
    {
        if (ctx.gridWidth == 0 || !c.isMember("q") || !c.isMember("r"))
        {
            err.Set("cell", "expected an index or {q, r}");
            return false;
        }
        uint32_t q = 0, r = 0;
        const uint32_t height = ctx.cellCount / ctx.gridWidth;
        if (!GetUIntRange(c["q"], "cell", 0, ctx.gridWidth - 1, q, err)) { return false; }
        if (!GetUIntRange(c["r"], "cell", 0, height > 0 ? height - 1 : 0, r, err)) { return false; }
        index = r * ctx.gridWidth + q;
    }
    else
    {
        if (ctx.cellCount == 0)
        {
            err.Set("cell", "out of range");
            return false;
        }
        if (!GetUIntRange(c, "cell", 0, ctx.cellCount - 1, index, err)) { return false; }
    }
    if (index >= ctx.cellCount)
    {
        err.Set("cell", "out of range");
        return false;
    }
    out.hasCell = true;
    out.cell = index;
    return true;
}

bool ParseBasins(const Json::Value& args, const HydrologyCommandContext& ctx, HydrologyCommand& out, Err& err)
{
    static const char* const kKeys[] = { "id", "cursor", "limit", nullptr };
    if (!CheckKnownKeys(args, kKeys, err)) { return false; }
    out.kind = HydrologyCommandKind::Basins;
    if (args.isMember("id"))
    {
        if (!GetUIntRange(args["id"], "id", 0, UINT32_MAX, out.basin, err)) { return false; }
        if (ctx.checkBasin && !ctx.checkBasin(out.basin))
        {
            err.Set("id", "unknown basin id");
            return false;
        }
        out.hasBasin = true;
    }
    if (args.isMember("cursor") && !GetUIntRange(args["cursor"], "cursor", 0, UINT32_MAX, out.cursor, err)) { return false; }
    return GetLimit(args, out.limit, err);
}

bool ParseFind(const Json::Value& args, HydrologyCommand& out, Err& err)
{
    static const char* const kKeys[] = { "kind", "limit", nullptr };
    if (!CheckKnownKeys(args, kKeys, err)) { return false; }
    out.kind = HydrologyCommandKind::Find;
    if (!args.isMember("kind") || !args["kind"].isString())
    {
        err.Set("kind", "missing or not a string");
        return false;
    }
    const char* k = args["kind"].asCString();
    if (std::strcmp(k, "floods") == 0)          { out.findKind = HydrologyFindKind::Floods; }
    else if (std::strcmp(k, "dry_rivers") == 0) { out.findKind = HydrologyFindKind::DryRivers; }
    else if (std::strcmp(k, "records") == 0)    { out.findKind = HydrologyFindKind::Records; }
    else if (std::strcmp(k, "deep") == 0)       { out.findKind = HydrologyFindKind::Deep; }
    else
    {
        err.Set("kind", "unknown kind (expected floods, dry_rivers, records or deep)");
        return false;
    }
    return GetLimit(args, out.limit, err);
}

bool ParsePreset(const Json::Value& args, const HydrologyCommandContext& ctx, HydrologyCommand& out, Err& err)
{
    static const char* const kKeys[] = { "name", "mode", nullptr };
    if (!CheckKnownKeys(args, kKeys, err)) { return false; }
    out.kind = HydrologyCommandKind::Preset;
    if (!args.isMember("name") || !args["name"].isString())
    {
        err.Set("name", "missing or not a string");
        return false;
    }
    out.presetName.SetText(args["name"].asCString());
    if (ctx.checkPreset && !ctx.checkPreset(out.presetName.AsCStr()))
    {
        err.Set("name", "unknown preset");
        return false;
    }
    if (args.isMember("mode"))
    {
        const char* m = args["mode"].isString() ? args["mode"].asCString() : "";
        if (std::strcmp(m, "coupled") == 0)    { out.coupled = true; }
        else if (std::strcmp(m, "fixed") == 0) { out.coupled = false; }
        else
        {
            err.Set("mode", "unknown mode (expected fixed or coupled)");
            return false;
        }
    }
    return true;
}

bool ParseBalance(const Json::Value& args, HydrologyCommand& out, Err& err)
{
    static const char* const kKeys[] = { "weeks", nullptr };
    if (!CheckKnownKeys(args, kKeys, err)) { return false; }
    out.kind = HydrologyCommandKind::Balance;
    if (!args.isMember("weeks")) { return true; }
    if (!GetUIntRange(args["weeks"], "weeks", kMinBalanceWeeks, kMaxBalanceWeeks, out.weeks, err)) { return false; }
    out.hasWeeks = true;
    return true;
}

}  // namespace

HydrologyParseResult ParseHydrologyCommand(HydrologyVerb verb, const Json::Value& args, const HydrologyCommandContext& ctx)
{
    HydrologyParseResult result;
    HydrologyCommand parsed;
    Err err;

    bool ok = false;
    if (!args.isObject())
    {
        err.Set("args", "not an object");
    }
    else
    {
        switch (verb)
        {
            case HydrologyVerb::State:   ok = ParseState(args, ctx, parsed, err); break;
            case HydrologyVerb::Basins:  ok = ParseBasins(args, ctx, parsed, err); break;
            case HydrologyVerb::Find:    ok = ParseFind(args, parsed, err); break;
            case HydrologyVerb::Preset:  ok = ParsePreset(args, ctx, parsed, err); break;
            case HydrologyVerb::Balance: ok = ParseBalance(args, parsed, err); break;
            default: err.Set("verb", "unknown verb"); break;
        }
    }

    if (ok)
    {
        result.ok = true;
        result.command = parsed;
    }
    else
    {
        result.error = err;   // command stays default: no command is produced
    }
    return result;
}

}  // namespace Hydrology
}  // namespace CoW
