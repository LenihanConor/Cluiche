#include <DraoiHexWorldHydrology/HydrologyParameters.h>

namespace Draoi {
namespace HexWorld {
namespace Hydrology {

static_assert(sizeof(HydrologyParameters::soilCapacity) == BiomeRegistry::kMaxBiomes * sizeof(float),
              "per-biome columns must hold every registry biome");
static_assert(sizeof(HydrologyParameters::soilCapacity) == sizeof(HydrologyParameters::infilRate) &&
              sizeof(HydrologyParameters::soilCapacity) == sizeof(HydrologyParameters::vegFactor),
              "per-biome columns share one capacity");

} // namespace Hydrology
} // namespace HexWorld
} // namespace Draoi
