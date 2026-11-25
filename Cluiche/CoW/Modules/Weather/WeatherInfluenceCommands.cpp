#include <Modules/Weather/WeatherInfluenceCommands.h>

#include <DiaObservation/Log/DiaLog.h>
#include <DiaObservation/Trace/DiaTrace.h>
#include <DraoiHexWorldWeather/InfluenceKindCatalogue.h>

#include <cmath>
#include <cstring>
#include <string>

namespace CoW {

namespace {

namespace DW = Draoi::HexWorld::Weather;

constexpr const char* kChannel = Weather::kLogChannel;
constexpr uint32_t kMaxCellsInRequest = DW::InfluenceBook::kMaxPooledCells;

Json::Value Error(const char* field, const std::string& message)
{
    Json::Value r(Json::objectValue);
    r["success"] = false;
    r["error"] = std::string(field) + ": " + message;
    r["field"] = field;
    return r;
}

void SetErr(InfluenceCommandError& err, const char* field, const char* message)
{
    err.field.SetText(field);
    err.message.SetText(message);
}

bool IsWholeNumber(const Json::Value& v, double max, uint32_t& out)
{
    if (!v.isNumeric()) { return false; }
    const double d = v.asDouble();
    if (!(d >= 0.0) || d > max || d != std::floor(d)) { return false; }
    out = static_cast<uint32_t>(d);
    return true;
}

// A name field (kind, source): a string that fits a StringCRC (63 characters).
bool ReadName(const Json::Value& args, const char* key, bool required, Dia::Core::Containers::String64& out,
              bool& present, InfluenceCommandError& err)
{
    present = args.isMember(key);
    if (!present)
    {
        if (required) { SetErr(err, key, "missing"); return false; }
        return true;
    }
    if (!args[key].isString()) { SetErr(err, key, "not a string"); return false; }
    const std::string& text = args[key].asString();
    if (text.size() >= Dia::Core::StringCRC::kStringLength) { SetErr(err, key, "too long"); return false; }
    out.SetText(text.c_str());
    return true;
}

bool ParseFalloffName(const char* name, DW::InfluenceFalloff& out)
{
    if (std::strcmp(name, "none") == 0)   { out = DW::InfluenceFalloff::None;   return true; }
    if (std::strcmp(name, "linear") == 0) { out = DW::InfluenceFalloff::Linear; return true; }
    if (std::strcmp(name, "smooth") == 0) { out = DW::InfluenceFalloff::Smooth; return true; }
    return false;
}

const char* FalloffName(DW::InfluenceFalloff f)
{
    switch (f)
    {
    case DW::InfluenceFalloff::None:   return "none";
    case DW::InfluenceFalloff::Linear: return "linear";
    case DW::InfluenceFalloff::Smooth: return "smooth";
    }
    return "unknown";
}

const char* StateName(DW::InfluenceState s)
{
    switch (s)
    {
    case DW::InfluenceState::Pending:  return "pending";
    case DW::InfluenceState::InFlight: return "in_flight";
    case DW::InfluenceState::Active:   return "active";
    }
    return "unknown";
}

// Which request field each book rejection belongs to; they differ between the influence command and `force storm`.
struct FieldNames
{
    const char* strength;
    const char* weeks;
    const char* radius;
    const char* centre;
    const char* cells;
};

constexpr FieldNames kCommandFields = { "strength", "weeks", "radius", "centre", "cells" };
constexpr FieldNames kStormFields = { "intensity", "weeks", "radius", "cell", "cell" };

// The error reply for a book rejection: names the reason (and its field when one request field caused it).
Json::Value RejectionReply(DW::InfluenceRejectReason reason, const FieldNames& f, bool isCircle)
{
    const char* name = DW::InfluenceRejectReasonName(reason);
    const char* field = nullptr;
    switch (reason)
    {
    case DW::InfluenceRejectReason::BadKind:           field = "kind"; break;
    case DW::InfluenceRejectReason::BadStrength:       field = f.strength; break;
    case DW::InfluenceRejectReason::BadLifetime:       field = f.weeks; break;
    case DW::InfluenceRejectReason::RadiusTooLarge:    field = f.radius; break;
    case DW::InfluenceRejectReason::CellOutOfRange:    field = isCircle ? f.centre : f.cells; break;
    case DW::InfluenceRejectReason::EmptyRegion:
    case DW::InfluenceRejectReason::RegionStorageFull: field = isCircle ? f.centre : f.cells; break;
    case DW::InfluenceRejectReason::FalloffOnCellSet:  field = "falloff"; break;
    case DW::InfluenceRejectReason::NotReady:
    case DW::InfluenceRejectReason::ActiveCapReached:
    case DW::InfluenceRejectReason::None:              break;
    }
    Json::Value r(Json::objectValue);
    r["success"] = false;
    r["reason"] = name;
    if (field != nullptr)
    {
        r["error"] = std::string(field) + ": " + name;
        r["field"] = field;
    }
    else
    {
        r["error"] = name;
    }
    DIA_LOG_WARNING(kChannel, "WTH: cow.weather influence rejected: %s", name);
    return r;
}

}  // namespace

bool ParseInfluenceCommand(const Json::Value& args, const DW::InfluenceKindCatalogue& catalogue, InfluenceCommand& cmd,
                           InfluenceCommandError& err)
{
    if (!args.isObject()) { SetErr(err, "action", "the arguments must be a JSON object"); return false; }
    if (!args.isMember("action") || !args["action"].isString()) { SetErr(err, "action", "missing or not a string"); return false; }
    const std::string action = args["action"].asString();

    if (action == "list") { cmd.action = InfluenceAction::List; return true; }

    if (action == "remove")
    {
        cmd.action = InfluenceAction::Remove;
        if (!args.isMember("id")) { SetErr(err, "id", "missing"); return false; }
        if (!IsWholeNumber(args["id"], 4294967295.0, cmd.id) || cmd.id == 0) { SetErr(err, "id", "not a positive whole number"); return false; }
        return true;
    }

    if (action == "clear")
    {
        cmd.action = InfluenceAction::Clear;
        if (!ReadName(args, "source", false, cmd.sourceText, cmd.hasSource, err)) { return false; }
        return true;
    }

    if (action != "add")
    {
        SetErr(err, "action", "unknown action (expected add, remove, list or clear)");
        return false;
    }

    cmd.action = InfluenceAction::Add;
    bool present = false;
    if (!ReadName(args, "kind", true, cmd.kindText, present, err)) { return false; }
    if (catalogue.Find(Dia::Core::StringCRC(cmd.kindText.AsCStr())) == nullptr) { SetErr(err, "kind", "not a kind in the catalogue"); return false; }
    cmd.sourceText.SetText(WeatherInfluenceCommands::kDefaultSource);
    if (!ReadName(args, "source", false, cmd.sourceText, present, err)) { return false; }

    if (!args.isMember("strength")) { SetErr(err, "strength", "missing"); return false; }
    if (!args["strength"].isNumeric()) { SetErr(err, "strength", "not numeric"); return false; }
    cmd.strength = args["strength"].asFloat();

    uint32_t weeks = 0;
    if (!args.isMember("weeks")) { SetErr(err, "weeks", "missing"); return false; }
    if (!IsWholeNumber(args["weeks"], 65535.0, weeks) || weeks == 0) { SetErr(err, "weeks", "not a whole number in [1, 65535]"); return false; }
    cmd.weeks = static_cast<uint16_t>(weeks);

    if (args.isMember("falloff"))
    {
        if (!args["falloff"].isString() || !ParseFalloffName(args["falloff"].asCString(), cmd.falloff))
        {
            SetErr(err, "falloff", "expected none, linear or smooth");
            return false;
        }
        cmd.hasFalloff = true;
    }

    const bool hasCells = args.isMember("cells");
    const bool hasCircle = args.isMember("centre") || args.isMember("radius");
    if (hasCells == hasCircle)
    {
        SetErr(err, "region", hasCells ? "give cells or centre + radius, not both" : "give cells, or centre + radius");
        return false;
    }
    if (hasCells)
    {
        cmd.isCircle = false;
        const Json::Value& cells = args["cells"];
        if (!cells.isArray() || cells.size() == 0) { SetErr(err, "cells", "expected a non-empty list of cell indices"); return false; }
        if (cells.size() > kMaxCellsInRequest) { SetErr(err, "cells", "too many cells"); return false; }
        cmd.cells.Reserve(cells.size());
        for (Json::ArrayIndex i = 0; i < cells.size(); ++i)
        {
            uint32_t c = 0;
            if (!IsWholeNumber(cells[i], 4294967295.0, c)) { SetErr(err, "cells", "every entry must be a whole cell index"); return false; }
            cmd.cells.Add(c);
        }
        return true;
    }
    cmd.isCircle = true;
    if (!args.isMember("centre")) { SetErr(err, "centre", "missing"); return false; }
    if (!args.isMember("radius")) { SetErr(err, "radius", "missing"); return false; }
    if (!IsWholeNumber(args["centre"], 4294967295.0, cmd.centre)) { SetErr(err, "centre", "not a whole cell index"); return false; }
    uint32_t radius = 0;
    if (!IsWholeNumber(args["radius"], 65535.0, radius)) { SetErr(err, "radius", "not a whole number in [0, 65535]"); return false; }
    cmd.radius = static_cast<uint16_t>(radius);
    return true;
}

Json::Value WeatherInfluenceCommands::Handle(const Json::Value& args)
{
    DIA_TRACE_ZONE("WeatherInfluenceCommands::Handle", Dia::Observation::Trace::Category::kNone);
    InfluenceCommand cmd;
    InfluenceCommandError err;
    if (!ParseInfluenceCommand(args, mStage.GetInfluenceCatalogue(), cmd, err))
    {
        DIA_LOG_WARNING(kChannel, "WTH: cow.weather.influence rejected: %s: %s", err.field.AsCStr(), err.message.AsCStr());
        return Error(err.field.AsCStr(), err.message.AsCStr());
    }
    switch (cmd.action)
    {
    case InfluenceAction::Add:    return Add(cmd);
    case InfluenceAction::Remove: return Remove(cmd);
    case InfluenceAction::List:   return List();
    case InfluenceAction::Clear:  return Clear(cmd);
    }
    return Error("action", "unknown action");
}

Json::Value WeatherInfluenceCommands::AddReply(const DW::InfluenceResult& result, const char* kind, const char* source) const
{
    Json::Value r(Json::objectValue);
    r["success"] = true;
    r["id"] = result.id;
    r["kind"] = kind;
    r["source"] = source;
    r["message"] = "influence " + std::to_string(result.id) + " added; it takes effect at the next weekly step";
    DIA_LOG_INFO(kChannel, "WTH: influence %u (%s, source '%s') added by command", static_cast<unsigned>(result.id), kind, source);
    return r;
}

Json::Value WeatherInfluenceCommands::Add(const InfluenceCommand& cmd)
{
    DW::InfluenceDesc desc;
    desc.kind = Dia::Core::StringCRC(cmd.kindText.AsCStr());
    desc.source.system = Dia::Core::StringCRC(cmd.sourceText.AsCStr());
    desc.strength = cmd.strength;
    desc.lifetimeWeeks = cmd.weeks;
    desc.region.isCircle = cmd.isCircle;
    if (cmd.isCircle)
    {
        desc.region.centre = cmd.centre;
        desc.region.radius = cmd.radius;
        const DW::InfluenceKindRow* row = mStage.GetInfluenceCatalogue().Find(desc.kind);
        desc.falloff = cmd.hasFalloff ? cmd.falloff : (row != nullptr ? row->defaultFalloff : DW::InfluenceFalloff::Smooth);
    }
    else
    {
        desc.region.cells.Reserve(cmd.cells.Size());
        for (uint32_t i = 0; i < cmd.cells.Size(); ++i) { desc.region.cells.Add(cmd.cells[i]); }
        desc.falloff = cmd.hasFalloff ? cmd.falloff : DW::InfluenceFalloff::None;   // a cell set has no falloff
    }
    const DW::InfluenceResult result = mStage.AddInfluence(desc);
    if (!result.Ok()) { return RejectionReply(result.reason, kCommandFields, cmd.isCircle); }
    return AddReply(result, cmd.kindText.AsCStr(), cmd.sourceText.AsCStr());
}

Json::Value WeatherInfluenceCommands::AddStorm(uint32_t cell, float intensity, uint32_t weeks, uint32_t radius)
{
    DIA_TRACE_ZONE("WeatherInfluenceCommands::AddStorm", Dia::Observation::Trace::Category::kNone);
    DW::InfluenceDesc desc;
    desc.kind = Dia::Core::StringCRC(kStormKind);
    desc.source.system = Dia::Core::StringCRC(kStormSource);
    desc.region.isCircle = true;
    desc.region.centre = cell;
    desc.region.radius = static_cast<uint16_t>(radius > 65535u ? 65535u : radius);
    desc.strength = intensity * mStage.GetInfluenceRules().maxStrength;
    desc.lifetimeWeeks = static_cast<uint16_t>(weeks > 65535u ? 65535u : weeks);
    const DW::InfluenceKindRow* row = mStage.GetInfluenceCatalogue().Find(desc.kind);
    desc.falloff = row != nullptr ? row->defaultFalloff : DW::InfluenceFalloff::Smooth;
    const DW::InfluenceResult result = mStage.AddInfluence(desc);
    if (!result.Ok()) { return RejectionReply(result.reason, kStormFields, true); }
    return AddReply(result, kStormKind, kStormSource);
}

Json::Value WeatherInfluenceCommands::Remove(const InfluenceCommand& cmd)
{
    if (!mStage.RemoveInfluence(cmd.id)) { return Error("id", "no influence with that id"); }
    DIA_LOG_INFO(kChannel, "WTH: influence %u removed by command", static_cast<unsigned>(cmd.id));
    Json::Value r(Json::objectValue);
    r["success"] = true;
    r["id"] = cmd.id;
    r["message"] = "influence " + std::to_string(cmd.id) + " removed";
    return r;
}

Json::Value WeatherInfluenceCommands::List() const
{
    Dia::Core::Containers::DynamicArray<DW::InfluenceInfo> list;
    mStage.ListInfluences(list);
    Json::Value r(Json::objectValue);
    r["success"] = true;
    r["count"] = list.Size();
    Json::Value items(Json::arrayValue);
    for (uint32_t i = 0; i < list.Size(); ++i)
    {
        const DW::InfluenceInfo& info = list[i];
        Json::Value e(Json::objectValue);
        e["id"] = info.id;
        e["kind"] = info.desc.kind.AsChar();
        e["source"] = info.desc.source.system.AsChar();
        e["state"] = StateName(info.state);
        e["strength"] = static_cast<double>(info.desc.strength);
        e["weeks"] = info.desc.lifetimeWeeks;
        e["weeks_applied"] = info.weeksApplied;
        e["weeks_remaining"] = info.weeksRemaining;
        e["falloff"] = FalloffName(info.desc.falloff);
        e["added_day"] = info.addedDay;
        if (info.desc.region.isCircle)
        {
            e["centre"] = info.desc.region.centre;
            e["radius"] = info.desc.region.radius;
        }
        else
        {
            Json::Value cells(Json::arrayValue);
            for (uint32_t c = 0; c < info.desc.region.cells.Size(); ++c) { cells.append(info.desc.region.cells[c]); }
            e["cells"] = cells;
        }
        items.append(e);
    }
    r["influences"] = items;
    const DW::InfluenceKindCatalogue& catalogue = mStage.GetInfluenceCatalogue();
    Json::Value kinds(Json::arrayValue);
    for (uint32_t i = 0; i < catalogue.Count(); ++i) { kinds.append(catalogue.At(i).idText.AsCStr()); }
    r["kinds"] = kinds;
    Json::Value rejected(Json::objectValue);   // per-source reject counts (not a metric: cardinality)
    for (uint32_t i = 0; i < mStage.RejectedSourceCount(); ++i) { rejected[mStage.RejectedSource(i).AsChar()] = mStage.RejectedBySource(i); }
    if (mStage.RejectedOther() > 0) { rejected["other"] = mStage.RejectedOther(); }
    r["rejected_by_source"] = rejected;
    return r;
}

Json::Value WeatherInfluenceCommands::Clear(const InfluenceCommand& cmd)
{
    const uint32_t removed = cmd.hasSource ? mStage.RemoveInfluencesBySource(Dia::Core::StringCRC(cmd.sourceText.AsCStr()))
                                           : mStage.ClearInfluences();
    DIA_LOG_INFO(kChannel, "WTH: influence clear by command removed %u", static_cast<unsigned>(removed));
    Json::Value r(Json::objectValue);
    r["success"] = true;
    r["removed"] = removed;
    r["message"] = std::to_string(removed) + " influence(s) removed";
    return r;
}

} // namespace CoW
