#include "Modules/Weather/WeatherModule.h"   // first: pulls WorldGenerationModule.h before windows.h
#include "Modules/Weather/WeatherPackParticipant.h"

#include <DiaAttribute/ParameterFile.h>
#include <DiaObservation/Log/DiaLog.h>

#include <string>
#include <vector>

namespace CoW {

Dia::Core::StringCRC WeatherPackParticipant::Kind() const { return Dia::Core::StringCRC("weather"); }
Dia::Core::StringCRC WeatherPackParticipant::PackFormat() const { return Dia::Core::StringCRC("draoi.weather_params"); }
bool WeatherPackParticipant::IsReady(uint32_t worldRevision) const { return mModule.IsReady(worldRevision); }

bool WeatherPackParticipant::Apply(const Json::Value& rawPart, Draoi::HexWorld::AssetBundle::ApplyReport& report)
{
    if (!rawPart.isObject())
    {
        report.SetError("weather part must be a parameter pack object");
        return false;
    }
    std::vector<std::string> warnings;
    Weather::ParamError err;
    if (!mModule.GetStage().ApplyParameterPackNow(rawPart, &warnings, err))
    {
        const std::string why = std::string("weather pack refused at '") + err.key + "': " + err.reason;
        DIA_LOG_WARNING(Weather::kLogChannel, "WTH: WeatherPackParticipant: %s", why.c_str());
        report.SetError(why.c_str());
        return false;
    }
    for (const std::string& w : warnings) { report.AddWarning(w.c_str()); }
    return true;
}

Json::Value WeatherPackParticipant::Capture() const
{
    Dia::Attribute::ParameterFile* file = mModule.GetStage().ParameterFile();
    return file != nullptr ? file->ToJson(Dia::Attribute::JsonShape::Diff) : Json::Value(Json::objectValue);
}

} // namespace CoW
