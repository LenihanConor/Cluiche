#include <World/Hydrology/Debug/FreezeUpDetector.h>

namespace CoW {
namespace Hydrology {

void FreezeUpDetector::Reset()
{
    mWeeksSeen = 0;
    mArmed = true;
}

void FreezeUpDetector::Detect(Dia::Core::Containers::DynamicArray<FreezeUp>& events, const float* ice,
                              const float* meanFlow, uint32_t cellCount, const FreezeUpConfig& config)
{
    events.RemoveAll();
    if (events.Capacity() < 2) events.Reserve(2);
    ++mWeeksSeen;

    uint32_t rivers = 0, frozen = 0;
    for (uint32_t c = 0; c < cellCount; ++c)
    {
        if (!(meanFlow[c] > config.floodMinFlow)) continue;
        ++rivers;
        if (ice[c] >= config.iceCrossingMin) ++frozen;
    }
    const float fraction = rivers == 0 ? 0.0f : static_cast<float>(frozen) / static_cast<float>(rivers);

    if (mArmed)
    {
        if (rivers != 0 && fraction >= config.freezeUpFraction)
        {
            FreezeUp e;
            e.riverFraction = fraction;
            e.week = mWeeksSeen;
            events.Add(e);
            mArmed = false;
        }
    }
    else if (fraction < 0.5f * config.freezeUpFraction)
    {
        mArmed = true;
    }
}

}  // namespace Hydrology
}  // namespace CoW
