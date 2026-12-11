#include "Modules/TestStages/ToonShadingDebugDomain.h"

#ifdef DIA_DEBUG

#include "Modules/TestStages/ToonShadingParams.h"
#include <DiaObservation/Log/DiaLog.h>
#include <DiaVisualDebugger/Domain/DebugGroupAccents.h>

namespace CluicheTest {

ToonShadingDebugDomain::ToonShadingDebugDomain(ToonShadingParamSet& params) : mParams(params) {}

Dia::Core::StringCRC ToonShadingDebugDomain::GetDomainId() const    { return Dia::Core::StringCRC("toonshading"); }
const char* ToonShadingDebugDomain::GetDisplayName() const          { return "ToonShading"; }
const char* ToonShadingDebugDomain::GetDescription() const          { return "Toon shader showcase: every look parameter and technique toggle"; }
Dia::Core::StringCRC ToonShadingDebugDomain::GetGroup() const       { return Dia::Core::StringCRC("Rendering"); }
Dia::Core::RGBA ToonShadingDebugDomain::GetAccentColour() const     { return Dia::VisualDebugger::DebugGroupAccents::kRendering; }

void ToonShadingDebugDomain::GetJSONState(Json::Value& out)
{
    out["drawers"] = Json::Value(Json::arrayValue);
    Json::Value stats(Json::objectValue);
    stats["revision"] = mParams.Revision();
    stats["controls"] = mParams.ControlCount();
    stats["clamped"] = mClampedCount;
    out["stats"] = stats;
    out["controls"] = mParams.ControlsJson();
}

void ToonShadingDebugDomain::OnCommand(Dia::Core::StringCRC cmd, const Json::Value& args)
{
    if (cmd == Dia::Core::StringCRC("setScale"))
    {
        if (!args.isObject() || !args["key"].isString() || !args["value"].isNumeric())
        {
            DIA_LOG_WARNING("CluicheTest", "ToonShadingDebugDomain: setScale needs {key:string, value:number}");
            return;
        }
        const std::string key = args["key"].asString();
        switch (mParams.Set(key.c_str(), args["value"].asFloat()))
        {
        case ToonShadingParamSet::SetResult::Clamped:    ++mClampedCount; break;
        case ToonShadingParamSet::SetResult::UnknownKey: DIA_LOG_WARNING("CluicheTest", "ToonShadingDebugDomain: setScale unknown key '%s'", key.c_str()); break;
        case ToonShadingParamSet::SetResult::Rejected:   DIA_LOG_WARNING("CluicheTest", "ToonShadingDebugDomain: setScale '%s' rejected", key.c_str()); break;
        default: break;
        }
    }
    else if (cmd == Dia::Core::StringCRC("restore"))
    {
        if (args.isObject() && args["key"].isString())
        {
            if (!mParams.Restore(args["key"].asCString()))
                DIA_LOG_WARNING("CluicheTest", "ToonShadingDebugDomain: restore unknown key '%s'", args["key"].asCString());
        }
        else
            mParams.RestoreAll();
    }
    else if (cmd != Dia::Core::StringCRC("toggle"))
    {
        DIA_LOG_WARNING("CluicheTest", "ToonShadingDebugDomain: unknown command");
    }
}

} // namespace CluicheTest

#endif // DIA_DEBUG
