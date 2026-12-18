#pragma once
// The scenario view of the sim-hosted command catalogue: per command, each argument's name, type, range, enum values and
// whether it is required. Positional arguments bind to the declared order; typed values become the JSON object the
// sim-hosted command takes. Pure; jsoncpp appears only in ToJsonArgs (the edge).
// Spec: docs/specs/applications/cow/systems/weathertestbed/scenarios-and-walkthrough.md (Command lines, ScenarioValidator).
#include "CommandLine.h"

#include <DiaAPI/CommandRegistry/ValueParam.h>
#include <DiaCore/Json/external/json/json.h>

#include <string>
#include <vector>

namespace CoW {
namespace Scenarios {

enum class ArgType { String, Int, Float, Bool, Enum };

struct ArgSpec
{
    std::string              name;
    ArgType                  type = ArgType::String;
    bool                     required = false;
    bool                     hasRange = false;
    double                   min = 0.0;
    double                   max = 0.0;
    std::vector<std::string> enumValues;
};

struct CommandSpec
{
    std::string          name;
    std::vector<ArgSpec> args;            // declared order (positional binding follows it)
    bool                 inStageExport = true;   // false: known to the base export, absent from this stage's
};

class ICommandCatalogue
{
public:
    virtual ~ICommandCatalogue() = default;
    virtual const CommandSpec* Find(const std::string& command) const = 0;   // nullptr: unknown command
};

// A setup value the runner resolves when the scenario runs (the storm cell); the catalogue checks skip it.
constexpr const char* kChosenPlaceholder = "<chosen>";

// One problem with one argument of a setup line. `rule` is one of: unknown_argument, missing_required, wrong_type,
// out_of_range, not_in_enum, too_many_positional.
struct ArgProblem
{
    std::string rule;
    std::string argument;
    std::string message;
};

// Binds each positional argument to the next declared argument that is not already named. A positional with no argument
// left to bind is reported (too_many_positional) and left positional. Returns the problems found.
std::vector<ArgProblem> BindPositional(CommandLine& line, const CommandSpec& spec);

// Checks every argument present (unknown name, type, range, enum) and every required argument absent. Run BindPositional first.
std::vector<ArgProblem> CheckArguments(const CommandLine& line, const CommandSpec& spec);

// Typed JSON object for the command: with a spec, values follow the declared types; without one, a value that reads as an
// integer, a float or true/false is typed accordingly, anything else stays a string. False names the first bad value.
bool ToJsonArgs(const CommandLine& line, const CommandSpec* spec, Json::Value& out, std::string& error);

// Production adapter: a CommandSpec from a command's registered ValueParam table (the DiaAPI declaration).
CommandSpec SpecFromValueParams(const char* command, const Dia::API::ValueParam* params, unsigned int count);

} // namespace Scenarios
} // namespace CoW
