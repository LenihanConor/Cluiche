#pragma once
// IWeatherTestbedWorldStep: the seam between WeatherTestbedModule and the world step's sync/deferred mode switch.
// Shaped after WorldStepModule (SetDeferred / IsDeferred / pending week / running) so the real adapter is a thin wrapper;
// nothing here depends on that module. SimPU only.

namespace CoW {

class IWeatherTestbedWorldStep
{
public:
    virtual ~IWeatherTestbedWorldStep() = default;

    // Switches the step mode. False = refused (a step is in flight or a week is pending); `*outReason` (when given) is
    // the world step's own text, owned by the callee and valid until the next call.
    virtual bool SetDeferred(bool deferred, const char** outReason) = 0;

    virtual bool IsDeferred() const = 0;

    // True when no step is in flight and no week is pending.
    virtual bool IsIdle() const = 0;
};

} // namespace CoW
