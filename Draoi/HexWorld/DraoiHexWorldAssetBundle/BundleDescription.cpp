#include <DraoiHexWorldAssetBundle/BundleDescription.h>

#include <map>

namespace Draoi::HexWorld::AssetBundle
{
    namespace
    {
        using Flat = std::map<std::string, Json::Value>;

        bool IsEnvelopeKey(const std::string& key) { return key == "format" || key == "version" || key == "basedOn"; }

        void Flatten(const Json::Value& v, const std::string& prefix, Flat& out)
        {
            if (!v.isObject()) { return; }
            for (const std::string& name : v.getMemberNames())
            {
                const std::string key = prefix.empty() ? name : prefix + "." + name;
                if (prefix.empty() && IsEnvelopeKey(name)) { continue; }
                if (v[name].isObject()) { Flatten(v[name], key, out); }
                else { out[key] = v[name]; }
            }
        }

        bool SameValue(const Json::Value& a, const Json::Value& b)
        {
            if (a.isNumeric() && b.isNumeric()) { return a.asDouble() == b.asDouble(); }
            return a == b;
        }
    }

    const char* PartStateName(PartState state)
    {
        switch (state)
        {
        case PartState::Applied: return "applied";
        case PartState::Skipped: return "skipped";
        case PartState::Dropped: return "dropped";
        default:                 return "absent";
        }
    }

    std::vector<OverrideRow> BuildOverrideRows(const PartInput& part)
    {
        Flat pack, live, defaults;
        Flatten(part.pack, "", pack);
        Flatten(part.live, "", live);
        const bool haveDefaults = part.defaults.isObject();
        if (haveDefaults) { Flatten(part.defaults, "", defaults); }

        std::map<std::string, bool> keys;
        for (const auto& kv : pack) { keys[kv.first] = true; }
        for (const auto& kv : live) { keys[kv.first] = true; }

        std::vector<OverrideRow> rows;
        for (const auto& k : keys)
        {
            const std::string& key = k.first;
            const auto p = pack.find(key);
            const auto l = live.find(key);
            const auto d = defaults.find(key);

            OverrideRow row;
            row.part = part.name;
            row.key = key;
            row.stale = part.stale;
            if (d != defaults.end()) { row.defaultValue = d->second; }

            if (l != live.end())
            {
                row.overrideValue = l->second;
                row.clamped = p != pack.end() && !SameValue(p->second, l->second);
            }
            else
            {
                // Named by the pack but not in force. Only reportable when the defaults are known.
                if (!haveDefaults) { continue; }
                if (d != defaults.end() && SameValue(p->second, d->second)) { continue; }   // a no-op, not an override
                row.overrideValue = p->second;
                row.dropped = true;
            }
            rows.push_back(row);
        }
        return rows;
    }

    BundleDescription BuildBundleDescription(const DescriptionInput& input)
    {
        BundleDescription d;
        d.bundleId = input.bundleId;
        d.terrainSource = input.terrainSource;
        for (const PartInput& in : input.parts)
        {
            PartDescription p;
            p.name = in.name;
            p.path = in.path;
            p.state = in.path.empty() ? PartState::Absent
                    : in.dropped      ? PartState::Dropped
                    : in.applied      ? PartState::Applied
                                      : PartState::Skipped;
            p.stale = in.stale;
            if (in.stale)
            {
                p.staleReason = in.staleReason.empty() ? std::string("basedOn differs from the current sidecar") : in.staleReason;
                if (!d.stale) { d.staleReason = p.name + ": " + p.staleReason; }
                d.stale = true;
            }
            d.parts.push_back(p);

            if (in.path.empty()) { continue; }
            std::vector<OverrideRow> rows = BuildOverrideRows(in);
            d.overrides.insert(d.overrides.end(), rows.begin(), rows.end());
        }
        return d;
    }

    DescriptionInput InputFromCheckedBundle(const std::string& bundleId, const CheckBundleResult& checked)
    {
        DescriptionInput in;
        in.bundleId = bundleId;
        if (checked.spec.terrain.isPreset) { in.terrainSource = "preset:" + checked.spec.terrain.preset; }
        else if (!checked.spec.terrain.baked.empty()) { in.terrainSource = "baked:" + checked.spec.terrain.baked; }

        auto add = [&in](const char* name, const std::string& path, bool has, bool dropped, const Json::Value& pack)
        {
            PartInput p;
            p.name = name;
            p.path = path;
            p.applied = has && !dropped;
            p.dropped = dropped;
            p.pack = pack;
            in.parts.push_back(p);
        };
        add("weather", checked.spec.weather, checked.hasWeather, false, checked.weatherJson);
        add("ecology", checked.spec.ecology, checked.hasEcology, false, checked.ecologyJson);
        add("hydro", checked.spec.hydro, checked.hasHydro, false, checked.hydroJson);
        add("startState", checked.spec.startState, checked.hasStartState, checked.startStateDropped, checked.startStateJson);
        return in;
    }

    size_t DescriptionPageCount(const BundleDescription& description)
    {
        const size_t rows = description.overrides.size();
        const size_t pages = (rows + kDescribeRowsPerPage - 1) / kDescribeRowsPerPage;
        return pages == 0 ? 1 : pages;
    }

    bool DescriptionPageToJson(const BundleDescription& description, size_t page, Json::Value& out)
    {
        out = Json::Value(Json::objectValue);
        const size_t pageCount = DescriptionPageCount(description);
        if (page >= pageCount) { out = Json::Value(Json::nullValue); return false; }

        out["page"] = static_cast<Json::UInt64>(page);
        out["pageCount"] = static_cast<Json::UInt64>(pageCount);
        out["rowsPerPage"] = static_cast<Json::UInt64>(kDescribeRowsPerPage);
        out["totalRows"] = static_cast<Json::UInt64>(description.overrides.size());

        if (page == 0)
        {
            out["bundle"] = description.bundleId;
            out["terrain"] = description.terrainSource;
            out["stale"] = description.stale;
            out["staleReason"] = description.staleReason;
            Json::Value parts(Json::arrayValue);
            for (const PartDescription& p : description.parts)
            {
                Json::Value j(Json::objectValue);
                j["name"] = p.name;
                j["path"] = p.path;
                j["state"] = PartStateName(p.state);
                j["stale"] = p.stale;
                j["staleReason"] = p.staleReason;
                parts.append(j);
            }
            out["parts"] = parts;
        }

        Json::Value rows(Json::arrayValue);
        const size_t first = page * kDescribeRowsPerPage;
        for (size_t i = first; i < description.overrides.size() && i < first + kDescribeRowsPerPage; ++i)
        {
            const OverrideRow& r = description.overrides[i];
            Json::Value j(Json::objectValue);
            j["part"] = r.part;
            j["key"] = r.key;
            j["default"] = r.defaultValue;
            j["override"] = r.overrideValue;
            j["clamped"] = r.clamped;
            j["dropped"] = r.dropped;
            j["stale"] = r.stale;
            rows.append(j);
        }
        out["rows"] = rows;
        return true;
    }
}
