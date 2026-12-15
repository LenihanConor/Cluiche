#include <World/Hydrology/HydrologySaveFields.h>

#include <DiaObservation/Log/DiaLog.h>
#include <Shared/CoWCalendar.h>

#include <cmath>
#include <cstdint>
#include <utility>
#include <vector>

namespace CoW {
namespace Hydrology {

namespace
{
    namespace HY = Draoi::HexWorld::Hydrology;
    using Draoi::HexWorld::SavedKind;
    using Draoi::HexWorld::SavedScope;
    constexpr const char* kLogChannel = "HYD";

    struct DeclTable
    {
        WorldStep::FieldDecl decls[kHydrologySaveFieldCount];
        DeclTable()
        {
            for (uint32_t i = 0; i < HY::kSavedCellFieldCount; ++i)
            {
                decls[i] = { HY::kSavedCellFields[i].name, HY::kSavedCellFields[i].kind, HY::kSavedCellFields[i].scope };
            }
            for (uint32_t i = 0; i < HY::kSavedBasinFieldCount; ++i)
            {
                const HY::SavedFieldInfo& f = HY::kSavedBasinFields[i];
                decls[HY::kSavedCellFieldCount + i] = { f.name, f.kind, f.scope };
            }
        }
    };

    // One saved array of a record, by decl index. Exactly one pointer is set, matching the decl kind.
    struct ArrayRef
    {
        Dia::Core::Containers::DynamicArray<float>*    f32 = nullptr;
        Dia::Core::Containers::DynamicArray<uint16_t>* u16 = nullptr;
        Dia::Core::Containers::DynamicArray<uint8_t>*  u8  = nullptr;
    };

    // Index order is kSavedCellFields then kSavedBasinFields (HydrologyTypes.h); the tests pin name -> array.
    ArrayRef RefOf(uint32_t i, HY::HydrologyFields& f, HY::BasinState& b)
    {
        ArrayRef r;
        switch (i)
        {
        case 0:  r.f32 = &f.surfaceWater;      break;
        case 1:  r.f32 = &f.soilMoisture;      break;
        case 2:  r.f32 = &f.groundWater;       break;
        case 3:  r.f32 = &f.riverStore;        break;
        case 4:  r.f32 = &f.riverFlow;         break;
        case 5:  r.f32 = &f.meanFlow;          break;
        case 6:  r.f32 = &f.ice;               break;
        case 7:  r.f32 = &f.glacier;           break;
        case 8:  r.u16 = &f.inundatedWeeks;    break;
        case 9:  r.u16 = &f.exposedWeeks;      break;
        case 10: r.u16 = &f.snowYears;         break;
        case 11: r.u16 = &f.lowFlowWeeks;      break;
        case 12: r.u16 = &f.glacierWeeks;      break;
        case 13: r.u16 = &f.glacierFreeWeeks;  break;
        case 14: r.u8  = &f.glacierEligible;   break;
        case 15: r.u8  = &f.flooded;           break;
        case 16: r.f32 = &b.volume;            break;
        case 17: r.f32 = &b.iceFraction;       break;
        default: break;
        }
        return r;
    }
    static_assert(HY::kSavedCellFieldCount == 16 && HY::kSavedBasinFieldCount == 2,
                  "HydrologySaveFields RefOf maps the saved lists by index; update it when a field is added");

    uint32_t SizeOf(const ArrayRef& r)
    {
        return r.f32 ? r.f32->Size() : r.u16 ? r.u16->Size() : r.u8 ? r.u8->Size() : 0u;
    }

    // Writes one array through the kit's float writer (u8/u16 values are exact in float).
    void WriteOne(Json::Value& root, const char* name, const ArrayRef& r)
    {
        const uint32_t n = SizeOf(r);
        if (r.f32)
        {
            Draoi::HexWorld::WriteArray(root, name, n == 0u ? nullptr : &(*r.f32)[0u], n);
            return;
        }
        std::vector<float> tmp(n);
        for (uint32_t c = 0; c < n; ++c) { tmp[c] = r.u16 ? static_cast<float>((*r.u16)[c]) : static_cast<float>((*r.u8)[c]); }
        Draoi::HexWorld::WriteArray(root, name, tmp.data(), n);
    }

    bool ReadOne(const Json::Value& root, const char* name, uint32_t n, const ArrayRef& r)
    {
        const Json::Value& arr = root[name];
        if (!arr.isArray() || arr.size() != n) { return false; }
        for (uint32_t c = 0; c < n; ++c)
        {
            if (!arr[c].isNumeric()) { return false; }
            const double v = arr[c].asDouble();
            if (r.f32)      { (*r.f32)[c] = static_cast<float>(v); }
            else if (r.u16) { (*r.u16)[c] = static_cast<uint16_t>(v); }
            else            { (*r.u8)[c]  = static_cast<uint8_t>(v); }
        }
        return true;
    }
}

const WorldStep::FieldDecl* HydrologySaveFieldDecls()
{
    static const DeclTable table;
    return table.decls;
}

WorldStep::RecordSpec HydrologySaveRecordSpec(const Draoi::HexWorld::SavedField (&fields)[kHydrologySaveFieldCount])
{
    WorldStep::RecordSpec spec;
    spec.fields = fields;
    spec.fieldCount = kHydrologySaveFieldCount;
    spec.caps.maxBasins = kHydrologyMaxBasins;
    spec.hasBiome = true;
    spec.pendingBiome = false;   // the hydrology biome is committed state, not part of a pending step's arrays
    return spec;
}

uint64_t ParseWorldContentHash(const std::string& text)
{
    if (text.size() != 16) { return 0; }
    uint64_t value = 0;
    for (const char c : text)
    {
        uint32_t digit;
        if (c >= '0' && c <= '9') { digit = static_cast<uint32_t>(c - '0'); }
        else if (c >= 'a' && c <= 'f') { digit = static_cast<uint32_t>(c - 'a') + 10u; }
        else if (c >= 'A' && c <= 'F') { digit = static_cast<uint32_t>(c - 'A') + 10u; }
        else { return 0; }
        value = (value << 4) | digit;
    }
    return value;
}

bool EncodeRecord(const HY::HydrologySimulation& sim, uint64_t paramsHash, uint64_t worldHash,
                  const Draoi::HexWorld::BiomeRegistry& registry, Json::Value& out)
{
    if (!sim.IsInitialised())
    {
        Draoi::HexWorld::WriteNotReady(out);
        return true;
    }
    const uint64_t week = sim.CommittedWeek();
    if (week > static_cast<uint64_t>(INT32_MAX) / kDaysPerWeek)
    {
        DIA_LOG_ERROR(kLogChannel, "HYD: hydrology save refused, week %llu overflows step_day",
                      static_cast<unsigned long long>(week));
        return false;
    }
    // A record over a cap would fail its own Validate at load, so it is never written.
    const uint32_t cellCount  = sim.Fields().CellCount();
    const uint32_t basinCount = sim.Basins().volume.Size();
    if (cellCount > Draoi::HexWorld::kMaxSaveCells)
    {
        DIA_LOG_ERROR(kLogChannel, "HYD: hydrology save refused, %u cells exceeds the cap of %u",
                      static_cast<unsigned>(cellCount), static_cast<unsigned>(Draoi::HexWorld::kMaxSaveCells));
        return false;
    }
    if (basinCount > kHydrologyMaxBasins)
    {
        DIA_LOG_ERROR(kLogChannel, "HYD: hydrology save refused, %u basins exceeds the cap of %u",
                      static_cast<unsigned>(basinCount), static_cast<unsigned>(kHydrologyMaxBasins));
        return false;
    }
    const HY::HydrologyTerrain& terrain = sim.Terrain();
    Draoi::HexWorld::SaveHeader header;
    header.width      = terrain.width;
    header.height     = terrain.height;
    header.cellCount  = sim.Fields().CellCount();
    header.stepDay    = static_cast<int32_t>(week * kDaysPerWeek);
    header.paramsHash = paramsHash;
    header.basinCount = sim.Basins().volume.Size();
    header.worldHash  = worldHash;
    Draoi::HexWorld::WriteHeader(out, header);

    // RefOf wants mutable state; the arrays are only read here.
    HY::HydrologyFields& fields = const_cast<HY::HydrologyFields&>(sim.Fields());
    HY::BasinState&      basins = const_cast<HY::BasinState&>(sim.Basins());
    const WorldStep::FieldDecl* decls = HydrologySaveFieldDecls();
    for (uint32_t i = 0; i < kHydrologySaveFieldCount; ++i) { WriteOne(out, decls[i].name, RefOf(i, fields, basins)); }
    Draoi::HexWorld::WriteBiomeCells(out, registry, terrain.biome.Size() == 0u ? nullptr : &terrain.biome[0u],
                                     terrain.biome.Size());
    return true;
}

bool DecodeRecord(const Json::Value& root, const WorldStep::RecordSpec& spec,
                  const Draoi::HexWorld::BiomeRegistry& registry, HydrologyRecord& out,
                  Draoi::HexWorld::SaveError& err)
{
    out = HydrologyRecord();
    if (!Draoi::HexWorld::Validate(root, spec.fields, spec.fieldCount, spec.caps, err))
    {
        return false;
    }
    if (!root["ready"].asBool())
    {
        return true;
    }

    const uint32_t cellCount  = root["cell_count"].asUInt();
    const uint32_t basinCount = root["basin_count"].asUInt();
    HydrologyRecord rec;
    rec.fields.Resize(cellCount);
    rec.basins.Resize(basinCount);
    const WorldStep::FieldDecl* decls = HydrologySaveFieldDecls();
    for (uint32_t i = 0; i < kHydrologySaveFieldCount; ++i)
    {
        const uint32_t n = decls[i].scope == SavedScope::PerBasin ? basinCount : cellCount;
        if (!ReadOne(root, decls[i].name, n, RefOf(i, rec.fields, rec.basins)))
        {
            err.field.SetText(decls[i].name);
            err.reason.SetText("array could not be read");
            return false;
        }
    }
    std::vector<Draoi::HexWorld::BiomeIndex> cells(cellCount);
    if (!Draoi::HexWorld::ReadBiomeCells(root, registry, cells.data(), cellCount, err))
    {
        return false;
    }
    rec.biomes.Reserve(cellCount);
    for (uint32_t i = 0; i < cellCount; ++i) { rec.biomes.Add(cells[i]); }

    rec.ready      = true;
    rec.width      = root["width"].asUInt();
    rec.height     = root["height"].asUInt();
    rec.paramsHash = root["params_hash"].asUInt64();
    rec.worldHash  = root["world_hash"].asUInt64();
    rec.week       = CoW::WeekOf(root["step_day"].asUInt64());
    out = std::move(rec);
    return true;
}

namespace
{
    struct DoubleTotal { const char* key; double HY::WaterTotals::* member; };
    struct CounterTotal { const char* key; uint32_t HY::WaterTotals::* member; };

    constexpr DoubleTotal kDoubleTotals[] = {
        { "in", &HY::WaterTotals::in },                         { "sea_out", &HY::WaterTotals::seaOut },
        { "et_out", &HY::WaterTotals::etOut },                  { "draw_out", &HY::WaterTotals::drawOut },
        { "draw_unmet", &HY::WaterTotals::drawUnmet },          { "basin_evap_out", &HY::WaterTotals::basinEvapOut },
        { "fixed_lake_makeup", &HY::WaterTotals::fixedLakeMakeup }, { "storage", &HY::WaterTotals::storage },
        { "error", &HY::WaterTotals::error },                   { "soil_store", &HY::WaterTotals::soilStore },
        { "ground_store", &HY::WaterTotals::groundStore },      { "surface_store", &HY::WaterTotals::surfaceStore },
        { "river_store", &HY::WaterTotals::riverStore },        { "basin_store", &HY::WaterTotals::basinStore },
        { "ice_store", &HY::WaterTotals::iceStore },            { "glacier_store", &HY::WaterTotals::glacierStore },
    };
    constexpr CounterTotal kCounterTotals[] = {
        { "flooded_cells", &HY::WaterTotals::floodedCells },   { "deep_cells", &HY::WaterTotals::deepCells },
        { "glacier_cells", &HY::WaterTotals::glacierCells },   { "largest_tree_nodes", &HY::WaterTotals::largestTreeNodes },
    };

    bool Fail(Draoi::HexWorld::SaveError& err, const char* field, const char* reason)
    {
        err.field.SetText(field);
        err.reason.SetText(reason);
        return false;
    }

    bool ReadTotals(const Json::Value& blob, HY::WaterTotals& out, Draoi::HexWorld::SaveError& err)
    {
        if (!blob.isMember("totals") || !blob["totals"].isObject()) { return Fail(err, "totals", "required object missing"); }
        const Json::Value& t = blob["totals"];
        HY::WaterTotals totals;
        for (const DoubleTotal& d : kDoubleTotals)
        {
            if (!t.isMember(d.key) || !t[d.key].isNumeric() || !std::isfinite(t[d.key].asDouble()))
            {
                return Fail(err, d.key, "totals value missing or not a finite number");
            }
            totals.*(d.member) = t[d.key].asDouble();
        }
        for (const CounterTotal& c : kCounterTotals)
        {
            if (!t.isMember(c.key) || !t[c.key].isUInt()) { return Fail(err, c.key, "totals counter missing or not an unsigned integer"); }
            totals.*(c.member) = t[c.key].asUInt();
        }
        out = totals;
        return true;
    }
}

void WritePendingFields(Json::Value& blob, const HY::HydrologySimulation& sim)
{
    // RefOf wants mutable state; the arrays are only read here.
    HY::HydrologyFields& fields = const_cast<HY::HydrologyFields&>(sim.WorkingFields());
    HY::BasinState&      basins = const_cast<HY::BasinState&>(sim.GetWorkingBasinState());
    const WorldStep::FieldDecl* decls = HydrologySaveFieldDecls();
    for (uint32_t i = 0; i < kHydrologySaveFieldCount; ++i) { WriteOne(blob, decls[i].name, RefOf(i, fields, basins)); }

    const HY::WaterTotals& totals = sim.GetWorkingTotals();
    Json::Value t(Json::objectValue);
    for (const DoubleTotal& d : kDoubleTotals) { t[d.key] = totals.*(d.member); }
    for (const CounterTotal& c : kCounterTotals) { t[c.key] = Json::UInt(totals.*(c.member)); }
    blob["totals"] = t;
}

bool ValidatePendingTotals(const Json::Value& blob, Draoi::HexWorld::SaveError& err)
{
    if (!blob.isObject() || !blob["valid"].isBool() || !blob["valid"].asBool()) { return true; }
    HY::WaterTotals scratch;
    return ReadTotals(blob, scratch, err);
}

bool DecodePending(const Json::Value& blob, const Json::Value* committed, const WorldStep::RecordSpec& spec,
                   HydrologyPending& out, Draoi::HexWorld::SaveError& err)
{
    out = HydrologyPending();
    if (!WorldStep::ValidatePendingBlob(blob, committed, spec, err)) { return false; }
    if (!blob["valid"].asBool()) { return true; }

    if (!blob.isMember("step_day") || !blob["step_day"].isUInt()) { return Fail(err, "step_day", "required unsigned integer missing"); }
    const uint32_t cellCount  = blob["cell_count"].asUInt();
    const uint32_t basinCount = (*committed)["basin_count"].asUInt();
    HydrologyPending p;
    p.fields.Resize(cellCount);
    p.basins.Resize(basinCount);
    const WorldStep::FieldDecl* decls = HydrologySaveFieldDecls();
    for (uint32_t i = 0; i < kHydrologySaveFieldCount; ++i)
    {
        const uint32_t n = decls[i].scope == SavedScope::PerBasin ? basinCount : cellCount;
        if (!ReadOne(blob, decls[i].name, n, RefOf(i, p.fields, p.basins))) { return Fail(err, decls[i].name, "array could not be read"); }
    }
    if (!ReadTotals(blob, p.totals, err)) { return false; }
    p.valid   = true;
    p.stepDay = blob["step_day"].asUInt();
    out = std::move(p);
    return true;
}

} // namespace Hydrology
} // namespace CoW
