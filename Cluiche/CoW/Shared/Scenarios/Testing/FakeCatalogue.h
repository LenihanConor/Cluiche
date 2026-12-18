#pragma once
// Test catalogue shaped like the DraoiHexWorldWeather commands a scenario uses: the consolidated `action` forms with
// per-action arguments (nothing is "required when action is X", matching the real registration).
#include <Shared/Scenarios/Catalogue.h>

#include <map>
#include <string>

namespace CoW {
namespace Scenarios {
namespace Testing {

class FakeCatalogue : public ICommandCatalogue
{
public:
    FakeCatalogue()
    {
        Add(Spec("cow.weather.load_preset", { Str("name", true) }));
        Add(Spec("cow.weather.force", { Enum("action", true, { "storm", "high_pressure", "rain" }), Int("cell", true),
                                        Flt("intensity", false, 0.0, 1.0), Int("weeks", false), Int("radius", false),
                                        Flt("amount", false, 0.0, 1.0) }));
        Add(Spec("cow.weather.influence", { Enum("action", true, { "add", "remove", "list", "clear" }), Str("kind", false),
                                            Flt("strength", false, 0.0, 1.0), Int("weeks", false), Int("centre", false),
                                            Int("radius", false), Int("id", false) }));
        Add(Spec("cow.weather.params", { Enum("action", true, { "get", "list", "set", "reload", "save_defaults", "cycle" }),
                                         Str("key", false), Str("prefix", false), Str("value", false) }));
        Add(Spec("cow.weather.wind", { Enum("action", true, { "set", "set_region", "clear" }), Int("cell", false),
                                       Flt("degrees", false, 0.0, 360.0), Flt("speed", false, 0.0, 1.0), Str("selector", false) }));
    }

    void Add(const CommandSpec& spec) { mSpecs[spec.name] = spec; }
    void Remove(const std::string& name) { mSpecs.erase(name); }
    CommandSpec* Mutable(const std::string& name) { auto it = mSpecs.find(name); return it == mSpecs.end() ? nullptr : &it->second; }

    const CommandSpec* Find(const std::string& command) const override
    {
        auto it = mSpecs.find(command);
        return it == mSpecs.end() ? nullptr : &it->second;
    }

    static ArgSpec Str(const char* n, bool req) { ArgSpec a; a.name = n; a.required = req; return a; }
    static ArgSpec Int(const char* n, bool req) { ArgSpec a = Str(n, req); a.type = ArgType::Int; return a; }
    static ArgSpec Flt(const char* n, bool req, double lo, double hi)
    {
        ArgSpec a = Str(n, req); a.type = ArgType::Float; a.hasRange = true; a.min = lo; a.max = hi; return a;
    }
    static ArgSpec Enum(const char* n, bool req, std::vector<std::string> values)
    {
        ArgSpec a = Str(n, req); a.type = ArgType::Enum; a.enumValues = std::move(values); return a;
    }
    static CommandSpec Spec(const char* name, std::vector<ArgSpec> args)
    {
        CommandSpec s; s.name = name; s.args = std::move(args); return s;
    }

private:
    std::map<std::string, CommandSpec> mSpecs;
};

} // namespace Testing
} // namespace Scenarios
} // namespace CoW
