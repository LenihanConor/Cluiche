#include <World/Hydrology/Debug/HydrologyLayerSource.h>

#include <DiaObservation/Profile/DiaProfile.h>
#include <DraoiHexWorldHydrology/HydrologySimulation.h>

namespace CoW {
namespace Hydrology {

using Draoi::HexWorld::Hydrology::HydrologyFields;

const char* HydrologyFieldName(HydrologyField field)
{
    switch (field)
    {
    case HydrologyField::SoilMoisture:  return "soil_moisture";
    case HydrologyField::GroundWater:   return "ground_water";
    case HydrologyField::SurfaceWater:  return "surface_water";
    case HydrologyField::RiverFlow:     return "river_flow";
    case HydrologyField::Ice:           return "ice";
    case HydrologyField::Glacier:       return "glacier";
    case HydrologyField::Flooded:       return "flooded";
    case HydrologyField::Passability:   return "passability";
    default:                            return "";
    }
}

void HydrologyLayerSource::Copy(const HydrologyFields& f)
{
    DIA_PROFILE_SCOPE("HydrologyLayerSource::CaptureFrom", Dia::Observation::Profile::Category::kNone);
    const uint32_t n = f.CellCount();
    const Dia::Core::Containers::DynamicArray<float>* floats[6] = {
        &f.soilMoisture, &f.groundWater, &f.surfaceWater, &f.riverFlow, &f.ice, &f.glacier };
    for (uint32_t k = 0; k < 6; ++k)
    {
        mData[k].assign(n, 0.0f);
        const uint32_t have = floats[k]->Size();
        for (uint32_t i = 0; i < n && i < have; ++i) { mData[k][i] = (*floats[k])[i]; }
    }
    const uint32_t fl = static_cast<uint32_t>(HydrologyField::Flooded);
    const uint32_t pa = static_cast<uint32_t>(HydrologyField::Passability);
    mData[fl].assign(n, 0.0f);
    mData[pa].assign(n, 0.0f);
    for (uint32_t i = 0; i < n && i < f.flooded.Size(); ++i)     { mData[fl][i] = static_cast<float>(f.flooded[i]); }
    for (uint32_t i = 0; i < n && i < f.passability.Size(); ++i) { mData[pa][i] = static_cast<float>(f.passability[i]); }
    mCellCount = n;
}

void HydrologyLayerSource::CaptureFrom(const HydrologyFields& fields)
{
    Copy(fields);
    ++mVersion;
}

void HydrologyLayerSource::CaptureFrom(const HydrologyFields& fields, uint64_t version)
{
    Copy(fields);
    mVersion = version;
}

void HydrologyLayerSource::CaptureFrom(const Draoi::HexWorld::Hydrology::HydrologySimulation& sim)
{
    CaptureFrom(sim.Fields());
}

void HydrologyLayerSource::Clear()
{
    for (auto& v : mData) { v.clear(); }
    mCellCount = 0;
    ++mVersion;
}

const float* HydrologyLayerSource::Field(HydrologyField field) const
{
    const uint32_t i = static_cast<uint32_t>(field);
    if (i >= kHydrologyFieldCount || mCellCount == 0) { return nullptr; }
    return mData[i].data();
}

} // namespace Hydrology
} // namespace CoW
