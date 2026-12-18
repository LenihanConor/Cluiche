#pragma once
// WorldStepModuleAdapter: the real IWeatherTestbedWorldStep, a thin wrapper over WorldStepModule. The module is reached
// through a lookup (the owner passes a ModuleRef-backed lambda), so the adapter holds no pointer that can outlive it and
// uses no singleton. SimPU only.
#include <Testbeds/WeatherTestbed/IWeatherTestbedWorldStep.h>
#include <World/WorldStep/WorldStepModule.h>

#include <functional>

namespace CoW {

class WorldStepModuleAdapter : public IWeatherTestbedWorldStep
{
public:
    using Lookup = std::function<WorldStepModule*()>;   // null while the world step module is not active

    explicit WorldStepModuleAdapter(Lookup lookup) : mLookup(std::move(lookup)) {}

    bool SetDeferred(bool deferred, const char** outReason) override
    {
        WorldStepModule* m = mLookup ? mLookup() : nullptr;
        if (m == nullptr)
        {
            if (outReason != nullptr) { *outReason = "world step module is not available"; }
            return false;
        }
        return m->SetDeferred(deferred, outReason);
    }
    bool IsDeferred() const override { WorldStepModule* m = mLookup ? mLookup() : nullptr; return m != nullptr && m->IsDeferred(); }
    bool IsIdle() const override
    {
        WorldStepModule* m = mLookup ? mLookup() : nullptr;
        return m == nullptr || (!m->IsRunning() && !m->HasPendingWeek());
    }

private:
    Lookup mLookup;
};

} // namespace CoW
