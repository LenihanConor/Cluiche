#include <DraoiHexWorldSimRunner/BaselineStore.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <string>
#include <vector>

namespace Draoi::HexWorld::SimRunner
{
    using Dia::Core::StringCRC;
    using Dia::Core::Containers::String128;
    using Dia::Core::Containers::String256;

    namespace
    {
        constexpr double kRelativeTolerance = 0.10;
        constexpr double kAbsoluteTolerance = 0.01;
        constexpr double kSmallEntry = 0.1;
        constexpr double kBoundarySlack = 1e-9;   // relative; keeps "exactly 10%" inclusive despite float rounding

        bool Fail(BaselineError& err, const char* fmt, const char* a = "", const char* b = "")
        {
            err.message = String256(fmt, a, b);
            return false;
        }

        bool NameFits(const std::string& s)
        {
            return !s.empty() && s.size() < String128::Capacity();
        }
    }

    int BaselineStore::Find(StringCRC world, StringCRC check) const
    {
        for (unsigned int i = 0; i < mEntries.Size(); ++i)
        {
            if (mEntries[i].world == world && mEntries[i].check == check)
            {
                return static_cast<int>(i);
            }
        }
        return -1;
    }

    void BaselineStore::AddEntry(Dia::Core::Containers::DynamicArray<Entry>& list, const Entry& e)
    {
        if (list.Size() == list.Capacity())
        {
            list.Reserve(list.Capacity() < 8 ? 8 : list.Capacity() * 2);
        }
        list.Add(e);
    }

    void BaselineStore::ReplaceAll(Dia::Core::Containers::DynamicArray<Entry>& dst, const Dia::Core::Containers::DynamicArray<Entry>& src)
    {
        dst.RemoveAll();
        if (dst.Capacity() < src.Size())
        {
            dst.Reserve(src.Size());
        }
        for (unsigned int i = 0; i < src.Size(); ++i)
        {
            dst.Add(src[i]);
        }
    }

    bool BaselineStore::Load(const Json::Value& root, BaselineError& err)
    {
        if (!root.isObject())
        {
            return Fail(err, "baseline: root is not an object%s%s");
        }
        for (const std::string& k : root.getMemberNames())
        {
            if (k != "format" && k != "version" && k != "worlds")
            {
                return Fail(err, "baseline: unknown key '%s'%s", k.c_str());
            }
        }
        if (!root.isMember("format") || !root["format"].isString() || root["format"].asString() != kFormat)
        {
            return Fail(err, "baseline: wrong or missing format (expected draoi.simrunner_baseline)%s%s");
        }
        if (!root.isMember("version") || !root["version"].isIntegral() || root["version"].asInt() != kVersion)
        {
            return Fail(err, "baseline: wrong or missing version (expected 1)%s%s");
        }
        if (!root.isMember("worlds") || !root["worlds"].isObject())
        {
            return Fail(err, "baseline: 'worlds' missing or not an object%s%s");
        }

        Dia::Core::Containers::DynamicArray<Entry> loaded;
        const Json::Value& worlds = root["worlds"];
        for (const std::string& wn : worlds.getMemberNames())
        {
            if (!NameFits(wn))
            {
                return Fail(err, "baseline: invalid world name '%s'%s", wn.c_str());
            }
            const Json::Value& checks = worlds[wn];
            if (!checks.isObject())
            {
                return Fail(err, "baseline: world '%s' is not an object%s", wn.c_str());
            }
            for (const std::string& cn : checks.getMemberNames())
            {
                if (!NameFits(cn))
                {
                    return Fail(err, "baseline: invalid check name '%s'%s", cn.c_str());
                }
                const Json::Value& node = checks[cn];
                if (!node.isObject())
                {
                    return Fail(err, "baseline: entry '%s' is not an object%s", cn.c_str());
                }
                for (const std::string& k : node.getMemberNames())
                {
                    if (k != "value" && k != "thresholdsOnly")
                    {
                        return Fail(err, "baseline: entry '%s' has unknown key '%s'", cn.c_str(), k.c_str());
                    }
                }
                if (!node.isMember("value") || !node["value"].isNumeric())
                {
                    return Fail(err, "baseline: entry '%s' has no numeric value%s", cn.c_str());
                }
                const double v = node["value"].asDouble();
                if (!std::isfinite(v))
                {
                    return Fail(err, "baseline: entry '%s' has a non-finite value%s", cn.c_str());
                }
                bool thresholdsOnly = false;
                if (node.isMember("thresholdsOnly"))
                {
                    if (!node["thresholdsOnly"].isBool())
                    {
                        return Fail(err, "baseline: entry '%s' thresholdsOnly is not a bool%s", cn.c_str());
                    }
                    thresholdsOnly = node["thresholdsOnly"].asBool();
                }

                Entry e;
                e.worldName.SetText(wn.c_str());
                e.checkName.SetText(cn.c_str());
                e.world = StringCRC(wn.c_str());
                e.check = StringCRC(cn.c_str());
                e.value = v;
                e.thresholdsOnly = thresholdsOnly;
                for (unsigned int i = 0; i < loaded.Size(); ++i)
                {
                    if (loaded[i].world == e.world && loaded[i].check == e.check)
                    {
                        return Fail(err, "baseline: duplicate or colliding entry '%s'%s", cn.c_str());
                    }
                }
                AddEntry(loaded, e);
            }
        }
        ReplaceAll(mEntries, loaded);
        return true;
    }

    bool BaselineStore::Lookup(StringCRC world, StringCRC check, double& out) const
    {
        const int i = Find(world, check);
        if (i < 0)
        {
            return false;
        }
        out = mEntries[static_cast<unsigned int>(i)].value;
        return true;
    }

    BaselineStore::CompareResult BaselineStore::Compare(const CheckResult& c, StringCRC world) const
    {
        CompareResult r;
        r.state = c.state;
        if (c.kind != CheckKind::Default)
        {
            return r;
        }
        double base = 0.0;
        if (!Lookup(world, c.id, base))
        {
            r.state = (c.state == CheckState::Pass) ? CheckState::Pass : CheckState::MagnitudeMiss;
            return r;
        }
        r.recorded = true;
        if (!std::isfinite(c.measured))
        {
            r.state = CheckState::MagnitudeMiss;
            return r;
        }
        const double mag = std::fabs(base);
        const double tol = (mag < kSmallEntry) ? kAbsoluteTolerance : kRelativeTolerance * mag;
        r.state = (std::fabs(c.measured - base) <= tol * (1.0 + kBoundarySlack)) ? CheckState::Pass : CheckState::MagnitudeMiss;
        return r;
    }

    bool BaselineStore::Record(StringCRC world, const char* worldName, const Dia::Core::Containers::DynamicArray<CheckResult>& results,
                               const NameLookup& names, bool force, BaselineError& err)
    {
        if (!worldName || !*worldName || std::strlen(worldName) >= String128::Capacity())
        {
            return Fail(err, "baseline record: invalid world name%s%s");
        }

        // Stage new entries first so a failure records nothing.
        Dia::Core::Containers::DynamicArray<Entry> staged;
        for (unsigned int i = 0; i < results.Size(); ++i)
        {
            const CheckResult& r = results[i];
            if (r.kind != CheckKind::Default || !std::isfinite(r.measured) ||
                (r.state != CheckState::Pass && r.state != CheckState::MagnitudeMiss))
            {
                continue;
            }
            if (!force && Find(world, r.id) >= 0)
            {
                continue;
            }
            bool dup = false;
            for (unsigned int j = 0; j < staged.Size(); ++j)
            {
                dup = dup || staged[j].check == r.id;
            }
            if (dup)
            {
                continue;
            }
            Entry e;
            e.world = world;
            e.check = r.id;
            e.worldName.SetText(worldName);
            e.value = r.measured;
            if (!names.nameOf || !names.nameOf(names.context, r.id, e.checkName) || e.checkName.Length() == 0)
            {
                char hex[16];
                std::snprintf(hex, sizeof hex, "%08x", r.id.Value());
                return Fail(err, "baseline record: no name known for check id 0x%s%s", hex);
            }
            AddEntry(staged, e);
        }

        if (force)
        {
            Dia::Core::Containers::DynamicArray<Entry> kept;
            for (unsigned int i = 0; i < mEntries.Size(); ++i)
            {
                if (!(mEntries[i].world == world))
                {
                    AddEntry(kept, mEntries[i]);
                }
            }
            ReplaceAll(mEntries, kept);
        }
        for (unsigned int i = 0; i < staged.Size(); ++i)
        {
            AddEntry(mEntries, staged[i]);
        }
        return true;
    }

    bool BaselineStore::Serialize(Json::Value& out) const
    {
        out = Json::Value(Json::objectValue);
        out["format"] = kFormat;
        out["version"] = kVersion;
        Json::Value& worlds = out["worlds"];
        worlds = Json::Value(Json::objectValue);   // Json objects are key-sorted, so output is insertion-order independent
        for (unsigned int i = 0; i < mEntries.Size(); ++i)
        {
            const Entry& e = mEntries[i];
            Json::Value node(Json::objectValue);
            node["value"] = e.value;
            if (e.thresholdsOnly)
            {
                node["thresholdsOnly"] = true;
            }
            worlds[e.worldName.AsCStr()][e.checkName.AsCStr()] = node;
        }
        return true;
    }
}
