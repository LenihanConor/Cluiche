#include <DraoiHexWorldWeather/InfluenceKindCatalogue.h>

#include <cmath>
#include <string>
#include <cstring>

namespace Draoi {
namespace HexWorld {
namespace Weather {

namespace
{
    struct Column
    {
        const char* key;
        float InfluenceKindRow::* member;
        bool optional;   // a sidecar without this column's entry is accepted; a row that sets it is then rejected
    };

    const Column kNumericColumns[] = {
        { "pressure",    &InfluenceKindRow::pressure, false },
        { "temperature", &InfluenceKindRow::temperature, false },
        { "moisture",    &InfluenceKindRow::moisture, false },
        { "water",       &InfluenceKindRow::water, false },
        { "preview.cloud_add",   &InfluenceKindRow::previewCloudAdd, true },
        { "preview.precip_add",  &InfluenceKindRow::previewPrecipAdd, true },
        { "preview.cloud_scale", &InfluenceKindRow::previewCloudScale, true },
        { "preview.temp_add",    &InfluenceKindRow::previewTempAdd, true },
    };

    constexpr uint32_t kNumericCount = sizeof(kNumericColumns) / sizeof(kNumericColumns[0]);

    struct Range { float min = 0.0f; float max = 0.0f; float def = 0.0f; bool present = true; };

    const Json::Value* FindEntry(const Json::Value& sidecar, const char* column)
    {
        const std::string key = std::string("kinds[].") + column;
        const Json::Value& entries = sidecar["entries"];
        if (!entries.isArray()) { return nullptr; }
        for (const Json::Value& e : entries)
        {
            if (e.isObject() && e["key"].isString() && e["key"].asString() == key) { return &e; }
        }
        return nullptr;
    }

    bool Fail(InfluenceKindError& err, const char* file, const char* record, const char* field, const char* reason)
    {
        err.file.SetText(file != nullptr ? file : "");
        err.record.SetText(record);
        err.field.SetText(field);
        err.reason.SetText(reason);
        return false;
    }

    bool ParseFalloff(const std::string& s, InfluenceFalloff& out)
    {
        if (s == "none")   { out = InfluenceFalloff::None;   return true; }
        if (s == "linear") { out = InfluenceFalloff::Linear; return true; }
        if (s == "smooth") { out = InfluenceFalloff::Smooth; return true; }
        return false;
    }

    bool IsKnownKey(const std::string& k)
    {
        if (k == "id" || k == "name" || k == "mode" || k == "default_falloff" || k == "parameters") { return true; }
        for (const Column& c : kNumericColumns) { if (k == c.key) { return true; } }
        return false;
    }
}

Dia::Core::Containers::String256 InfluenceKindError::Message() const
{
    Dia::Core::Containers::String256 m;
    m.FormatArgs("%s: record '%s' field '%s': %s", file.AsCStr(), record.AsCStr(), field.AsCStr(), reason.AsCStr());
    return m;
}

bool InfluenceKindCatalogue::Load(const Json::Value& data, const Json::Value& sidecar, const char* fileName, InfluenceKindError& err,
                                const IParamLegality* legality)
{
    if (!sidecar.isObject() || !sidecar["entries"].isArray())
    {
        return Fail(err, fileName, "", "sidecar", "sidecar missing or has no entries");
    }

    Range ranges[kNumericCount];
    for (uint32_t i = 0; i < kNumericCount; ++i)
    {
        const Json::Value* e = FindEntry(sidecar, kNumericColumns[i].key);
        if (e == nullptr && kNumericColumns[i].optional) { ranges[i].present = false; continue; }
        if (e == nullptr || !(*e)["min"].isNumeric() || !(*e)["max"].isNumeric())
        {
            return Fail(err, fileName, "", kNumericColumns[i].key, "sidecar has no range for this column");
        }
        ranges[i].min = static_cast<float>((*e)["min"].asDouble());
        ranges[i].max = static_cast<float>((*e)["max"].asDouble());
        ranges[i].def = (*e)["default"].isNumeric() ? static_cast<float>((*e)["default"].asDouble()) : 0.0f;
    }
    InfluenceFalloff defaultFalloff = InfluenceFalloff::Smooth;
    if (const Json::Value* e = FindEntry(sidecar, "default_falloff"))
    {
        if ((*e)["default"].isString()) { ParseFalloff((*e)["default"].asString(), defaultFalloff); }
    }

    float valueMin = -1.0e6f, valueMax = 1.0e6f;
    if (const Json::Value* e = FindEntry(sidecar, "parameters[].value"))
    {
        if ((*e)["min"].isNumeric()) { valueMin = static_cast<float>((*e)["min"].asDouble()); }
        if ((*e)["max"].isNumeric()) { valueMax = static_cast<float>((*e)["max"].asDouble()); }
    }

    if (!data.isObject() || !data["format"].isString() || data["format"].asString() != "draoi.weather_influence_kinds")
    {
        return Fail(err, fileName, "", "format", "format must be 'draoi.weather_influence_kinds'");
    }
    if (!data["version"].isInt() || data["version"].asInt() != 1)
    {
        return Fail(err, fileName, "", "version", "version must be 1");
    }
    const Json::Value& kinds = data["kinds"];
    if (!kinds.isArray())
    {
        return Fail(err, fileName, "", "kinds", "kinds must be an array");
    }

    Dia::Core::Containers::DynamicArray<InfluenceKindRow> rows(kinds.size() > 0 ? kinds.size() : 1u);
    for (Json::ArrayIndex idx = 0; idx < kinds.size(); ++idx)
    {
        const Json::Value& jr = kinds[idx];
        const std::string indexNameStr = "#" + std::to_string(idx);
        const char* indexName = indexNameStr.c_str();
        if (!jr.isObject()) { return Fail(err, fileName, indexName, "kinds", "row is not an object"); }

        if (!jr["id"].isString() || jr["id"].asString().empty())
        {
            return Fail(err, fileName, indexName, "id", "id missing or empty");
        }
        InfluenceKindRow row;
        const std::string idStr = jr["id"].asString();
        if (idStr.size() >= 64) { return Fail(err, fileName, indexName, "id", "id too long"); }
        row.idText.SetText(idStr.c_str());
        row.id = Dia::Core::StringCRC(idStr.c_str());
        for (unsigned int p = 0; p < rows.Size(); ++p)
        {
            if (std::strcmp(rows[p].idText.AsCStr(), idStr.c_str()) == 0) { return Fail(err, fileName, idStr.c_str(), "id", "duplicate id"); }
        }

        for (const std::string& key : jr.getMemberNames())
        {
            if (!IsKnownKey(key)) { return Fail(err, fileName, row.idText.AsCStr(), key.c_str(), "unknown key"); }
        }

        if (!jr["name"].isString() || jr["name"].asString().empty())
        {
            return Fail(err, fileName, row.idText.AsCStr(), "name", "name missing or empty");
        }
        if (jr["name"].asString().size() >= 64) { return Fail(err, fileName, row.idText.AsCStr(), "name", "name too long"); }
        row.name.SetText(jr["name"].asString().c_str());

        const std::string mode = jr["mode"].isString() ? jr["mode"].asString() : std::string();
        if (mode == "impulse")        { row.mode = InfluenceMode::Impulse; }
        else if (mode == "sustained") { row.mode = InfluenceMode::Sustained; }
        else { return Fail(err, fileName, row.idText.AsCStr(), "mode", "mode must be 'impulse' or 'sustained'"); }

        for (uint32_t i = 0; i < kNumericCount; ++i)
        {
            const char* key = kNumericColumns[i].key;
            float value = ranges[i].def;
            if (jr.isMember(key))
            {
                if (!ranges[i].present) { return Fail(err, fileName, row.idText.AsCStr(), key, "sidecar has no range for this column"); }
                if (!jr[key].isNumeric()) { return Fail(err, fileName, row.idText.AsCStr(), key, "value is not a number"); }
                value = static_cast<float>(jr[key].asDouble());
                if (!std::isfinite(value) || value < ranges[i].min || value > ranges[i].max)
                {
                    return Fail(err, fileName, row.idText.AsCStr(), key, "value outside the sidecar range");
                }
            }
            row.*(kNumericColumns[i].member) = value;
        }

        row.defaultFalloff = defaultFalloff;
        if (jr.isMember("default_falloff"))
        {
            if (!jr["default_falloff"].isString() || !ParseFalloff(jr["default_falloff"].asString(), row.defaultFalloff))
            {
                return Fail(err, fileName, row.idText.AsCStr(), "default_falloff", "default_falloff must be 'none', 'linear' or 'smooth'");
            }
        }

        if (jr.isMember("parameters"))
        {
            const Json::Value& jp = jr["parameters"];
            if (!jp.isArray()) { return Fail(err, fileName, row.idText.AsCStr(), "parameters", "parameters must be an array"); }
            if (jp.size() > InfluenceKindRow::kMaxParameters)
            {
                return Fail(err, fileName, row.idText.AsCStr(), "parameters", "too many parameter effects on one kind");
            }
            if (jp.size() > 0 && legality == nullptr)
            {
                return Fail(err, fileName, row.idText.AsCStr(), "parameters", "parameter effects are not supported here (no parameter file to check them against)");
            }
            for (Json::ArrayIndex pi = 0; pi < jp.size(); ++pi)
            {
                const Json::Value& e = jp[pi];
                const std::string field = "parameters[" + std::to_string(pi) + "]";
                if (!e.isObject()) { return Fail(err, fileName, row.idText.AsCStr(), field.c_str(), "parameter effect is not an object"); }
                for (const std::string& k : e.getMemberNames())
                {
                    if (k != "key" && k != "op" && k != "value")
                    {
                        return Fail(err, fileName, row.idText.AsCStr(), (field + "." + k).c_str(), "unknown key");
                    }
                }
                if (!e["key"].isString() || e["key"].asString().empty() || e["key"].asString().size() >= 128)
                {
                    return Fail(err, fileName, row.idText.AsCStr(), (field + ".key").c_str(), "key missing, empty or too long");
                }
                KindParameter kp;
                kp.key.SetText(e["key"].asString().c_str());
                kp.keyId = Dia::Core::StringCRC(e["key"].asString().c_str());
                const std::string op = e["op"].isString() ? e["op"].asString() : std::string();
                if (op == "add")           { kp.op = KindParameterOp::Add; }
                else if (op == "multiply") { kp.op = KindParameterOp::Multiply; }
                else if (op == "override") { kp.op = KindParameterOp::Override; }
                else { return Fail(err, fileName, row.idText.AsCStr(), (field + ".op").c_str(), "op must be 'add', 'multiply' or 'override'"); }
                if (!e["value"].isNumeric()) { return Fail(err, fileName, row.idText.AsCStr(), (field + ".value").c_str(), "value is not a number"); }
                kp.value = static_cast<float>(e["value"].asDouble());
                if (!std::isfinite(kp.value) || kp.value < valueMin || kp.value > valueMax)
                {
                    return Fail(err, fileName, row.idText.AsCStr(), (field + ".value").c_str(), "value outside the sidecar range");
                }
                Dia::Core::Containers::String256 why;
                if (!legality->IsLegal(kp.key.AsCStr(), kp.op, kp.value, why))
                {
                    return Fail(err, fileName, row.idText.AsCStr(), (field + ".key").c_str(), why.AsCStr());
                }
                row.parameters[row.parameterCount++] = kp;
            }
        }
        rows.Add(row);
    }

    SetRows(rows);
    return true;
}

void InfluenceKindCatalogue::SetRows(const Dia::Core::Containers::DynamicArray<InfluenceKindRow>& rows)
{
    mRows.RemoveAll();
    mRows.Reserve(rows.Size() > 0 ? rows.Size() : 1u);
    for (unsigned int i = 0; i < rows.Size(); ++i) { mRows.Add(rows[i]); }
}

void InfluenceKindCatalogue::CopyFrom(const InfluenceKindCatalogue& o)
{
    SetRows(o.mRows);
}

const InfluenceKindRow* InfluenceKindCatalogue::Find(Dia::Core::StringCRC id) const
{
    for (unsigned int i = 0; i < mRows.Size(); ++i)
    {
        if (mRows[i].id == id) { return &mRows[i]; }
    }
    return nullptr;
}

bool FindRemovedKindInUse(const InfluenceKindCatalogue& current, const InfluenceKindCatalogue& next,
                          const InfluenceBook& book, InfluenceKindInUse& out)
{
    Dia::Core::Containers::DynamicArray<InfluenceInfo> live;
    book.List(live);
    for (unsigned int i = 0; i < live.Size(); ++i)
    {
        const Dia::Core::StringCRC kind = live[i].desc.kind;
        if (next.Find(kind) != nullptr) { continue; }
        out.kind = kind;
        out.ids.RemoveAll();
        out.ids.Reserve(live.Size() > 0 ? live.Size() : 1u);
        for (unsigned int j = i; j < live.Size(); ++j)
        {
            if (live[j].desc.kind == kind) { out.ids.Add(live[j].id); }
        }
        const InfluenceKindRow* row = current.Find(kind);
        out.kindText = Dia::Core::Containers::String64(row != nullptr ? row->idText.AsCStr() : static_cast<const char*>(kind));
        return true;
    }
    return false;
}

} // namespace Weather
} // namespace HexWorld
} // namespace Draoi
