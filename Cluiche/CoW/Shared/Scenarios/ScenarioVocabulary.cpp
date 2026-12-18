#include "ScenarioVocabulary.h"

#include <fstream>
#include <memory>

namespace CoW {
namespace Scenarios {

bool ScenarioVocabulary::LoadFromJson(const Json::Value& root, std::string& error)
{
    mChecks.clear();
    mModes.clear();
    mTargets.clear();
    auto fail = [this, &error](const std::string& message)
    {
        mChecks.clear(); mModes.clear(); mTargets.clear();
        error = message;
        return false;
    };

    if (!root.isObject()) { return fail("vocabulary must be a JSON object"); }
    if (!root["format"].isString() || root["format"].asString() != "cow.scenario_vocabulary") { return fail("format must be \"cow.scenario_vocabulary\""); }
    if (!root["version"].isInt() || root["version"].asInt() != 1) { return fail("version must be 1"); }

    if (!root["checks"].isArray()) { return fail("checks must be an array"); }
    for (const Json::Value& c : root["checks"])
    {
        if (!c.isString()) { return fail("a check id must be a string"); }
        if (!mChecks.insert(c.asString()).second) { return fail("duplicate check id '" + c.asString() + "'"); }
    }

    if (!root["modes"].isArray()) { return fail("modes must be an array"); }
    for (const Json::Value& m : root["modes"])
    {
        if (!m.isString()) { return fail("a mode must be a string"); }
        mModes.insert(m.asString());
    }

    if (!root["overlays"].isArray()) { return fail("overlays must be an array"); }
    for (const Json::Value& o : root["overlays"])
    {
        if (!o.isObject() || !o["id"].isString() || !o["kind"].isString() || !o["target"].isString())
        {
            return fail("an overlay entry needs string id, kind and target");
        }
        ViewTarget t;
        const std::string kind = o["kind"].asString();
        if (kind == "layer") { t.kind = ViewTargetKind::Layer; }
        else if (kind == "overlay") { t.kind = ViewTargetKind::Overlay; }
        else { return fail("overlay '" + o["id"].asString() + "': kind must be \"layer\" or \"overlay\""); }
        t.viewId = o["target"].asString();
        if (!mTargets.insert({ o["id"].asString(), t }).second) { return fail("duplicate overlay id '" + o["id"].asString() + "'"); }
    }
    return true;
}

bool ScenarioVocabulary::LoadFromFile(const char* path, std::string& error)
{
    std::ifstream in(path, std::ios::binary);
    if (!in.good()) { error = std::string("cannot read ") + path; return false; }
    Json::CharReaderBuilder builder;
    Json::Value doc;
    std::string errors;
    if (!Json::parseFromStream(builder, in, &doc, &errors)) { error = std::string(path) + ": " + errors; return false; }
    return LoadFromJson(doc, error);
}

bool ScenarioVocabulary::Resolve(const std::string& id, ViewTarget& out) const
{
    auto it = mTargets.find(id);
    if (it == mTargets.end()) { return false; }
    out = it->second;
    return true;
}

std::vector<std::string> ScenarioVocabulary::OverlayViewIds() const
{
    std::set<std::string> ids;
    for (const auto& kv : mTargets)
    {
        if (kv.second.kind == ViewTargetKind::Overlay) { ids.insert(kv.second.viewId); }
    }
    return std::vector<std::string>(ids.begin(), ids.end());
}

} // namespace Scenarios
} // namespace CoW
