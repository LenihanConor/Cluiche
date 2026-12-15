#include "World/Weather/WeatherModule.h"   // first: pulls WorldGenerationModule.h (RandomStream.h) before windows.h
#include "World/Hydrology/HydrologyModule.h"
#include "World/WorldGen/WorldGenerationModule.h"
#include "World/AssetBundle/ParticipantProviders.h"

namespace CoW {

IWorldAssetParticipantProvider* ParticipantProviderOf(Dia::ApplicationFlow::Module* module)
{
    if (module == nullptr) return nullptr;
    const Dia::Core::StringCRC& type = module->GetTypeId();
    if (type == WorldGenerationModule::kTypeId) return static_cast<WorldGenerationModule*>(module);
    if (type == WeatherModule::kTypeId) return static_cast<WeatherModule*>(module);
    if (type == HydrologyModule::kTypeId) return static_cast<HydrologyModule*>(module);
    return nullptr;
}

WorldGenerationModule* AsWorldGeneration(Dia::ApplicationFlow::Module* module)
{
    return (module != nullptr && module->GetTypeId() == WorldGenerationModule::kTypeId)
        ? static_cast<WorldGenerationModule*>(module) : nullptr;
}

} // namespace CoW
