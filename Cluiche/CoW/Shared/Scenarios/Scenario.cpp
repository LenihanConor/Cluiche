#include "Scenario.h"

namespace CoW {
namespace Scenarios {

namespace {

std::string Str(const Json::Value& v) { return v.isString() ? v.asString() : std::string(); }

void Strings(const Json::Value& v, std::vector<std::string>& out)
{
    if (!v.isArray()) { return; }
    for (const Json::Value& e : v)
    {
        if (e.isString()) { out.push_back(e.asString()); }
    }
}

} // namespace

void ParseScenario(const Json::Value& root, Scenario& out)
{
    out = Scenario();
    if (!root.isObject()) { return; }
    out.id = Str(root["id"]);
    out.world = Str(root["world"]);
    out.mode = Str(root["mode"]);
    out.watch = Str(root["watch"]);
    Strings(root["setup"], out.setup);
    Strings(root["checks"], out.checks);
    const Json::Value& walk = root["walkthrough"];
    if (walk.isArray())
    {
        for (const Json::Value& s : walk)
        {
            WalkStep step;
            Strings(s["overlays"], step.overlays);
            step.text = Str(s["text"]);
            step.check = Str(s["check"]);
            out.walkthrough.push_back(step);
        }
    }
}

} // namespace Scenarios
} // namespace CoW
