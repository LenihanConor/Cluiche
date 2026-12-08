#include "Modules/WorldGen/WorldGenTerrainBaker.h"

#include <DiaObservation/Log/DiaLog.h>

namespace CoW {

bool WorldGenTerrainBaker::HasAcceptedWorld() const
{
    return mModule.GetSession().Revision() > 0 && !mModule.GetSession().IsGenerating();
}

std::string WorldGenTerrainBaker::BakedIdOf(const std::string& path)
{
    const size_t slash = path.find_last_of("/\\");
    const std::string file = slash == std::string::npos ? path : path.substr(slash + 1);
    return file.substr(0, file.find('.'));
}

bool WorldGenTerrainBaker::Bake(const std::string& absolutePath, std::string& error)
{
    const Json::Value r = mModule.ExportWorldFileToPath(absolutePath);
    if (!r.isObject() || !r.isMember("success") || !r["success"].asBool())
    {
        error = r.isObject() && r["error"].isString() ? r["error"].asString() : std::string("world export failed");
        DIA_LOG_WARNING("WGEN", "WorldGenTerrainBaker: bake to %s failed: %s", absolutePath.c_str(), error.c_str());
        return false;
    }
    mModule.MarkTerrainBaked(BakedIdOf(absolutePath));
    return true;
}

} // namespace CoW
