#pragma once
// WeatherTestbedDebugWiring: the host-stage hand-offs the weather module leaves open (S-2.5 Stage & World row 14a).
// WeatherModule owns its debug card (WeatherDebugDomain), commands (WeatherCommands) and history events
// (WeatherHistoryEvents) but never wires them; the WeatherTestbed stage does, through this class:
//   - the card domain attaches to the DomainStateRelayModule and its adapter is registered with the debug-domain registry
//     (DIA_DEBUG only; the card never reads module state across threads, it publishes through the relay's stream);
//   - the history events get a RecorderEventSink and a PrecipitationHistoryAdapter over the CellHistoryRecorder, and the
//     commands get the same adapter for `find droughts`;
//   - wind set_region gets a CellSelectorSet resolver; every cow.weather.* reply gets the day provider.
// Everything is injected through std::function / pointers, so it runs without a ProcessingUnit (the module resolves the
// real collaborators through ModuleRef). SimPU only. Wire may be called repeatedly: each piece wires once, as soon as its
// collaborator exists (the recorder is created lazily by CellHistoryModule on its first update).
// Unwire order (matches the WeatherModule::GetDebugDomain contract): unregister the adapter, detach the relay slot, then
// clear every seam; call it BEFORE WeatherModule::DoStop.
#include <Modules/WeatherDebug/WeatherCommands.h>
#include <Modules/WeatherDebug/WeatherHistoryEvents.h>
#include <Shared/Debug/ParamCommandHelper.h>
#include <Shared/Weather/Debug/PrecipitationHistoryAdapter.h>
#include <DraoiHexWorld/CellSelector.h>

#ifdef DIA_DEBUG
#include <DiaVisualDebugger/Domain/IDebugDomain.h>
#endif

#include <functional>
#include <memory>

namespace Dia { namespace CellHistory { class CellHistoryRecorder; } }

namespace CoW {

#ifdef DIA_DEBUG
namespace WeatherDebug { class WeatherDebugDomain; }
#endif

class WeatherTestbedDebugWiring
{
public:
    // What gets wired (borrowed; the module's own members). `domain` exists in DIA_DEBUG builds only.
    struct Targets
    {
        WeatherDebug::WeatherCommands* commands = nullptr;
        WeatherDebug::WeatherHistoryEvents* events = nullptr;
#ifdef DIA_DEBUG
        WeatherDebug::WeatherDebugDomain* domain = nullptr;
#endif
    };

    // What it is wired to. Any empty/null host leaves its piece unwired (and, where a collaborator is missing, logs).
    struct Hosts
    {
        Dia::CellHistory::CellHistoryRecorder* recorder = nullptr;                    // null until CellHistoryModule has created it
        std::function<const Draoi::HexWorld::CellSelectorSet*()> selectors;           // resolved selector set of the loaded world, or null
        std::function<Debug::ParamDayInfo()> day;                                     // the day the next Capture runs + defer lag
#ifdef DIA_DEBUG
        std::function<Dia::VisualDebugger::IDebugDomain*(Dia::VisualDebugger::IDebugDomain&)> attach;   // DomainStateRelayModule::Attach
        std::function<void(Dia::VisualDebugger::IDebugDomain&)> detach;               // DomainStateRelayModule::Detach
        std::function<void(Dia::VisualDebugger::IDebugDomain&)> registerDomain;       // VisualDebuggerModule::RegisterDomain
        std::function<void(Dia::VisualDebugger::IDebugDomain&)> unregisterDomain;     // VisualDebuggerModule::UnregisterDomain
#endif
    };

    WeatherTestbedDebugWiring() = default;
    WeatherTestbedDebugWiring(const WeatherTestbedDebugWiring&) = delete;
    WeatherTestbedDebugWiring& operator=(const WeatherTestbedDebugWiring&) = delete;
    ~WeatherTestbedDebugWiring() { Unwire(); }

    // The day the next weekly Capture runs, strictly after `latestDay` (weeks sit on multiples of 7), and the coordinator's
    // defer lag (0 when synchronous). `visibleDay` in a reply is effectiveDay + deferLag.
    static Debug::ParamDayInfo NextCaptureDay(uint64_t latestDay, uint32_t deferLag)
    {
        Debug::ParamDayInfo d;
        d.effectiveDay = static_cast<uint32_t>((latestDay / 7u + 1u) * 7u);
        d.deferLag = deferLag;
        return d;
    }

    // Wires every piece whose collaborator is available and not yet wired. Returns true when nothing is left to wire
    // (card, recorder pieces, selectors and day all done); false means call again later.
    bool Wire(const Targets& targets, const Hosts& hosts);
    // Reverses everything Wire did. Idempotent.
    void Unwire();

    bool IsWired() const { return mSeamsWired; }
    bool IsRecorderWired() const { return mSink != nullptr; }
    bool IsDomainWired() const { return mDomainWired; }
    // The adapter handed to the events and `find droughts` (null until the recorder piece is wired).
    Weather::PrecipitationHistoryAdapter* PrecipitationHistory() { return mHistory.get(); }
#ifdef DIA_DEBUG
    // The relay adapter the card registered under (null when not wired).
    Dia::VisualDebugger::IDebugDomain* RelayAdapter() const { return mAdapter; }
#endif

private:
    Targets mTargets;
    Hosts mHosts;
    bool mSeamsWired = false;      // day provider + selector resolver
    bool mDomainWired = false;
    bool mDomainWarned = false;    // one Warning per wiring for a missing relay / registry
#ifdef DIA_DEBUG
    Dia::VisualDebugger::IDebugDomain* mAdapter = nullptr;
#endif
    std::unique_ptr<WeatherDebug::RecorderEventSink> mSink;
    std::unique_ptr<Weather::PrecipitationHistoryAdapter> mHistory;
};

} // namespace CoW
