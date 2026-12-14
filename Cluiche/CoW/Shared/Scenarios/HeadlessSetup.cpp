#include "HeadlessSetup.h"

#include <DraoiHexWorldSimRunner/Adapters/Weather/WeatherSetup.h>

namespace CoW {
namespace Scenarios {

namespace SRW = Draoi::HexWorld::SimRunner::Weather;

namespace
{
    bool RequireString(const Json::Value& args, const char* key, std::string& out, std::string& error)
    {
        if (!args.isMember(key) || !args[key].isString() || args[key].asString().empty())
        {
            error = std::string(key) + ": missing";
            return false;
        }
        out = args[key].asString();
        return true;
    }

    bool RequireNumber(const Json::Value& args, const char* key, double& out, std::string& error)
    {
        if (!args.isMember(key)) { error = std::string(key) + ": missing"; return false; }
        const Json::Value& v = args[key];
        if (v.isNumeric()) { out = v.asDouble(); return true; }
        if (v.isString())
        {
            char* end = nullptr;
            const std::string text = v.asString();
            const double parsed = std::strtod(text.c_str(), &end);
            if (!text.empty() && end != nullptr && *end == '\0') { out = parsed; return true; }
        }
        error = std::string(key) + ": not a number";
        return false;
    }
}

bool MapSetupLine(const std::string& text, const ICommandCatalogue* catalogue,
                  Draoi::HexWorld::SimRunner::SetupCommand& out, std::string& error)
{
    CommandLine line;
    ParseError parseError;
    if (!ParseCommandLine(text.c_str(), line, parseError))
    {
        error = "parse error at offset " + std::to_string(parseError.offset) + ": " + parseError.message;
        return false;
    }

    const CommandSpec* spec = catalogue != nullptr ? catalogue->Find(line.name) : nullptr;
    if (spec != nullptr)
    {
        const std::vector<ArgProblem> bind = BindPositional(line, *spec);
        if (!bind.empty()) { error = bind[0].argument + ": " + bind[0].message; return false; }
        const std::vector<ArgProblem> problems = CheckArguments(line, *spec);
        if (!problems.empty()) { error = problems[0].argument + ": " + problems[0].message; return false; }
    }
    Json::Value args(Json::objectValue);
    if (!ToJsonArgs(line, spec, args, error)) { return false; }

    if (line.name == "cow.weather.load_preset")
    {
        std::string name;
        if (!RequireString(args, "name", name, error)) { return false; }
        out = SRW::MakeApplyPreset(name.c_str());
        return true;
    }
    if (line.name == "cow.weather.params")
    {
        const std::string action = args.get("action", "").asString();
        if (action != "set") { error = "cow.weather.params action=" + action + " has no typed headless step"; return false; }
        std::string key;
        double value = 0.0;
        if (!RequireString(args, "key", key, error) || !RequireNumber(args, "value", value, error)) { return false; }
        out = SRW::MakeSetParameter(key.c_str(), value);
        return true;
    }
    if (line.name == "cow.weather.force")
    {
        const std::string action = args.get("action", "").asString();
        if (action != "storm") { error = "cow.weather.force action=" + action + " has no typed headless step"; return false; }
        double cell = 0.0;
        double intensity = 1.0;
        double weeks = 1.0;
        if (!RequireNumber(args, "cell", cell, error)) { return false; }
        if (args.isMember("intensity") && !RequireNumber(args, "intensity", intensity, error)) { return false; }
        if (args.isMember("weeks") && !RequireNumber(args, "weeks", weeks, error)) { return false; }
        out = SRW::MakeStormForcing(static_cast<uint32_t>(cell), intensity, static_cast<int32_t>(weeks));
        return true;
    }
    if (line.name == "cow.weather.influence")
    {
        const std::string action = args.get("action", "").asString();
        if (action != "add") { error = "cow.weather.influence action=" + action + " has no typed headless step"; return false; }
        std::string kind;
        double strength = 0.0, weeks = 0.0, centre = 0.0, radius = 0.0;
        if (!RequireString(args, "kind", kind, error)) { return false; }
        if (kind != "storm") { error = "cow.weather.influence kind=" + kind + " has no typed headless step (only storm)"; return false; }
        if (!RequireNumber(args, "strength", strength, error) || !RequireNumber(args, "weeks", weeks, error)
            || !RequireNumber(args, "centre", centre, error) || !RequireNumber(args, "radius", radius, error))
        {
            return false;
        }
        if (weeks != 1.0) { error = "weeks: the headless storm influence is a one-week impulse"; return false; }
        out = SRW::MakeStormInfluence(static_cast<uint32_t>(centre), strength, static_cast<uint32_t>(radius));
        return true;
    }
    error = line.name + " has no typed headless step";
    return false;
}

} // namespace Scenarios
} // namespace CoW
