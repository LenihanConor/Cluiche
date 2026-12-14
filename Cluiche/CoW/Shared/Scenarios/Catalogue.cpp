#include "Catalogue.h"

#include <cerrno>
#include <cstdlib>
#include <cstring>

namespace CoW {
namespace Scenarios {

namespace {

bool ParseInt(const std::string& s, long long& out)
{
    if (s.empty()) { return false; }
    char* end = nullptr;
    errno = 0;
    out = std::strtoll(s.c_str(), &end, 10);
    return errno == 0 && end != nullptr && *end == '\0';
}

bool ParseFloat(const std::string& s, double& out)
{
    if (s.empty()) { return false; }
    char* end = nullptr;
    errno = 0;
    out = std::strtod(s.c_str(), &end);
    return errno == 0 && end != nullptr && *end == '\0';
}

bool ParseBool(const std::string& s, bool& out)
{
    if (s == "true") { out = true; return true; }
    if (s == "false") { out = false; return true; }
    return false;
}

const ArgSpec* FindArg(const CommandSpec& spec, const std::string& name)
{
    for (const ArgSpec& a : spec.args)
    {
        if (a.name == name) { return &a; }
    }
    return nullptr;
}

ArgType TypeFromText(const char* text)
{
    if (text == nullptr) { return ArgType::String; }
    if (std::strcmp(text, "int") == 0) { return ArgType::Int; }
    if (std::strcmp(text, "float") == 0) { return ArgType::Float; }
    if (std::strcmp(text, "bool") == 0) { return ArgType::Bool; }
    if (std::strcmp(text, "enum") == 0) { return ArgType::Enum; }
    return ArgType::String;
}

} // namespace

//-----------------------------------------------------------------------------
std::vector<ArgProblem> BindPositional(CommandLine& line, const CommandSpec& spec)
{
    std::vector<ArgProblem> problems;
    size_t next = 0;
    for (CommandArg& arg : line.args)
    {
        if (!arg.positional) { continue; }
        auto taken = [&line](const std::string& name)
        {
            for (const CommandArg& a : line.args)
            {
                if (!a.positional && a.key == name) { return true; }
            }
            return false;
        };
        while (next < spec.args.size() && taken(spec.args[next].name)) { ++next; }
        if (next >= spec.args.size())
        {
            problems.push_back({ "too_many_positional", arg.value, "positional value '" + arg.value + "' has no argument left to bind to" });
            continue;
        }
        arg.key = spec.args[next].name;
        arg.positional = false;
        ++next;
    }
    return problems;
}

//-----------------------------------------------------------------------------
std::vector<ArgProblem> CheckArguments(const CommandLine& line, const CommandSpec& spec)
{
    std::vector<ArgProblem> problems;
    for (const CommandArg& arg : line.args)
    {
        if (arg.positional) { continue; }
        const ArgSpec* declared = FindArg(spec, arg.key);
        if (declared == nullptr)
        {
            problems.push_back({ "unknown_argument", arg.key, "'" + spec.name + "' has no argument '" + arg.key + "'" });
            continue;
        }
        if (arg.value == kChosenPlaceholder) { continue; }   // resolved by the runner at run time, so nothing to type-check yet
        long long i = 0;
        double f = 0.0;
        bool b = false;
        switch (declared->type)
        {
        case ArgType::Int:
            if (!ParseInt(arg.value, i))
            {
                problems.push_back({ "wrong_type", arg.key, "'" + arg.key + "' must be an integer, got '" + arg.value + "'" });
                continue;
            }
            f = static_cast<double>(i);
            break;
        case ArgType::Float:
            if (!ParseFloat(arg.value, f))
            {
                problems.push_back({ "wrong_type", arg.key, "'" + arg.key + "' must be a number, got '" + arg.value + "'" });
                continue;
            }
            break;
        case ArgType::Bool:
            if (!ParseBool(arg.value, b))
            {
                problems.push_back({ "wrong_type", arg.key, "'" + arg.key + "' must be true or false, got '" + arg.value + "'" });
            }
            continue;
        case ArgType::Enum:
        {
            bool found = false;
            for (const std::string& v : declared->enumValues) { found = found || v == arg.value; }
            if (!found)
            {
                std::string valid;
                for (size_t k = 0; k < declared->enumValues.size(); ++k) { valid += (k == 0 ? "" : "|") + declared->enumValues[k]; }
                problems.push_back({ "not_in_enum", arg.key, "'" + arg.key + "' must be one of " + valid + ", got '" + arg.value + "'" });
            }
            continue;
        }
        case ArgType::String:
            continue;
        }
        if (declared->hasRange && (f < declared->min || f > declared->max))
        {
            problems.push_back({ "out_of_range", arg.key, "'" + arg.key + "' = " + arg.value + " is outside " +
                                 std::to_string(declared->min) + ".." + std::to_string(declared->max) });
        }
    }
    for (const ArgSpec& declared : spec.args)
    {
        if (!declared.required) { continue; }
        bool present = false;
        for (const CommandArg& arg : line.args) { present = present || (!arg.positional && arg.key == declared.name); }
        if (!present)
        {
            problems.push_back({ "missing_required", declared.name, "required argument '" + declared.name + "' is missing" });
        }
    }
    return problems;
}

//-----------------------------------------------------------------------------
bool ToJsonArgs(const CommandLine& line, const CommandSpec* spec, Json::Value& out, std::string& error)
{
    out = Json::Value(Json::objectValue);
    for (const CommandArg& arg : line.args)
    {
        if (arg.positional)
        {
            error = "positional value '" + arg.value + "' is not bound to an argument";
            return false;
        }
        const ArgSpec* declared = (spec != nullptr) ? FindArg(*spec, arg.key) : nullptr;
        long long i = 0;
        double f = 0.0;
        bool b = false;
        if (declared != nullptr)
        {
            switch (declared->type)
            {
            case ArgType::Int:
                if (!ParseInt(arg.value, i)) { error = "'" + arg.key + "' must be an integer, got '" + arg.value + "'"; return false; }
                out[arg.key] = static_cast<Json::Int64>(i);
                break;
            case ArgType::Float:
                if (!ParseFloat(arg.value, f)) { error = "'" + arg.key + "' must be a number, got '" + arg.value + "'"; return false; }
                out[arg.key] = f;
                break;
            case ArgType::Bool:
                if (!ParseBool(arg.value, b)) { error = "'" + arg.key + "' must be true or false, got '" + arg.value + "'"; return false; }
                out[arg.key] = b;
                break;
            case ArgType::Enum:
            case ArgType::String:
                out[arg.key] = arg.value;
                break;
            }
            continue;
        }
        if (ParseInt(arg.value, i)) { out[arg.key] = static_cast<Json::Int64>(i); }
        else if (ParseFloat(arg.value, f)) { out[arg.key] = f; }
        else if (ParseBool(arg.value, b)) { out[arg.key] = b; }
        else { out[arg.key] = arg.value; }
    }
    return true;
}

//-----------------------------------------------------------------------------
CommandSpec SpecFromValueParams(const char* command, const Dia::API::ValueParam* params, unsigned int count)
{
    CommandSpec spec;
    spec.name = (command != nullptr) ? command : "";
    for (unsigned int i = 0; i < count; ++i)
    {
        ArgSpec a;
        a.name = (params[i].name != nullptr) ? params[i].name : "";
        a.type = TypeFromText(params[i].type);
        a.required = params[i].required;
        a.hasRange = params[i].hasRange;
        a.min = params[i].min;
        a.max = params[i].max;
        if (a.type == ArgType::Enum && params[i].enumValues != nullptr)
        {
            const char* p = params[i].enumValues;
            while (true)
            {
                const char* bar = std::strchr(p, '|');
                if (bar == nullptr) { a.enumValues.push_back(p); break; }
                a.enumValues.push_back(std::string(p, static_cast<size_t>(bar - p)));
                p = bar + 1;
            }
        }
        spec.args.push_back(a);
    }
    return spec;
}

} // namespace Scenarios
} // namespace CoW
