// A5 hydrology debug (task 29): the Hydrology debug domain (IDebugDomain card for DiaDebugPanel). DIA_DEBUG builds only.
// Spec: hydrology-debug.md (card section, AC 28, AC 42); mockup mockups/hydrology-card-v1.html (approved, spec D8d).
//
// THREADING: lives on the SimPU. GetJSONState renders ONLY from the HydrologyDebugStats value copy held by SetStats (the module's
// stats sink hands one over at each applied commit); it never reads the stage or the sim. Module ownership is NOT wired here:
// the host (HydrologyTestbed) owns the domain and calls ConnectHydrologyDebugDomain(module, domain).
//
// Commands (SimPU; unknown commands are ignored with one DIA_LOG_WARNING on channel "HYD"). The domain only POSTS: it forwards
// each to the injected poster (SetCommandPoster) as a sim-hosted command request.
//   preset     {name: str}            -> poster("cow.hydro.preset", {name})
//   force_year {kind: "wet"|"dry"}    -> poster("cow.hydro.preset", {name: "forced_wet_year" | "forced_dry_year"})
//   params     {action, key?, value?} -> poster("cow.hydro.params", args)
// There is no overlay toggle and no step_ms row: the stage base owns cow.hydro.step_ms, the viewer owns the overlays (AC 28).
//
// State JSON: headline, status{chips[{tone,text,title?}], banner?{tone,text,why}}, sections[{title, aside?, rows[Row], empty?}] in
// order "Water input", "Parameters", "Water by store", "Balance & flows", "Succession"; footer[{label,value,tone?}] params, cmds;
// stats{...}; drawers[] (none).
//   Row = {label, value, unit?, note?, tone?, bar?{value,min,max,tone?}, command?{domain,name,args}, disabled?, reason?}
#pragma once
#ifdef DIA_DEBUG

#include <World/Hydrology/Debug/HydrologyDebugStats.h>

#include <DiaCore/CRC/StringCRC.h>
#include <DiaCore/Colour/RGBA.h>
#include <DiaCore/DebugDomain/IDebugDomain.h>
#include <DiaVisualDebugger/Domain/CardDescriptor.h>

#include <functional>

namespace CoW {
class HydrologyModule;
}

namespace CoW::Hydrology {


// The card's declared shared sections: exactly world, clock, health, viewer.
Dia::VisualDebugger::CardDescriptor MakeHydrologyCardDescriptor();

class HydrologyDebugDomain : public Dia::VisualDebugger::IDebugDomain
{
public:
    typedef std::function<void(const char* command, const Json::Value& args)> CommandPoster;

    Dia::Core::StringCRC GetDomainId()     const override;
    const char*          GetDisplayName()  const override;
    const char*          GetDescription()  const override;
    Dia::Core::StringCRC GetGroup()        const override;
    Dia::Core::RGBA      GetAccentColour() const override;
    bool                 HasWorldDrawers() const override { return false; }

    // SimPU. Stores a value copy: later changes to the caller's struct do not reach the card.
    void SetStats(const HydrologyDebugStats& stats) { mStats = stats; }
    const HydrologyDebugStats& Stats() const { return mStats; }
    void SetCommandPoster(CommandPoster poster) { mPoster = std::move(poster); }

    void GetJSONState(Json::Value& out) override;
    void OnCommand(Dia::Core::StringCRC cmd, const Json::Value& args) override;

private:
    HydrologyDebugStats mStats;
    CommandPoster mPoster;
};

// One-line connect: the module's stats sink feeds the domain. Both must outlive the connection.
void ConnectHydrologyDebugDomain(HydrologyModule& module, HydrologyDebugDomain& domain);

} // namespace CoW::Hydrology

#endif // DIA_DEBUG
