// Weather testbed check types (Feature 2): results, requirements, inputs, and the ICheck shape.
#pragma once

#include <Shared/Weather/WeatherTestbed/WeatherTrace.h>

#include <DiaCore/CRC/StringCRC.h>
#include <DiaCore/Strings/String256.h>
#include <DiaCore/Strings/String32.h>
#include <DraoiHexWorldTerrain/WorldGenSession.h>

#include <cstdint>

namespace CoW {
namespace WeatherTestbed {

enum class CheckKind : uint8_t { Hard, Default };
enum class CheckState : uint8_t { Pass, Fail, MagnitudeMiss, Pending, InvalidWorld };

struct CheckResult
{
    Dia::Core::StringCRC            id;
    uint8_t                         test = 0;            // 1..9
    CheckKind                       kind = CheckKind::Hard;
    CheckState                      state = CheckState::Pending;
    double                          measured = 0.0;      // NaN when not a magnitude
    double                          threshold = 0.0;
    Dia::Core::Containers::String256 detail;
    Dia::Core::Containers::String32  reopenSection;      // set on a Hard Fail, else empty
};

// layers is a bitmask: bit (1u << static_cast<uint32_t>(WeatherLayer)).
struct CheckRequirements
{
    uint32_t layers = 0;
    uint32_t minWeeks = 0;
    uint32_t firstWeek = 1;
    bool     needsComparison = false;
};

constexpr uint32_t LayerBit(WeatherLayer layer) { return 1u << static_cast<uint32_t>(layer); }

// Storm fields are used by Test 3 only and are 0 elsewhere.
struct WorldInfo
{
    Dia::Core::StringCRC                      world;
    Draoi::HexWorld::WorldSize                size = Draoi::HexWorld::WorldSize::Small;
    const Draoi::HexWorld::Weather::WeatherTerrain* terrain = nullptr;
    uint32_t                                  stormReleaseWeek = 0;
    uint32_t                                  stormSpawnCell = 0;
    uint32_t                                  holdWeeks = 0;
};

struct CheckInputs
{
    const IWeatherTrace& primary;
    const IWeatherTrace* comparison;   // second run; null when absent
    const WorldInfo&     world;
};

class ICheck
{
public:
    virtual ~ICheck() = default;
    virtual Dia::Core::StringCRC     Id() const = 0;
    virtual uint8_t                  Test() const = 0;
    virtual CheckKind                Kind() const = 0;
    virtual CheckRequirements        Requirements() const = 0;
    virtual CheckResult              Evaluate(const CheckInputs& inputs) const = 0;
};

}  // namespace WeatherTestbed
}  // namespace CoW
