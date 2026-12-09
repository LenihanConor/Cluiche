#pragma once
#include <Shared/HexWorldAssetBundle/IWorldAssetParticipantProvider.h>

namespace Dia::ApplicationFlow { class Module; }

namespace CoW {

class WorldGenerationModule;

// The module types that provide world-asset participants, matched by Module::GetTypeId() and static_cast. CoW.exe is
// built WITHOUT RTTI (CoW.vcxproj RuntimeTypeInfo=false; CoWTests has it on), so dynamic_cast on a module compiles
// but throws std::__non_rtti_object in the game. Add a row here when a new module implements the provider interface.
// Null for null, or for a module type that is not a provider.
IWorldAssetParticipantProvider* ParticipantProviderOf(Dia::ApplicationFlow::Module* module);

// The module as World Generation when its type is WorldGenerationModule, else null. Same no-RTTI rule.
WorldGenerationModule* AsWorldGeneration(Dia::ApplicationFlow::Module* module);

} // namespace CoW
