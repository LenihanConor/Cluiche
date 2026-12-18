#include <World/Hydrology/Debug/HydroEventConfig.h>

#include <cmath>
#include <cstdio>
#include <string>

namespace CoW {
namespace Hydrology {

namespace
{
    bool Fail(HydroConfigError& err, const std::string& key, const char* message)
    {
        err.Set(key.c_str(), message);
        return false;
    }

    // Reads an integer key in [minV, maxV]. Missing key keeps `out`.
    bool ReadUInt(const Json::Value& block, const std::string& prefix, const char* key, uint32_t minV, uint32_t maxV,
                  uint32_t& out, HydroConfigError& err)
    {
        if (!block.isMember(key)) { return true; }
        const std::string full = prefix + key;
        const Json::Value& v = block[key];
        if (!v.isNumeric()) { return Fail(err, full, "not numeric"); }
        const double d = v.asDouble();
        if (!std::isfinite(d)) { return Fail(err, full, "not finite"); }
        if (d != std::floor(d)) { return Fail(err, full, "not an integer"); }
        if (d < static_cast<double>(minV) || d > static_cast<double>(maxV))
        {
            char msg[96];
            snprintf(msg, sizeof(msg), "out of range [%u, %u]", minV, maxV);
            return Fail(err, full, msg);
        }
        out = static_cast<uint32_t>(d);
        return true;
    }

    enum class Bound { NonNegative, Positive, UnitOpenClosed };

    bool ReadFloat(const Json::Value& block, const std::string& prefix, const char* key, Bound bound, float& out,
                   HydroConfigError& err)
    {
        if (!block.isMember(key)) { return true; }
        const std::string full = prefix + key;
        const Json::Value& v = block[key];
        if (!v.isNumeric()) { return Fail(err, full, "not numeric"); }
        const double d = v.asDouble();
        if (!std::isfinite(d)) { return Fail(err, full, "not finite"); }
        switch (bound)
        {
        case Bound::NonNegative:     if (!(d >= 0.0)) { return Fail(err, full, "must be >= 0"); } break;
        case Bound::Positive:        if (!(d > 0.0)) { return Fail(err, full, "must be > 0"); } break;
        case Bound::UnitOpenClosed:  if (!(d > 0.0 && d <= 1.0)) { return Fail(err, full, "out of range (0, 1]"); } break;
        }
        out = static_cast<float>(d);
        return true;
    }

    bool ReadRamp(const Json::Value& block, const std::string& prefix, Dia::Core::Containers::String64& out,
                  HydroConfigError& err)
    {
        if (!block.isMember("ramp")) { return true; }
        const std::string full = prefix + "ramp";
        const Json::Value& v = block["ramp"];
        if (!v.isString()) { return Fail(err, full, "not a string"); }
        const std::string s = v.asString();
        if (s.empty()) { return Fail(err, full, "empty"); }
        if (s.size() > 63) { return Fail(err, full, "longer than 63 characters"); }
        out.SetText(s.c_str());
        return true;
    }

    // Returns the sub-block, or null when absent. Sets err and `ok=false` when present but not an object.
    const Json::Value& SubBlock(const Json::Value& block, const char* name, bool& ok, HydroConfigError& err)
    {
        static const Json::Value kNull;
        if (!block.isMember(name)) { return kNull; }
        const Json::Value& v = block[name];
        if (v.isNull()) { return kNull; }
        if (!v.isObject()) { Fail(err, name, "not an object"); ok = false; return kNull; }
        return v;
    }
}

FloodEpisodeConfig HydroEventConfig::FloodConfig() const
{
    FloodEpisodeConfig c;
    c.minSize = floodMinCells;
    return c;
}

DryRiverConfig HydroEventConfig::DryConfig(float lowFlowFraction, float floodMinFlow) const
{
    DryRiverConfig c;
    c.dryMinCells = dryMinCells;
    c.lowFlowFraction = lowFlowFraction;
    c.floodMinFlow = floodMinFlow;
    return c;
}

LakeRecordConfig HydroEventConfig::LakeConfig() const
{
    LakeRecordConfig c;
    c.recordMargin = recordMargin;
    c.recordWarmupWeeks = recordWarmupWeeks;
    return c;
}

FreezeUpConfig HydroEventConfig::FreezeConfig(float iceCrossingMin, float floodMinFlow) const
{
    FreezeUpConfig c;
    c.freezeUpFraction = freezeUpFraction;
    c.iceCrossingMin = iceCrossingMin;
    c.floodMinFlow = floodMinFlow;
    return c;
}

bool ValidateHydroEventConfig(const Json::Value& block, HydroEventConfig& out, HydroConfigError& err)
{
    out = HydroEventConfig();
    err = HydroConfigError();
    if (block.isNull()) { return true; }
    if (!block.isObject()) { err.Set("hydro_events", "not an object"); return false; }

    HydroEventConfig c;
    const std::string none;
    const bool ok = ReadUInt(block, none, "flood_min_cells", 1u, 1000000u, c.floodMinCells, err)
                 && ReadUInt(block, none, "dry_min_cells", 1u, 1000000u, c.dryMinCells, err)
                 && ReadFloat(block, none, "record_margin", Bound::NonNegative, c.recordMargin, err)
                 && ReadUInt(block, none, "record_warmup_weeks", 0u, 520u, c.recordWarmupWeeks, err)
                 && ReadFloat(block, none, "freeze_up_fraction", Bound::UnitOpenClosed, c.freezeUpFraction, err)
                 && ReadFloat(block, none, "balance_tolerance", Bound::Positive, c.balanceTolerance, err);
    if (!ok) { return false; }
    out = c;
    return true;
}

bool ValidateHydroOverlayConfig(const Json::Value& block, HydroOverlayConfig& out, HydroConfigError& err)
{
    out = HydroOverlayConfig();
    err = HydroConfigError();
    if (block.isNull()) { return true; }
    if (!block.isObject()) { err.Set("hydro_overlay", "not an object"); return false; }

    HydroOverlayConfig c;
    const uint32_t ceiling = HydroOverlayConfig::kMaxPrimitivesCeiling;
    bool ok = true;

    const Json::Value& inundation = SubBlock(block, "inundation", ok, err);
    ok = ok && ReadUInt(inundation, "inundation.", "max_primitives", 1u, ceiling, c.inundation.maxPrimitives, err);

    const Json::Value& fullness = ok ? SubBlock(block, "basin_fullness", ok, err) : inundation;
    ok = ok && ReadUInt(fullness, "basin_fullness.", "max_primitives", 1u, ceiling, c.basinFullness.maxPrimitives, err)
            && ReadRamp(fullness, "basin_fullness.", c.basinFullness.ramp, err);

    const Json::Value& arrows = ok ? SubBlock(block, "flow_arrows", ok, err) : inundation;
    ok = ok && ReadUInt(arrows, "flow_arrows.", "max_primitives", 1u, ceiling, c.flowArrows.maxPrimitives, err)
            && ReadRamp(arrows, "flow_arrows.", c.flowArrows.ramp, err)
            && ReadFloat(arrows, "flow_arrows.", "scale", Bound::Positive, c.flowArrows.scale, err)
            && ReadFloat(arrows, "flow_arrows.", "threshold", Bound::NonNegative, c.flowArrows.threshold, err);

    if (!ok) { return false; }
    out = c;
    return true;
}

EventCapResult ApplyEventCaps(const float* sizes, uint32_t count)
{
    EventCapResult r;
    if (sizes == nullptr) { count = 0; }

    // Selection of the best kMax by (size desc, index asc); NaN is below every real size.
    auto better = [&](uint32_t a, uint32_t b)
    {
        const float sa = sizes[a];
        const float sb = sizes[b];
        const bool na = std::isnan(sa);
        const bool nb = std::isnan(sb);
        if (na != nb) { return nb; }
        if (!na && sa != sb) { return sa > sb; }
        return a < b;
    };

    for (uint32_t i = 0; i < count; ++i)
    {
        // Insert i into the ranked list, dropping the last when full.
        uint32_t pos = r.keptCount;
        while (pos > 0 && better(i, r.kept[pos - 1])) { --pos; }
        if (pos >= kMaxEventsPerTypePerWeek) { continue; }
        const uint32_t last = (r.keptCount < kMaxEventsPerTypePerWeek) ? r.keptCount : kMaxEventsPerTypePerWeek - 1;
        for (uint32_t k = last; k > pos; --k) { r.kept[k] = r.kept[k - 1]; }
        r.kept[pos] = i;
        if (r.keptCount < kMaxEventsPerTypePerWeek) { ++r.keptCount; }
    }
    r.dropped = count - r.keptCount;
    return r;
}

}  // namespace Hydrology
}  // namespace CoW
