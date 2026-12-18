#include <DraoiHexWorldSimRunner/EdgeCaseTable.h>

#include <cstring>
#include <string>

namespace Draoi::HexWorld::SimRunner
{
    using Dia::Core::Containers::DynamicArray;
    using Dia::Core::Containers::String256;
    using Dia::Core::Containers::String64;

    namespace
    {
        bool Fail(EdgeCaseError& err, const char* fmt, const char* a = "", const char* b = "")
        {
            err.message = String256(fmt, a, b);
            return false;
        }

        bool Fits(const std::string& s, unsigned int capacity)
        {
            return !s.empty() && s.size() < capacity;
        }

        bool InList(const NameList& list, const char* name)
        {
            for (unsigned int i = 0; i < list.count; ++i)
            {
                if (std::strcmp(list.names[i], name) == 0)
                {
                    return true;
                }
            }
            return false;
        }

        template <class T>
        void Append(DynamicArray<T>& list, const T& value)
        {
            if (list.Size() == list.Capacity())
            {
                list.Reserve(list.Capacity() < 8 ? 8 : list.Capacity() * 2);
            }
            list.Add(value);
        }

        template <class T>
        void Replace(DynamicArray<T>& dst, const DynamicArray<T>& src)   // DynamicArray::Swap is unsafe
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

        bool ParseEntry(const Json::Value& node, unsigned int index, EdgeCaseEntry& out, EdgeCaseError& err)
        {
            const std::string where = "cases[" + std::to_string(index) + "]";
            if (!node.isObject())
            {
                return Fail(err, "edge cases: %s is not an object%s", where.c_str());
            }
            for (const std::string& k : node.getMemberNames())
            {
                if (k != "id" && k != "status" && k != "runs" && k != "reason")
                {
                    return Fail(err, "edge cases: %s has unknown key '%s'", where.c_str(), k.c_str());
                }
            }
            if (!node.isMember("id") || !node["id"].isString() || !Fits(node["id"].asString(), String64::Capacity()))
            {
                return Fail(err, "edge cases: %s has a missing or invalid id%s", where.c_str());
            }
            const std::string id = node["id"].asString();
            if (!node.isMember("status") || !node["status"].isString())
            {
                return Fail(err, "edge cases: '%s' has no status%s", id.c_str());
            }
            const std::string status = node["status"].asString();
            if (status != "covered" && status != "untested")
            {
                return Fail(err, "edge cases: '%s' has unknown status '%s'", id.c_str(), status.c_str());
            }
            out.id.SetText(id.c_str());
            out.covered = (status == "covered");
            if (node.isMember("runs"))
            {
                if (!node["runs"].isArray())
                {
                    return Fail(err, "edge cases: '%s' runs is not an array%s", id.c_str());
                }
                for (const Json::Value& r : node["runs"])
                {
                    if (!r.isString() || !Fits(r.asString(), String64::Capacity()))
                    {
                        return Fail(err, "edge cases: '%s' has an invalid run id%s", id.c_str());
                    }
                    if (out.runs.IsFull())
                    {
                        return Fail(err, "edge cases: '%s' names more than 8 runs%s", id.c_str());
                    }
                    out.runs.Add(String64(r.asString().c_str()));
                }
            }
            if (node.isMember("reason"))
            {
                if (!node["reason"].isString() || node["reason"].asString().size() >= String256::Capacity())
                {
                    return Fail(err, "edge cases: '%s' reason is not a valid string%s", id.c_str());
                }
                out.reason.SetText(node["reason"].asString().c_str());
            }
            return true;
        }
    }

    bool EdgeCaseTable::Parse(const Json::Value& root, EdgeCaseError& err)
    {
        if (!root.isObject())
        {
            return Fail(err, "edge cases: root is not an object%s%s");
        }
        for (const std::string& k : root.getMemberNames())
        {
            if (k != "format" && k != "version" && k != "sim" && k != "cases")
            {
                return Fail(err, "edge cases: unknown key '%s'%s", k.c_str());
            }
        }
        if (!root.isMember("format") || !root["format"].isString() || root["format"].asString() != kFormat)
        {
            return Fail(err, "edge cases: wrong or missing format (expected draoi.simrunner_edge_cases)%s%s");
        }
        if (!root.isMember("version") || !root["version"].isIntegral() || root["version"].asInt() != kVersion)
        {
            return Fail(err, "edge cases: wrong or missing version (expected 1)%s%s");
        }
        if (!root.isMember("sim") || !root["sim"].isString() || !Fits(root["sim"].asString(), String64::Capacity()))
        {
            return Fail(err, "edge cases: 'sim' missing or invalid%s%s");
        }
        if (!root.isMember("cases") || !root["cases"].isArray())
        {
            return Fail(err, "edge cases: 'cases' missing or not an array%s%s");
        }

        DynamicArray<EdgeCaseEntry> parsed;
        unsigned int index = 0;
        for (const Json::Value& node : root["cases"])
        {
            EdgeCaseEntry e;
            if (!ParseEntry(node, index++, e, err))
            {
                return false;
            }
            Append(parsed, e);
        }
        sim.SetText(root["sim"].asString().c_str());
        Replace(cases, parsed);
        return true;
    }

    bool EdgeCaseTable::Validate(const NameList& expectedIds, const NameList& knownRunIds, EdgeCaseError& err) const
    {
        for (unsigned int i = 0; i < cases.Size(); ++i)
        {
            const EdgeCaseEntry& e = cases[i];
            const char* id = e.id.AsCStr();
            for (unsigned int j = 0; j < i; ++j)
            {
                if (std::strcmp(cases[j].id.AsCStr(), id) == 0)
                {
                    return Fail(err, "edge cases: duplicate id '%s'%s", id);
                }
            }
            if (!InList(expectedIds, id))
            {
                return Fail(err, "edge cases: extra id '%s' is not an expected edge case%s", id);
            }
            if (e.covered)
            {
                if (e.runs.Size() == 0)
                {
                    return Fail(err, "edge cases: '%s' is covered but names no runs%s", id);
                }
                for (unsigned int r = 0; r < e.runs.Size(); ++r)
                {
                    if (!InList(knownRunIds, e.runs[r].AsCStr()))
                    {
                        return Fail(err, "edge cases: '%s' names unknown run '%s'", id, e.runs[r].AsCStr());
                    }
                }
            }
            else if (e.reason.Length() == 0)
            {
                return Fail(err, "edge cases: '%s' is untested with no reason%s", id);
            }
        }
        for (unsigned int k = 0; k < expectedIds.count; ++k)
        {
            bool found = false;
            for (unsigned int i = 0; i < cases.Size() && !found; ++i)
            {
                found = std::strcmp(cases[i].id.AsCStr(), expectedIds.names[k]) == 0;
            }
            if (!found)
            {
                return Fail(err, "edge cases: expected id '%s' is missing%s", expectedIds.names[k]);
            }
        }
        return true;
    }

    void EdgeCaseTable::ToJson(Json::Value& out) const
    {
        Json::Value root(Json::objectValue);
        root["format"] = kFormat;
        root["version"] = kVersion;
        root["sim"] = sim.AsCStr();
        Json::Value list(Json::arrayValue);
        for (unsigned int i = 0; i < cases.Size(); ++i)
        {
            const EdgeCaseEntry& e = cases[i];
            Json::Value c(Json::objectValue);
            c["id"] = e.id.AsCStr();
            c["status"] = e.covered ? "covered" : "untested";
            if (e.runs.Size() > 0)
            {
                Json::Value runs(Json::arrayValue);
                for (unsigned int r = 0; r < e.runs.Size(); ++r)
                {
                    runs.append(e.runs[r].AsCStr());
                }
                c["runs"] = runs;
            }
            if (e.reason.Length() > 0)
            {
                c["reason"] = e.reason.AsCStr();
            }
            list.append(c);
        }
        root["cases"] = list;
        out = root;
    }
}
