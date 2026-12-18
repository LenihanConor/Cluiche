#include "ScenarioValidator.h"

#include <algorithm>
#include <set>

namespace CoW {
namespace Scenarios {

namespace {

class Collector
{
public:
    explicit Collector(Findings& out) : mOut(out) {}
    void Add(Severity severity, const char* rule, const std::string& path, const std::string& message, uint32_t line = 0)
    {
        Finding f;
        f.severity = severity;
        f.rule = rule;
        f.jsonPath = path;
        f.line = line;
        f.message = message;
        mOut.push_back(f);
    }
    void Error(const char* rule, const std::string& path, const std::string& message, uint32_t line = 0)
    {
        Add(Severity::Error, rule, path, message, line);
    }
    void Warning(const char* rule, const std::string& path, const std::string& message, uint32_t line = 0)
    {
        Add(Severity::Warning, rule, path, message, line);
    }

private:
    Findings& mOut;
};

std::string Index(const char* base, size_t i) { return std::string(base) + "[" + std::to_string(i) + "]"; }

bool OneOf(const std::string& key, std::initializer_list<const char*> allowed)
{
    for (const char* a : allowed) { if (key == a) { return true; } }
    return false;
}

void CheckUnknownKeys(const Json::Value& obj, const std::string& path, std::initializer_list<const char*> allowed, Collector& c)
{
    for (const std::string& key : obj.getMemberNames())
    {
        if (!OneOf(key, allowed))
        {
            c.Error("unknown_key", path.empty() ? key : path + "." + key, "unknown key '" + key + "'");
        }
    }
}

} // namespace

bool HasErrors(const Findings& findings)
{
    for (const Finding& f : findings) { if (f.severity == Severity::Error) { return true; } }
    return false;
}

Findings Validate(const Json::Value& scenario, const ValidateContext& ctx)
{
    Findings findings;
    Collector c(findings);

    // Envelope, id.
    if (!scenario.isObject())
    {
        c.Error("envelope", "", "the file must hold a JSON object");
        return findings;
    }
    if (!scenario["format"].isString() || scenario["format"].asString() != "cow.scenario")
    {
        c.Error("envelope", "format", "format must be \"cow.scenario\"");
    }
    if (!scenario["version"].isInt() || scenario["version"].asInt() != 1)
    {
        c.Error("envelope", "version", "version must be 1");
    }
    CheckUnknownKeys(scenario, "", { "format", "version", "id", "world", "mode", "setup", "watch", "checks", "walkthrough" }, c);

    std::string id;
    if (!scenario["id"].isString() || scenario["id"].asString().empty())
    {
        c.Error("id_missing", "id", "id is required");
    }
    else
    {
        id = scenario["id"].asString();
        if (id != ctx.fileStem)
        {
            c.Error("id_filename", "id", "id '" + id + "' must equal the file name '" + ctx.fileStem + "'");
        }
        if (std::find(ctx.siblingIds.begin(), ctx.siblingIds.end(), id) != ctx.siblingIds.end())
        {
            c.Error("id_duplicate", "id", "id '" + id + "' is already used by another file in the folder");
        }
    }

    // Degradation: one Warning per missing source, the dependent rules are skipped.
    if (ctx.catalogue == nullptr) { c.Warning("catalogue_missing", "", "no command catalogue: the setup rules were skipped"); }
    if (ctx.vocabulary == nullptr) { c.Warning("vocabulary_missing", "", "no vocabulary: the check, overlay and mode rules were skipped"); }
    if (ctx.worlds == nullptr) { c.Warning("worlds_missing", "", "no world list: the world rule was skipped"); }

    // Mode.
    if (scenario.isMember("mode"))
    {
        if (!scenario["mode"].isString()) { c.Error("mode_type", "mode", "mode must be a string"); }
        else if (ctx.vocabulary != nullptr && !ctx.vocabulary->HasMode(scenario["mode"].asString()))
        {
            c.Error("mode_unknown", "mode", "mode '" + scenario["mode"].asString() + "' is not in the vocabulary");
        }
    }

    // World.
    if (!scenario["world"].isString() || scenario["world"].asString().empty())
    {
        c.Error("world_missing", "world", "world is required");
    }
    else if (ctx.worlds != nullptr && !ctx.worlds->HasWorld(scenario["world"].asString()))
    {
        c.Warning("world_not_found", "world", "world '" + scenario["world"].asString() + "' was not found");
    }

    // Setup.
    const Json::Value& setup = scenario["setup"];
    if (scenario.isMember("setup") && !setup.isArray())
    {
        c.Error("setup_type", "setup", "setup must be an array of command lines");
    }
    else if (setup.isArray())
    {
        for (Json::ArrayIndex i = 0; i < setup.size(); ++i)
        {
            const std::string path = Index("setup", i);
            const uint32_t entry = static_cast<uint32_t>(i) + 1;
            if (!setup[i].isString()) { c.Error("setup_type", path, "a setup entry must be a string", entry); continue; }
            CommandLine line;
            ParseError parseError;
            if (!ParseCommandLine(setup[i].asString().c_str(), line, parseError))
            {
                c.Error("setup_parse", path, parseError.message + " (offset " + std::to_string(parseError.offset) + ")", entry);
                continue;
            }
            if (ctx.catalogue == nullptr) { continue; }
            const CommandSpec* spec = ctx.catalogue->Find(line.name);
            if (spec == nullptr)
            {
                c.Error("setup_unknown_command", path, "unknown command '" + line.name + "'", entry);
                continue;
            }
            if (!spec->inStageExport)
            {
                c.Warning("setup_command_not_in_stage", path, "'" + line.name + "' is not in this stage's command export", entry);
            }
            std::vector<ArgProblem> problems = BindPositional(line, *spec);
            const std::vector<ArgProblem> rest = CheckArguments(line, *spec);
            problems.insert(problems.end(), rest.begin(), rest.end());
            for (const ArgProblem& p : problems)
            {
                const std::string rule = (p.rule == "unknown_argument") ? "setup_unknown_argument"
                                       : (p.rule == "missing_required") ? "setup_missing_required"
                                       : (p.rule == "wrong_type") ? "setup_wrong_type"
                                       : (p.rule == "out_of_range") ? "setup_out_of_range"
                                       : (p.rule == "not_in_enum") ? "setup_not_in_enum"
                                       : "setup_too_many_positional";
                findings.push_back({ Severity::Error, rule, path, entry, p.message });
            }
        }
    }

    // Watch.
    if (!scenario["watch"].isString() || scenario["watch"].asString().empty())
    {
        c.Warning("watch_empty", "watch", "watch text is empty");
    }

    // Checks.
    std::set<std::string> ownChecks;
    const Json::Value& checks = scenario["checks"];
    if (scenario.isMember("checks") && !checks.isArray())
    {
        c.Error("checks_type", "checks", "checks must be an array of check ids");
    }
    else if (!checks.isArray() || checks.empty())
    {
        c.Warning("checks_none", "checks", "the scenario lists no checks");
    }
    else
    {
        for (Json::ArrayIndex i = 0; i < checks.size(); ++i)
        {
            const std::string path = Index("checks", i);
            if (!checks[i].isString()) { c.Error("checks_type", path, "a check id must be a string"); continue; }
            const std::string check = checks[i].asString();
            if (!ownChecks.insert(check).second)
            {
                c.Warning("check_duplicate", path, "check '" + check + "' is listed more than once");
                continue;
            }
            if (ctx.vocabulary != nullptr && !ctx.vocabulary->HasCheck(check))
            {
                c.Error("check_unknown", path, "check '" + check + "' is not in the vocabulary");
            }
        }
    }

    // Walkthrough.
    const Json::Value& walk = scenario["walkthrough"];
    if (scenario.isMember("walkthrough") && !walk.isArray())
    {
        c.Error("walkthrough_type", "walkthrough", "walkthrough must be an array of steps");
    }
    else if (walk.isArray())
    {
        for (Json::ArrayIndex i = 0; i < walk.size(); ++i)
        {
            const std::string path = Index("walkthrough", i);
            const Json::Value& step = walk[i];
            if (!step.isObject()) { c.Error("walkthrough_type", path, "a walkthrough step must be an object"); continue; }
            CheckUnknownKeys(step, path, { "overlays", "text", "check" }, c);
            if (!step["text"].isString() || step["text"].asString().empty())
            {
                c.Error("walkthrough_text", path + ".text", "a walkthrough step needs text");
            }
            const Json::Value& overlays = step["overlays"];
            if (!overlays.isArray())
            {
                c.Error("walkthrough_type", path + ".overlays", "overlays must be an array of ids");
            }
            else
            {
                for (Json::ArrayIndex k = 0; k < overlays.size(); ++k)
                {
                    const std::string opath = path + "." + Index("overlays", k);
                    if (!overlays[k].isString()) { c.Error("walkthrough_type", opath, "an overlay id must be a string"); continue; }
                    if (ctx.vocabulary != nullptr && !ctx.vocabulary->HasOverlay(overlays[k].asString()))
                    {
                        c.Error("overlay_unknown", opath, "overlay '" + overlays[k].asString() + "' is not in the vocabulary");
                    }
                }
            }
            if (step.isMember("check"))
            {
                if (!step["check"].isString() || ownChecks.find(step["check"].asString()) == ownChecks.end())
                {
                    c.Error("walkthrough_check", path + ".check", "a step check must be one of the scenario's own checks");
                }
            }
        }
    }
    return findings;
}

} // namespace Scenarios
} // namespace CoW
