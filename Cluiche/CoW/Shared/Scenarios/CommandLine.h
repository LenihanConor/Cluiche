#pragma once
// Scenario setup lines: a command name, then arguments as `key=value` or positional values; values with spaces in double
// quotes. ParseCommandLine and RenderCommandLine are inverses for every canonical line (HexWorldEditor's grammar).
// Spec: docs/specs/applications/cow/systems/weathertestbed/scenarios-and-walkthrough.md (Command lines, AC 1).
#include <cstddef>
#include <string>
#include <vector>

namespace CoW {
namespace Scenarios {

struct CommandArg
{
    std::string key;           // empty for a positional argument
    std::string value;
    bool        positional = false;
};

struct CommandLine
{
    std::string             name;
    std::vector<CommandArg> args;
};

struct ParseError
{
    size_t      offset = 0;    // byte offset of the offending token
    std::string message;
};

// False with `error` set for: empty command, a command token that is not a bare name, an unterminated quote, text glued to a
// closing quote, an empty key, a duplicate named argument. `out` is cleared first.
bool ParseCommandLine(const char* text, CommandLine& out, ParseError& error);

// Quotes a value only when it is empty, holds whitespace, a quote or a backslash, or (positional) an '='.
std::string RenderCommandLine(const CommandLine& line);

} // namespace Scenarios
} // namespace CoW
