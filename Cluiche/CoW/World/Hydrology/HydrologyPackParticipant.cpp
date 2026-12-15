#include "World/Hydrology/HydrologyModule.h"   // first: pulls WorldGenerationModule.h before windows.h
#include "World/Hydrology/HydrologyPackParticipant.h"

#include <DiaAttribute/ParameterFile.h>
#include <DiaObservation/Log/DiaLog.h>

#include <string>
#include <vector>

namespace CoW {

Dia::Core::StringCRC HydrologyPackParticipant::Kind() const { return Dia::Core::StringCRC("hydro"); }
Dia::Core::StringCRC HydrologyPackParticipant::PackFormat() const { return Dia::Core::StringCRC("draoi.hydro_params"); }
bool HydrologyPackParticipant::IsReady(uint32_t worldRevision) const { return mModule.IsReady(worldRevision); }

bool HydrologyPackParticipant::Apply(const Json::Value& rawPart, Draoi::HexWorld::AssetBundle::ApplyReport& report)
{
    if (!rawPart.isObject())
    {
        report.SetError("hydro part must be a parameter pack object");
        return false;
    }
    std::vector<std::string> warnings;
    Hydrology::ParamError err;
    if (!mModule.GetStage().ApplyPack(rawPart, &warnings, err))
    {
        const std::string why = std::string("hydro pack refused at '") + err.key + "': " + err.reason;
        DIA_LOG_WARNING(Hydrology::kLogChannel, "HYD: HydrologyPackParticipant: %s", why.c_str());
        report.SetError(why.c_str());
        return false;
    }
    for (const std::string& w : warnings) { report.AddWarning(w.c_str()); }
    return true;
}

Json::Value HydrologyPackParticipant::Capture() const
{
    Dia::Attribute::ParameterFile* file = mModule.GetStage().ParameterFile();
    return file != nullptr ? file->ToJson(Dia::Attribute::JsonShape::Diff) : Json::Value(Json::objectValue);
}

} // namespace CoW
