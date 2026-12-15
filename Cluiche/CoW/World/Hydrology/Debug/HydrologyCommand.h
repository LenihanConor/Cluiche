// Hydrology debug typed command model and parser (Feature 5).
// Spec: docs/specs/applications/cow/systems/draoihexworldhydrology/hydrology-debug.md ("Commands", AC 20 parse half)
// Pure: no module or stage access. Preset and basin validity come from injected resolvers.
// `params` is parsed by the kit's ParamCommandHelper binding, not here.
#pragma once

#include <DiaCore/Json/external/json/json.h>
#include <DiaCore/Strings/String64.h>
#include <DiaCore/Strings/String256.h>

#include <cstdint>
#include <functional>

namespace CoW {
namespace Hydrology {

enum class HydrologyVerb : uint8_t { State, Basins, Find, Preset, Balance };

enum class HydrologyCommandKind : uint8_t { State, Basins, Find, Preset, Balance };

enum class HydrologyFindKind : uint8_t { Floods, DryRivers, Records, Deep };

constexpr uint32_t kDefaultLimit = 50;
constexpr uint32_t kMinLimit = 1;
constexpr uint32_t kMaxLimit = 200;
constexpr uint32_t kMinBalanceWeeks = 1;
constexpr uint32_t kMaxBalanceWeeks = 4;

// A fully parsed command. Fields are only meaningful for the kinds noted.
struct HydrologyCommand
{
    HydrologyCommandKind kind = HydrologyCommandKind::State;

    // state
    bool     hasCell = false;
    uint32_t cell = 0;

    // basins
    bool     hasBasin = false;
    uint32_t basin = 0;
    uint32_t cursor = 0;

    // basins and find
    uint32_t limit = kDefaultLimit;

    // find
    HydrologyFindKind findKind = HydrologyFindKind::Floods;

    // preset
    Dia::Core::Containers::String64 presetName;
    bool coupled = false;                // mode: fixed (default) or coupled

    // balance
    bool     hasWeeks = false;           // false = the live balance record
    uint32_t weeks = 0;
};

// First parse error: the field that failed and why.
struct HydrologyCommandError
{
    Dia::Core::Containers::String64  field;
    Dia::Core::Containers::String256 message;

    void Set(const char* f, const char* m) { field.SetText(f); message.SetText(m); }
    bool IsSet() const { return !field.IsEmpty(); }
};

// Either a command (ok) or an error naming the field (command left default).
struct HydrologyParseResult
{
    bool                  ok = false;
    HydrologyCommand      command;
    HydrologyCommandError error;
};

// Injected resolvers keep the parser pure. An empty resolver skips that check.
struct HydrologyCommandContext
{
    uint32_t cellCount = 0;
    uint32_t gridWidth = 0;              // for {q, r} cell addressing (index = r * gridWidth + q); 0 disables it

    typedef std::function<bool(const char* name)> PresetChecker;
    PresetChecker checkPreset;

    typedef std::function<bool(uint32_t id)> BasinChecker;
    BasinChecker checkBasin;
};

HydrologyParseResult ParseHydrologyCommand(HydrologyVerb verb, const Json::Value& args, const HydrologyCommandContext& ctx);

}  // namespace Hydrology
}  // namespace CoW
