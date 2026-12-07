#include <Shared/Weather/WeatherTestbed/WeatherTestbedChecksT9.h>

#include <cstring>
#include <limits>

namespace CoW {
namespace WeatherTestbed {
namespace ChecksT9 {

namespace SR = Draoi::HexWorld::SimRunner;

namespace
{
const char* const kDeterminismId = "weather_testbed.t9.determinism";
}

Dia::Core::StringCRC Determinism::Id() const { return Dia::Core::StringCRC(kDeterminismId); }

SR::CheckRequirements Determinism::Requirements() const
{
    SR::CheckRequirements req;   // layers: every layer present in both traces is compared, so none is required
    req.minWeeks = mT.weeks[3];
    req.firstWeek = 1;
    req.needsComparison = true;
    return req;
}

SR::CheckResult Determinism::EvaluateWeather(const IWeatherTrace& a, const IWeatherTrace* b, const SR::CheckInputs&) const
{
    SR::CheckResult r;
    r.id = Id();
    r.test = Test();
    r.kind = Kind();
    r.measured = std::numeric_limits<double>::quiet_NaN();
    if (b == nullptr)
    {
        r.state = SR::CheckState::Pending;
        r.detail.SetText("needs a comparison run");
        return r;
    }

    auto fail = [&](const char* fmt, auto... args) {
        r.state = SR::CheckState::Fail;
        r.measured = 1.0;
        r.threshold = 0.0;
        r.detail.Format(fmt, args...);
        r.reopenSection.SetText(kReopen);
        return r;
    };

    if (a.WeekCount() != b->WeekCount())
        return fail("run A has %u weeks, run B has %u weeks", a.WeekCount(), b->WeekCount());
    const uint32_t cellsA = a.World().CellCount(), cellsB = b->World().CellCount();
    if (cellsA != cellsB) return fail("run A has %u cells, run B has %u cells", cellsA, cellsB);

    uint32_t weeksCompared = 0;
    uint32_t fieldsCompared = 0;
    for (uint32_t i = 0; i < 4; ++i)
    {
        const uint32_t w = mT.weeks[i];
        if (w < 1 || w > a.WeekCount()) continue;
        ++weeksCompared;
        for (uint32_t l = 0; l < kWeatherLayerCount; ++l)
        {
            const SR::LayerId id(kWeatherLayerNames[l]);
            const bool inA = a.Has(id, w), inB = b->Has(id, w);
            if (inA != inB)
                return fail("week %u field %s is present in run %s only", w, kWeatherLayerNames[l], inA ? "A" : "B");
            if (!inA) continue;
            ++fieldsCompared;
            for (uint32_t c = 0; c < cellsA; ++c)
            {
                const float va = a.Cell(id, w, c), vb = b->Cell(id, w, c);
                if (std::memcmp(&va, &vb, sizeof(float)) != 0)
                    return fail("first difference: week %u field %s cell %u (A %.9g, B %.9g)", w, kWeatherLayerNames[l], c,
                                static_cast<double>(va), static_cast<double>(vb));
            }
        }
    }
    if (weeksCompared == 0 || fieldsCompared == 0)
    {
        r.state = SR::CheckState::InvalidWorld;
        r.detail.SetText("none of weeks 13, 26, 39, 52 has any weather field to compare");
        return r;
    }
    r.state = SR::CheckState::Pass;
    r.measured = 0.0;
    r.threshold = 0.0;
    r.detail.Format("%u weeks (13, 26, 39, 52 where present), %u field-weeks, %u cells each: byte-identical", weeksCompared,
                    fieldsCompared, cellsA);
    return r;
}

const std::vector<const SR::ICheck*>& All()
{
    static const Determinism sDeterminism;
    static const std::vector<const SR::ICheck*> sAll = {&sDeterminism};
    return sAll;
}

}  // namespace ChecksT9
}  // namespace WeatherTestbed
}  // namespace CoW
