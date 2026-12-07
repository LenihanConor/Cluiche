// Weather testbed Test 2 checks (Feature 2): rain shadow. Crest cells are local elevation maxima along the prevailing wind
// line; each crest has a windward and a leeward mean precipitation (mirrors `find rain_shadow`).
#pragma once

#include <Shared/Weather/WeatherTestbed/WeatherTestbedTrace.h>

#include <DiaCore/Containers/Arrays/DynamicArray.h>
#include <DraoiHexWorldSimRunner/CheckTypes.h>
#include <DraoiHexWorldWeather/WeatherTypes.h>
#include <DraoiHexWorldWeather/WindDirection.h>

#include <cstdint>
#include <vector>

namespace CoW {
namespace WeatherTestbed {
namespace ChecksT2 {

// "A4 §5" with the section sign as UTF-8 bytes (source files stay ASCII).
constexpr const char* kReopen = "A4 \xC2\xA7" "5";

// Thresholds are data (spec table defaults).
struct T2Thresholds
{
    uint32_t minShadowCrests = 3;       // t2.shadow_present
    float    shadowRatio = 0.5f;        // leeward <= ratio * windward (GDD 6.2)
    float    crestElevation = 0.6f;     // minimum crest elevation (inclusive)
    uint32_t flankSteps = 3;            // cells walked each side of a crest (matches `find rain_shadow`)
};

// Crest cells, ascending. A crest is a land cell with elevation >= crestElevation whose elevation is >= both the prevailing
// upwind and the downwind neighbour's and strictly greater than at least one of them. The wind line is the hex direction
// the prevailing angle for the cell's latitude snaps to. A cell with a missing neighbour is not a crest. Returns false (and
// an empty list) for an inconsistent terrain.
bool FindCrestCells(const Draoi::HexWorld::Weather::WeatherTerrain& terrain,
                    const Draoi::HexWorld::Weather::WesterlyBand& band, float crestElevation,
                    Dia::Core::Containers::DynamicArray<uint32_t>& out);

class ShadowPresent final : public WeatherCheck
{
public:
    explicit ShadowPresent(const T2Thresholds& t = T2Thresholds()) : mT(t) {}
    Dia::Core::StringCRC Id() const override;
    uint8_t Test() const override { return 2; }
    Draoi::HexWorld::SimRunner::CheckKind Kind() const override { return Draoi::HexWorld::SimRunner::CheckKind::Hard; }
    Draoi::HexWorld::SimRunner::CheckRequirements Requirements() const override;
protected:
    Draoi::HexWorld::SimRunner::CheckResult EvaluateWeather(const IWeatherTrace& primary, const IWeatherTrace* comparison,
                                                            const Draoi::HexWorld::SimRunner::CheckInputs& inputs) const override;
private:
    T2Thresholds mT;
};

class WindwardGtLeeward final : public WeatherCheck
{
public:
    explicit WindwardGtLeeward(const T2Thresholds& t = T2Thresholds()) : mT(t) {}
    Dia::Core::StringCRC Id() const override;
    uint8_t Test() const override { return 2; }
    Draoi::HexWorld::SimRunner::CheckKind Kind() const override { return Draoi::HexWorld::SimRunner::CheckKind::Hard; }
    Draoi::HexWorld::SimRunner::CheckRequirements Requirements() const override;
protected:
    Draoi::HexWorld::SimRunner::CheckResult EvaluateWeather(const IWeatherTrace& primary, const IWeatherTrace* comparison,
                                                            const Draoi::HexWorld::SimRunner::CheckInputs& inputs) const override;
private:
    T2Thresholds mT;
};

// primary = run A, comparison = run B.
class ShadowRepeatable final : public WeatherCheck
{
public:
    explicit ShadowRepeatable(const T2Thresholds& t = T2Thresholds()) : mT(t) {}
    Dia::Core::StringCRC Id() const override;
    uint8_t Test() const override { return 2; }
    Draoi::HexWorld::SimRunner::CheckKind Kind() const override { return Draoi::HexWorld::SimRunner::CheckKind::Hard; }
    Draoi::HexWorld::SimRunner::CheckRequirements Requirements() const override;
protected:
    Draoi::HexWorld::SimRunner::CheckResult EvaluateWeather(const IWeatherTrace& primary, const IWeatherTrace* comparison,
                                                            const Draoi::HexWorld::SimRunner::CheckInputs& inputs) const override;
private:
    T2Thresholds mT;
};

// The three Test 2 checks with default thresholds; valid for the process lifetime.
const std::vector<const Draoi::HexWorld::SimRunner::ICheck*>& All();

}  // namespace ChecksT2
}  // namespace WeatherTestbed
}  // namespace CoW
