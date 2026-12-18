#include "CommandLine.h"

#include <cctype>

namespace CoW {
namespace Scenarios {

namespace {

bool IsSpace(char c) { return std::isspace(static_cast<unsigned char>(c)) != 0; }

bool Fail(ParseError& error, size_t offset, const std::string& message)
{
    error.offset = offset;
    error.message = message;
    return false;
}

// Reads a quoted value starting at the opening quote. Escapes: \" and \\ only; any other backslash is literal.
bool ReadQuoted(const char* text, size_t& pos, std::string& value, ParseError& error)
{
    const size_t open = pos;
    ++pos;
    value.clear();
    while (text[pos] != '\0')
    {
        const char c = text[pos];
        if (c == '\\' && (text[pos + 1] == '"' || text[pos + 1] == '\\'))
        {
            value += text[pos + 1];
            pos += 2;
            continue;
        }
        if (c == '"')
        {
            ++pos;
            if (text[pos] != '\0' && !IsSpace(text[pos]))
            {
                return Fail(error, pos, "unexpected text after the closing quote");
            }
            return true;
        }
        value += c;
        ++pos;
    }
    return Fail(error, open, "unterminated quote");
}

bool NeedsQuote(const std::string& value, bool positional)
{
    if (value.empty()) { return true; }
    for (char c : value)
    {
        if (IsSpace(c) || c == '"' || c == '\\') { return true; }
        if (positional && c == '=') { return true; }
    }
    return false;
}

std::string Quote(const std::string& value, bool positional)
{
    if (!NeedsQuote(value, positional)) { return value; }
    std::string out = "\"";
    for (char c : value)
    {
        if (c == '"' || c == '\\') { out += '\\'; }
        out += c;
    }
    out += '"';
    return out;
}

} // namespace

bool ParseCommandLine(const char* text, CommandLine& out, ParseError& error)
{
    out = CommandLine();
    error = ParseError();
    if (text == nullptr) { return Fail(error, 0, "empty command"); }

    size_t pos = 0;
    while (IsSpace(text[pos])) { ++pos; }
    if (text[pos] == '\0') { return Fail(error, 0, "empty command"); }

    bool first = true;
    while (true)
    {
        while (IsSpace(text[pos])) { ++pos; }
        if (text[pos] == '\0') { break; }
        const size_t tokenStart = pos;

        if (text[pos] == '"')
        {
            if (first) { return Fail(error, tokenStart, "the command must be a bare name"); }
            CommandArg arg;
            arg.positional = true;
            if (!ReadQuoted(text, pos, arg.value, error)) { return false; }
            out.args.push_back(arg);
            continue;
        }

        size_t end = pos;
        while (text[end] != '\0' && !IsSpace(text[end]) && text[end] != '=') { ++end; }
        const std::string word(text + pos, end - pos);

        if (text[end] != '=')
        {
            pos = end;
            if (first) { out.name = word; first = false; continue; }
            CommandArg arg;
            arg.positional = true;
            arg.value = word;
            out.args.push_back(arg);
            continue;
        }

        if (first) { return Fail(error, tokenStart, "the command must be a bare name"); }
        if (word.empty()) { return Fail(error, tokenStart, "argument has no name before '='"); }
        for (const CommandArg& existing : out.args)
        {
            if (!existing.positional && existing.key == word)
            {
                return Fail(error, tokenStart, "duplicate argument '" + word + "'");
            }
        }
        CommandArg arg;
        arg.key = word;
        pos = end + 1;
        if (text[pos] == '"')
        {
            if (!ReadQuoted(text, pos, arg.value, error)) { return false; }
        }
        else
        {
            size_t valueEnd = pos;
            while (text[valueEnd] != '\0' && !IsSpace(text[valueEnd])) { ++valueEnd; }
            arg.value.assign(text + pos, valueEnd - pos);
            pos = valueEnd;
        }
        out.args.push_back(arg);
    }
    return true;
}

std::string RenderCommandLine(const CommandLine& line)
{
    std::string out = line.name;
    for (const CommandArg& arg : line.args)
    {
        out += ' ';
        if (arg.positional) { out += Quote(arg.value, true); }
        else { out += arg.key + "=" + Quote(arg.value, false); }
    }
    return out;
}

} // namespace Scenarios
} // namespace CoW
