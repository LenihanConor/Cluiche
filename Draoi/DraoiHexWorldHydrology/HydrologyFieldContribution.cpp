#include <DraoiHexWorldHydrology/HydrologyFieldContribution.h>
#include <DraoiHexWorldHydrology/HydrologySimulation.h>

namespace Draoi::HexWorld::Hydrology {

namespace
{
    using FloatArray = Dia::Core::Containers::DynamicArray<float>;
    using ByteArray  = Dia::Core::Containers::DynamicArray<uint8_t>;

    const HydrologySimulation* Sim(const void* ctx)
    {
        const HydrologySimulation* s = static_cast<const HydrologyFieldSource*>(ctx)->Simulation();
        return (s && s->IsInitialised()) ? s : nullptr;
    }

    template <FloatArray HydrologyFields::*Member>
    float ReadFloat(const void* ctx, uint32_t cell)
    {
        const HydrologySimulation* s = Sim(ctx);
        if (!s) { return 0.0f; }
        const FloatArray& a = s->Fields().*Member;
        return cell < a.Size() ? a[cell] : 0.0f;
    }

    template <ByteArray HydrologyFields::*Member>
    float ReadByteFloat(const void* ctx, uint32_t cell)
    {
        const HydrologySimulation* s = Sim(ctx);
        if (!s) { return 0.0f; }
        const ByteArray& a = s->Fields().*Member;
        return cell < a.Size() ? static_cast<float>(a[cell]) : 0.0f;
    }

    bool ReadFlooded(const void* ctx, uint32_t cell)
    {
        const HydrologySimulation* s = Sim(ctx);
        if (!s) { return false; }
        const ByteArray& a = s->Fields().flooded;
        return cell < a.Size() && a[cell] != 0;
    }

    float ReadFloodedFloat(const void* ctx, uint32_t cell) { return ReadFlooded(ctx, cell) ? 1.0f : 0.0f; }

    float ReadBasinKind(const void* ctx, uint32_t cell)
    {
        const HydrologySimulation* s = Sim(ctx);
        return s ? static_cast<float>(static_cast<uint8_t>(s->BasinKindOf(cell))) : 0.0f;
    }

    void Add(WorldCellFields& fields, const char* name, float (*getFloat)(const void*, uint32_t), bool (*getBool)(const void*, uint32_t), const void* ctx)
    {
        FieldReader r{};
        r.getFloat = getFloat;
        r.getBool  = getBool;
        r.ctx      = ctx;
        fields.Register(Dia::Core::StringCRC("hydro"), Dia::Core::StringCRC(name), r);
    }
}

void RegisterHydrologyFields(WorldCellFields& fields, HydrologyFieldSource& source)
{
    const void* ctx = &source;
    Add(fields, "surface_water", &ReadFloat<&HydrologyFields::surfaceWater>, nullptr, ctx);
    Add(fields, "soil_moisture", &ReadFloat<&HydrologyFields::soilMoisture>, nullptr, ctx);
    Add(fields, "ground_water",  &ReadFloat<&HydrologyFields::groundWater>,  nullptr, ctx);
    Add(fields, "river_flow",    &ReadFloat<&HydrologyFields::riverFlow>,    nullptr, ctx);
    Add(fields, "open_water",    &ReadFloat<&HydrologyFields::openWater>,    nullptr, ctx);
    Add(fields, "ice",           &ReadFloat<&HydrologyFields::ice>,          nullptr, ctx);
    Add(fields, "glacier",       &ReadFloat<&HydrologyFields::glacier>,      nullptr, ctx);
    Add(fields, "passability",   &ReadByteFloat<&HydrologyFields::passability>, nullptr, ctx);
    Add(fields, "flooded",       &ReadFloodedFloat, &ReadFlooded, ctx);
    Add(fields, "basin_kind",    &ReadBasinKind, nullptr, ctx);
}

} // namespace Draoi::HexWorld::Hydrology
