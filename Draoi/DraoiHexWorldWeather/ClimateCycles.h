#pragma once
// A4 Climate Cycles: data types of the cycle catalogue (climate_cycles.json).
// Spec: docs/specs/applications/cow/systems/a4-weather/climate-cycles.md (Public API)

#include <DiaCore/CRC/StringCRC.h>
#include <DiaCore/Containers/Arrays/DynamicArrayC.h>

#include <cstdint>

namespace Draoi {
namespace HexWorld {
namespace Weather {

enum class CycleShape       : uint8_t { Sine, Keyframe };                          // JSON "SINE" / "KEYFRAME"
enum class CyclePatternType : uint8_t { Global, Latitude, CoastInland, Regions };

static const uint32_t kMaxClimateCycles      = 16;
static const uint32_t kMaxCycleKeyframes     = 64;
static const uint32_t kMinCycleKeyframes     = 2;
static const uint32_t kMaxCycleRegionIds     = 64;
static const uint32_t kMaxCycleIdLength      = 31;

struct CycleKeyframe  { float u = 0.0f; float value = 0.0f; };
struct CycleAmplitude { float temperature = 0.0f; float evaporation = 0.0f; float windLatitudeShift = 0.0f; };

struct CyclePattern
{
    CyclePatternType type = CyclePatternType::Global;
    float a = 1.0f;   // latitude: weight_at_equator; coast_inland: coast; regions: weight
    float b = 1.0f;   // latitude: weight_at_pole;    coast_inland: inland; regions: unused (outside weight is 0)
    Dia::Core::Containers::DynamicArrayC<uint16_t, kMaxCycleRegionIds> regionIds;   // regions only
};

struct ClimateCycleDef
{
    Dia::Core::StringCRC id;
    char                 idText[32] = { 0 };
    bool                 enabled = true;
    uint32_t             periodDays = 0;
    uint32_t             phaseDays = 0;           // 0 = start at the warm point
    bool                 hasPinned = false;
    uint32_t             pinnedPhaseDays = 0;
    CycleShape           shape = CycleShape::Sine;
    Dia::Core::Containers::DynamicArrayC<CycleKeyframe, kMaxCycleKeyframes> keyframes;   // Keyframe only
    CycleAmplitude       amplitude;
    CyclePattern         pattern;
};

struct ClimateCycleSet
{
    Dia::Core::Containers::DynamicArrayC<ClimateCycleDef, kMaxClimateCycles> cycles;     // at most 16
};

// Wave and phase maths (pure). Phase u in [0,1): integer position first, one divide.
double PhaseAt(const ClimateCycleDef& def, uint64_t day);
double WaveAtPhase(const ClimateCycleDef& def, double u);   // SINE cos(2*pi*u); KEYFRAME piecewise linear
double WaveAt(const ClimateCycleDef& def, uint64_t day);

} // namespace Weather
} // namespace HexWorld
} // namespace Draoi
