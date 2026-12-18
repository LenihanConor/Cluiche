// A5 hydrology-debug Task 20: the read-only copy of the committed hydrology arrays that the cell layers and the shared
// hex world view read from. SimPU only. The copy is taken at commit (CaptureFrom), so a reader never sees the working
// set; flooded (uint8) and passability (enum/uint8) are converted to float once, at capture.
#pragma once

#include <DraoiHexWorldHydrology/HydrologyTypes.h>

#include <cstdint>
#include <vector>

namespace Draoi { namespace HexWorld { namespace Hydrology { class HydrologySimulation; } } }

namespace CoW {
namespace Hydrology {

// The eight viewable fields, in the sidecar / view-config order.
enum class HydrologyField : uint8_t
{
    SoilMoisture, GroundWater, SurfaceWater, RiverFlow, Ice, Glacier, Flooded, Passability,
    Count
};
constexpr uint32_t kHydrologyFieldCount = static_cast<uint32_t>(HydrologyField::Count);

// The snake_case name used in the layer id (hydro.<name>) and the sidecar key.
const char* HydrologyFieldName(HydrologyField field);

class IHydrologyLayerSource
{
public:
    virtual ~IHydrologyLayerSource() {}
    // Cell count of the last capture; 0 before the first world is ready.
    virtual uint32_t CellCount() const = 0;
    // The captured array, CellCount() entries; null when CellCount() is 0.
    virtual const float* Field(HydrologyField field) const = 0;
    // Changes on a capture (commit, restore, new sim) and at no other time.
    virtual uint64_t Version() const = 0;
};

class HydrologyLayerSource : public IHydrologyLayerSource
{
public:
    // Copies the committed arrays (allocating only when the cell count changes) and bumps Version().
    void CaptureFrom(const Draoi::HexWorld::Hydrology::HydrologyFields& fields);
    // Same, but Version() becomes the given value (a caller that owns a commit counter).
    void CaptureFrom(const Draoi::HexWorld::Hydrology::HydrologyFields& fields, uint64_t version);
    void CaptureFrom(const Draoi::HexWorld::Hydrology::HydrologySimulation& sim);
    // Back to "no world": CellCount() 0, Version() bumps.
    void Clear();

    uint32_t CellCount() const override { return mCellCount; }
    const float* Field(HydrologyField field) const override;
    uint64_t Version() const override { return mVersion; }

private:
    void Copy(const Draoi::HexWorld::Hydrology::HydrologyFields& fields);

    uint32_t mCellCount = 0;
    uint64_t mVersion   = 1;
    std::vector<float> mData[kHydrologyFieldCount];
};

} // namespace Hydrology
} // namespace CoW
