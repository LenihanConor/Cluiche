#include <DraoiHexWorldWeather/WeatherInfluenceCodec.h>

#include <algorithm>
#include <cmath>
#include <string>

namespace Draoi {
namespace HexWorld {
namespace Weather {

namespace
{
    bool Fail(InfluenceCodecError& err, const std::string& key, const std::string& reason)
    {
        err.key.SetText(key.c_str());
        err.reason.SetText(reason.c_str());
        return false;
    }

    std::string ItemKey(uint32_t i, const char* sub)
    {
        std::string k = "items[" + std::to_string(i) + "]";
        if (sub[0] != '\0') { k += "."; k += sub; }
        return k;
    }

    Json::Value NumberOf(uint32_t v) { return Json::Value(static_cast<Json::UInt>(v)); }
}

Dia::Core::Containers::String256 InfluenceCodecError::Message() const
{
    Dia::Core::Containers::String256 m;
    m.FormatArgs("influences: key '%s': %s", key.AsCStr(), reason.AsCStr());
    return m;
}

bool EncodeInfluences(const InfluenceBook& book, Json::Value& out)
{
    Dia::Core::Containers::DynamicArray<InfluenceInfo> list;
    book.List(list);

    Json::Value items(Json::arrayValue);
    for (uint32_t i = 0; i < list.Size(); ++i)
    {
        const InfluenceInfo& info = list[i];
        const char* kindText = info.desc.kind.AsChar();
        if (kindText == nullptr || kindText[0] == '\0') { return false; }

        Json::Value item(Json::objectValue);
        item["id"] = NumberOf(info.id);
        item["source"] = NumberOf(info.desc.source.system.Value());
        item["source_entity"] = NumberOf(info.desc.source.entity);
        item["kind"] = Json::Value(kindText);
        item["added_day"] = NumberOf(info.addedDay);

        Json::Value region(Json::objectValue);
        if (info.desc.region.isCircle)
        {
            region["mode"] = "circle";
            region["centre"] = NumberOf(info.desc.region.centre);
            region["radius"] = NumberOf(info.desc.region.radius);
            region["falloff"] = NumberOf(static_cast<uint32_t>(info.desc.falloff));
        }
        else
        {
            region["mode"] = "cells";
            Json::Value cells(Json::arrayValue);
            for (uint32_t c = 0; c < info.desc.region.cells.Size(); ++c) { cells.append(NumberOf(info.desc.region.cells[c])); }
            region["cells"] = cells;
        }
        item["region"] = region;
        item["strength"] = Json::Value(static_cast<double>(info.desc.strength));
        item["lifetime_weeks"] = NumberOf(info.desc.lifetimeWeeks);
        item["weeks_applied"] = NumberOf(info.weeksApplied);
        item["in_flight"] = Json::Value(info.state == InfluenceState::InFlight);
        items.append(item);
    }

    out = Json::Value(Json::objectValue);
    out["next_id"] = NumberOf(book.NextId());
    out["items"] = items;
    return true;
}

bool DecodeInfluences(const Json::Value& json, uint32_t cellCount, const InfluenceRules& rules,
                      const InfluenceKindCatalogue& catalogue, InfluenceBookState& out, InfluenceCodecError& err)
{
    if (!json.isObject()) { return Fail(err, "influences", "must be an object"); }
    if (!json["next_id"].isUInt() || json["next_id"].asUInt() == 0) { return Fail(err, "next_id", "must be an unsigned integer >= 1"); }
    if (!json["items"].isArray()) { return Fail(err, "items", "must be an array"); }

    const uint32_t nextId = json["next_id"].asUInt();
    const Json::Value& items = json["items"];
    const uint32_t maxItems = std::min<uint32_t>(rules.maxActive, InfluenceBook::kMaxEntries);
    if (items.size() > maxItems) { return Fail(err, "items", "more items than max_active"); }
    const uint64_t cellLimit = std::min<uint64_t>(rules.maxSetCells, InfluenceBook::kMaxPooledCells);

    InfluenceBookState scratch;
    scratch.nextId = nextId;
    if (items.size() > 0) { scratch.items.Reserve(items.size()); }
    uint64_t totalCells = 0;
    InfluenceId prevId = 0;
    bool havePrev = false;

    for (uint32_t i = 0; i < items.size(); ++i)
    {
        const Json::Value& j = items[i];
        if (!j.isObject()) { return Fail(err, ItemKey(i, ""), "must be an object"); }

        InfluenceSavedItem it;
        if (!j["id"].isUInt()) { return Fail(err, ItemKey(i, "id"), "must be an unsigned integer"); }
        it.id = j["id"].asUInt();
        if ((havePrev && it.id <= prevId) || it.id >= nextId) { return Fail(err, ItemKey(i, "id"), "ids must be strictly ascending and below next_id"); }
        prevId = it.id;
        havePrev = true;

        if (!j["source"].isUInt()) { return Fail(err, ItemKey(i, "source"), "must be an unsigned integer"); }
        static_cast<Dia::Core::CRC&>(it.desc.source.system) = j["source"].asUInt();
        if (!j["source_entity"].isUInt()) { return Fail(err, ItemKey(i, "source_entity"), "must be an unsigned integer"); }
        it.desc.source.entity = j["source_entity"].asUInt();

        if (!j["kind"].isString()) { return Fail(err, ItemKey(i, "kind"), "must be a catalogue id string"); }
        const std::string kindText = j["kind"].asString();
        if (kindText.size() >= Dia::Core::StringCRC::kStringLength) { return Fail(err, ItemKey(i, "kind"), "kind id too long"); }
        it.desc.kind = kindText.c_str();
        const InfluenceKindRow* row = catalogue.Find(it.desc.kind);
        if (row == nullptr) { return Fail(err, ItemKey(i, "kind"), "unknown kind '" + kindText + "'"); }
        it.mode = row->mode;
        it.pressure = row->pressure;
        it.temperature = row->temperature;
        it.moisture = row->moisture;
        it.water = row->water;

        if (!j["added_day"].isUInt()) { return Fail(err, ItemKey(i, "added_day"), "must be an unsigned integer"); }
        it.addedDay = j["added_day"].asUInt();

        if (!j["strength"].isNumeric()) { return Fail(err, ItemKey(i, "strength"), "must be a number"); }
        it.desc.strength = static_cast<float>(j["strength"].asDouble());
        if (!std::isfinite(it.desc.strength) || it.desc.strength <= 0.0f || it.desc.strength > rules.maxStrength)
        {
            return Fail(err, ItemKey(i, "strength"), "out of range (finite, > 0, <= max_strength)");
        }

        if (!j["lifetime_weeks"].isUInt()) { return Fail(err, ItemKey(i, "lifetime_weeks"), "must be an unsigned integer"); }
        const uint32_t lifetime = j["lifetime_weeks"].asUInt();
        if (lifetime == 0 || lifetime > rules.maxLifetimeWeeks || lifetime > 0xFFFFu)
        {
            return Fail(err, ItemKey(i, "lifetime_weeks"), "out of range (1..max_lifetime_weeks)");
        }
        it.desc.lifetimeWeeks = static_cast<uint16_t>(lifetime);

        if (!j["weeks_applied"].isUInt()) { return Fail(err, ItemKey(i, "weeks_applied"), "must be an unsigned integer"); }
        it.weeksApplied = j["weeks_applied"].asUInt();
        if (it.weeksApplied >= lifetime) { return Fail(err, ItemKey(i, "weeks_applied"), "must be below lifetime_weeks"); }

        if (!j["in_flight"].isBool()) { return Fail(err, ItemKey(i, "in_flight"), "must be a boolean"); }
        it.inFlight = j["in_flight"].asBool();

        const Json::Value& r = j["region"];
        if (!r.isObject()) { return Fail(err, ItemKey(i, "region"), "must be an object"); }
        if (!r["mode"].isString()) { return Fail(err, ItemKey(i, "region.mode"), "must be 'circle' or 'cells'"); }
        const std::string mode = r["mode"].asString();
        if (mode == "circle")
        {
            it.desc.region.isCircle = true;
            if (!r["centre"].isUInt()) { return Fail(err, ItemKey(i, "region.centre"), "must be an unsigned integer"); }
            it.desc.region.centre = r["centre"].asUInt();
            if (it.desc.region.centre >= cellCount) { return Fail(err, ItemKey(i, "region.centre"), "not below cell_count"); }
            if (!r["radius"].isUInt()) { return Fail(err, ItemKey(i, "region.radius"), "must be an unsigned integer"); }
            const uint32_t radius = r["radius"].asUInt();
            if (radius > rules.maxRadius || radius > 0xFFFFu) { return Fail(err, ItemKey(i, "region.radius"), "above max_radius"); }
            it.desc.region.radius = static_cast<uint16_t>(radius);
            if (!r["falloff"].isUInt() || r["falloff"].asUInt() > 2u) { return Fail(err, ItemKey(i, "region.falloff"), "unknown falloff (0, 1 or 2)"); }
            it.desc.falloff = static_cast<InfluenceFalloff>(r["falloff"].asUInt());
        }
        else if (mode == "cells")
        {
            it.desc.region.isCircle = false;
            if (r.isMember("falloff") && !(r["falloff"].isUInt() && r["falloff"].asUInt() == 0u))
            {
                return Fail(err, ItemKey(i, "region.falloff"), "a cell set must have falloff none");
            }
            it.desc.falloff = InfluenceFalloff::None;
            const Json::Value& cells = r["cells"];
            if (!cells.isArray() || cells.size() == 0) { return Fail(err, ItemKey(i, "region.cells"), "must be a non-empty array"); }
            totalCells += cells.size();
            if (totalCells > cellLimit) { return Fail(err, ItemKey(i, "region.cells"), "total cells above max_set_cells"); }
            it.desc.region.cells.Reserve(cells.size());
            for (uint32_t c = 0; c < cells.size(); ++c)
            {
                if (!cells[c].isUInt()) { return Fail(err, ItemKey(i, "region.cells"), "cell index must be an unsigned integer"); }
                const uint32_t v = cells[c].asUInt();
                if (v >= cellCount) { return Fail(err, ItemKey(i, "region.cells"), "cell index not below cell_count"); }
                if (c > 0 && v <= it.desc.region.cells[c - 1]) { return Fail(err, ItemKey(i, "region.cells"), "cells must be sorted and unique"); }
                it.desc.region.cells.Add(v);
            }
        }
        else
        {
            return Fail(err, ItemKey(i, "region.mode"), "must be 'circle' or 'cells'");
        }
        scratch.items.Add(it);
    }

    out.nextId = scratch.nextId;
    out.items.RemoveAll();
    if (scratch.items.Size() > out.items.Capacity()) { out.items.Reserve(scratch.items.Size()); }
    for (uint32_t i = 0; i < scratch.items.Size(); ++i) { out.items.Add(scratch.items[i]); }
    return true;
}

bool ValidateInfluences(const Json::Value& json, uint32_t cellCount, const InfluenceRules& rules,
                        const InfluenceKindCatalogue& catalogue, InfluenceCodecError& err)
{
    InfluenceBookState scratch;
    return DecodeInfluences(json, cellCount, rules, catalogue, scratch, err);
}

} // namespace Weather
} // namespace HexWorld
} // namespace Draoi
