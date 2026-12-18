#include "World/WorldGen/WorldGenerationModule.h"
#include "Testbeds/WeatherTestbed/WeatherTestbedCard.h"

#ifdef DIA_DEBUG

#include "Testbeds/WeatherTestbed/WeatherTestbedModule.h"
#include <DiaObservation/Log/DiaLog.h>

#include <cstdio>

namespace CoW { namespace WeatherTestbedCard {

Dia::VisualDebugger::CardDescriptor MakeDescriptor()
{
    Dia::VisualDebugger::CardDescriptor d;
    d.cardId = Dia::Core::StringCRC(kCardId);
    d.uses = { Dia::Core::StringCRC("world"), Dia::Core::StringCRC("clock"), Dia::Core::StringCRC("health"),
               Dia::Core::StringCRC("viewer") };
    return d;
}

Dia::VisualDebugger::ResolvedCard Resolve(const Dia::VisualDebugger::DebugSectionRegistry& registry)
{
    Dia::VisualDebugger::ResolvedCard r = registry.Resolve(MakeDescriptor());
    for (const Dia::Core::StringCRC& id : r.missing)
    {
        DIA_LOG_WARNING("WeatherTestbed", "WeatherTestbed card: shared section '%s' is not registered", id.AsChar());
    }
    return r;
}

DebugSections::WorldDataAugment MakeWorldAugment(const WeatherTestbedModule& module)
{
    return [&module](DebugSections::WorldData& d) {
        const WeatherTestbedBundleStatus& s = module.GetBundleStatus();
        if (!s.bundleId.empty())
        {
            d.bundleId = s.bundleId;
            d.size = s.size;
            d.worldRevision = s.revision;
            if (s.terrainHash != 0)
            {
                char buf[24];
                std::snprintf(buf, sizeof(buf), "%016llx", static_cast<unsigned long long>(s.terrainHash));
                d.hash = buf;
            }
        }
        d.baselineNote = kBaselineNote;
    };
}

} } // namespace CoW::WeatherTestbedCard

#endif // DIA_DEBUG
