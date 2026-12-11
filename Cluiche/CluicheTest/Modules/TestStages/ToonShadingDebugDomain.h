#pragma once

// Panel-only IDebugDomain for the ToonShading stage: renders the stage's whole ToonShadingParamSet as sliders, with no
// per-technique code (the controls array is generated from the schema sidecars; toggles are 0/1 sliders).
//
// THREADING: runs ON SimPU next to ToonShadingTestStageModule, which owns the param set. It is exposed to Main through
// DomainStateRelayModule::Attach (a snapshot stream); never register the domain itself with the DebugDomain registry.
//
// Panel commands (OnCommand, args JSON; bad args are ignored with a warning):
//   setScale {key, value}   -> ToonShadingParamSet::Set (clamped to the sidecar range, applied on the next frame)
//   restore  {key?}         -> back to the stage's starting value (all keys when `key` is absent)
//   toggle                  -> ignored (no drawers)
// State: { drawers: [], stats: {revision, controls, clamped}, controls: [{key,label,type,min,max,step,value,default,group}] }

#ifdef DIA_DEBUG

#include <DiaCore/CRC/StringCRC.h>
#include <DiaCore/Colour/RGBA.h>
#include <DiaVisualDebugger/Domain/IDebugDomain.h>

namespace CluicheTest {

class ToonShadingParamSet;

class ToonShadingDebugDomain : public Dia::VisualDebugger::IDebugDomain
{
public:
    explicit ToonShadingDebugDomain(ToonShadingParamSet& params);

    Dia::Core::StringCRC GetDomainId()     const override;
    const char*          GetDisplayName()  const override;
    const char*          GetDescription()  const override;
    Dia::Core::StringCRC GetGroup()        const override;
    Dia::Core::RGBA      GetAccentColour() const override;
    bool                 HasWorldDrawers() const override { return false; }

    void GetJSONState(Json::Value& out) override;
    void OnCommand(Dia::Core::StringCRC cmd, const Json::Value& args) override;

private:
    ToonShadingParamSet& mParams;
    unsigned int         mClampedCount = 0;
};

} // namespace CluicheTest

#endif // DIA_DEBUG
