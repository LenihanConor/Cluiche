#include <DraoiHexWorldWeather/WeatherInfluence.h>
#include <DraoiHexWorldWeather/WeatherTypes.h>

#include <DraoiHexWorldWeather/InfluenceKindCatalogue.h>
#include <DraoiHexWorldWeather/WeatherParameters.h>

#include <DiaGeometry2D/Grid/HexTopology.h>

#include <algorithm>
#include <cmath>
#include <vector>

namespace Draoi {
namespace HexWorld {
namespace Weather {

const char* InfluenceRejectReasonName(InfluenceRejectReason reason)
{
    switch (reason)
    {
    case InfluenceRejectReason::None:              return "None";
    case InfluenceRejectReason::NotReady:          return "NotReady";
    case InfluenceRejectReason::BadKind:           return "BadKind";
    case InfluenceRejectReason::BadStrength:       return "BadStrength";
    case InfluenceRejectReason::BadLifetime:       return "BadLifetime";
    case InfluenceRejectReason::EmptyRegion:       return "EmptyRegion";
    case InfluenceRejectReason::CellOutOfRange:    return "CellOutOfRange";
    case InfluenceRejectReason::RadiusTooLarge:    return "RadiusTooLarge";
    case InfluenceRejectReason::FalloffOnCellSet:  return "FalloffOnCellSet";
    case InfluenceRejectReason::RegionStorageFull: return "RegionStorageFull";
    case InfluenceRejectReason::ActiveCapReached:  return "ActiveCapReached";
    }
    return "Unknown";
}

namespace
{
    uint32_t NonNeg(int32_t v) { return v > 0 ? static_cast<uint32_t>(v) : 0u; }
}

InfluenceRules RulesFrom(const WeatherParameters& p)
{
    InfluenceRules r;
    r.maxStrength         = p.influenceMaxStrength;
    r.maxLifetimeWeeks    = NonNeg(p.influenceMaxLifetimeWeeks);
    r.maxActive           = NonNeg(p.influenceMaxActive);
    r.maxDeltaPressure    = p.influenceMaxDeltaPressure;
    r.maxDeltaMoisture    = p.influenceMaxDeltaMoisture;
    r.maxDeltaTemperature = p.influenceMaxDeltaTemperature;
    r.capWater            = p.influenceCapWater;
    r.maxRadius           = NonNeg(p.influenceMaxRadius);
    r.maxSetCells         = NonNeg(p.influenceMaxSetCells);
    r.groundWaterFactor   = p.influenceGroundWaterFactor;
    r.pressureAnomalyMax  = p.pressureAnomalyMax;
    return r;
}

// ---------------------------------------------------------------------------------------------------------------
// Region and snapshot value semantics (DynamicArray assignment truncates to the destination capacity)
// ---------------------------------------------------------------------------------------------------------------
void InfluenceRegion::CopyFrom(const InfluenceRegion& o)
{
    isCircle = o.isCircle;
    centre = o.centre;
    radius = o.radius;
    cells.RemoveAll();
    const uint32_t n = o.cells.Size();
    if (n > cells.Capacity()) { cells.Reserve(n); }
    for (uint32_t i = 0; i < n; ++i) { cells.Add(o.cells[i]); }
}

void InfluenceSnapshot::Reset(uint32_t entryCapacity, uint32_t cellCapacity)
{
    mEntries.RemoveAll();
    mCells.RemoveAll();
    if (entryCapacity > mEntries.Capacity()) { mEntries.Reserve(entryCapacity); }
    if (cellCapacity > mCells.Capacity()) { mCells.Reserve(cellCapacity); }
}

void InfluenceSnapshot::CopyFrom(const InfluenceSnapshot& o)
{
    Reset(o.mEntries.Size(), o.mCells.Size());
    for (uint32_t i = 0; i < o.mEntries.Size(); ++i) { mEntries.Add(o.mEntries[i]); }
    for (uint32_t i = 0; i < o.mCells.Size(); ++i) { mCells.Add(o.mCells[i]); }
}

// ---------------------------------------------------------------------------------------------------------------
// InfluenceBook
// ---------------------------------------------------------------------------------------------------------------
InfluenceBook::InfluenceBook()
    : mEntries(kMaxEntries)
    , mPool(kMaxPooledCells)
{
    mPool.FillDefault();   // used as a raw arena indexed up to mPoolUsed
}

InfluenceResult InfluenceBook::Add(const InfluenceDesc& desc, uint32_t addedDay, const InfluenceRules& rules,
                                   const InfluenceKindCatalogue& catalogue, uint32_t cellCount, bool ready)
{
    InfluenceResult result;
    auto reject = [&result](InfluenceRejectReason r) { result.reason = r; return result; };

    if (!ready) { return reject(InfluenceRejectReason::NotReady); }

    const InfluenceKindRow* row = catalogue.Find(desc.kind);
    if (row == nullptr) { return reject(InfluenceRejectReason::BadKind); }

    if (!std::isfinite(desc.strength) || desc.strength <= 0.0f || desc.strength > rules.maxStrength)
    {
        return reject(InfluenceRejectReason::BadStrength);
    }
    if (desc.lifetimeWeeks == 0 || desc.lifetimeWeeks > rules.maxLifetimeWeeks)
    {
        return reject(InfluenceRejectReason::BadLifetime);
    }

    std::vector<uint32_t> sorted;   // de-duplicated set; stays empty for a circle
    if (desc.region.isCircle)
    {
        if (desc.region.centre >= cellCount) { return reject(InfluenceRejectReason::CellOutOfRange); }
        if (desc.region.radius > rules.maxRadius) { return reject(InfluenceRejectReason::RadiusTooLarge); }
    }
    else
    {
        const uint32_t n = desc.region.cells.Size();
        if (n == 0) { return reject(InfluenceRejectReason::EmptyRegion); }
        sorted.reserve(n);
        for (uint32_t i = 0; i < n; ++i)
        {
            if (desc.region.cells[i] >= cellCount) { return reject(InfluenceRejectReason::CellOutOfRange); }
            sorted.push_back(desc.region.cells[i]);
        }
        if (desc.falloff != InfluenceFalloff::None) { return reject(InfluenceRejectReason::FalloffOnCellSet); }
        std::sort(sorted.begin(), sorted.end());
        sorted.erase(std::unique(sorted.begin(), sorted.end()), sorted.end());
        const uint64_t total = static_cast<uint64_t>(mPoolUsed) + sorted.size();
        const uint64_t limit = std::min<uint64_t>(rules.maxSetCells, kMaxPooledCells);
        if (total > limit) { return reject(InfluenceRejectReason::RegionStorageFull); }
    }

    if (mEntries.Size() >= std::min<uint32_t>(rules.maxActive, kMaxEntries))
    {
        return reject(InfluenceRejectReason::ActiveCapReached);
    }

    // All checks passed: mutate.
    Entry e;
    e.id = mNextId++;
    e.kind = desc.kind;
    e.source = desc.source;
    e.mode = row->mode;
    e.pressure = row->pressure;
    e.temperature = row->temperature;
    e.moisture = row->moisture;
    e.water = row->water;
    e.isCircle = desc.region.isCircle;
    e.centre = desc.region.centre;
    e.radius = desc.region.radius;
    e.cellsBegin = mPoolUsed;
    e.cellsCount = static_cast<uint32_t>(sorted.size());
    e.strength = desc.strength;
    e.lifetimeWeeks = desc.lifetimeWeeks;
    e.falloff = desc.falloff;
    e.addedDay = addedDay;
    for (uint32_t i = 0; i < e.cellsCount; ++i) { mPool[mPoolUsed + i] = sorted[i]; }
    mPoolUsed += e.cellsCount;
    mEntries.Add(e);
    ++mRevision;

    result.id = e.id;
    return result;
}

void InfluenceBook::RemoveAtIndex(uint32_t index)
{
    const uint32_t begin = mEntries[index].cellsBegin;
    const uint32_t n = mEntries[index].cellsCount;
    if (n > 0)
    {
        for (uint32_t i = begin + n; i < mPoolUsed; ++i) { mPool[i - n] = mPool[i]; }
        mPoolUsed -= n;
        for (uint32_t j = index + 1; j < mEntries.Size(); ++j) { mEntries[j].cellsBegin -= n; }
    }
    mEntries.RemoveAt(index);
}

bool InfluenceBook::Remove(InfluenceId id)
{
    for (uint32_t i = 0; i < mEntries.Size(); ++i)
    {
        if (mEntries[i].id == id)
        {
            RemoveAtIndex(i);
            ++mRevision;
            return true;
        }
    }
    return false;
}

uint32_t InfluenceBook::RemoveBySource(Dia::Core::StringCRC system)
{
    uint32_t removed = 0;
    for (uint32_t i = mEntries.Size(); i > 0; --i)
    {
        if (mEntries[i - 1].source.system == system)
        {
            RemoveAtIndex(i - 1);
            ++removed;
        }
    }
    if (removed > 0) { ++mRevision; }
    return removed;
}

void InfluenceBook::LatchInto(InfluenceSnapshot& out)
{
    out.Reset(mEntries.Size(), mPoolUsed);
    for (uint32_t i = 0; i < mEntries.Size(); ++i)
    {
        Entry& e = mEntries[i];
        e.inFlight = true;

        InfluenceSnapshotEntry s;
        s.id = e.id;
        s.kind = e.kind;
        s.mode = e.mode;
        s.pressure = e.pressure;
        s.temperature = e.temperature;
        s.moisture = e.moisture;
        s.water = e.water;
        s.isCircle = e.isCircle;
        s.centre = e.centre;
        s.radius = e.radius;
        s.cellsBegin = out.CellCount();
        s.cellsCount = e.cellsCount;
        s.strength = e.strength;
        s.falloff = e.falloff;
        s.firesImpulse = (e.mode == InfluenceMode::Impulse) && e.weeksApplied == 0;
        for (uint32_t c = 0; c < e.cellsCount; ++c) { out.AddCell(mPool[e.cellsBegin + c]); }
        out.AddEntry(s);
    }
    ++mRevision;
}

InfluenceSnapshot InfluenceBook::Latch()
{
    InfluenceSnapshot snapshot;
    LatchInto(snapshot);
    return snapshot;
}

void InfluenceBook::Age(uint32_t commitDay, Dia::Core::Containers::DynamicArray<InfluenceInfo>* expired)
{
    for (uint32_t i = 0; i < mEntries.Size(); ++i)
    {
        Entry& e = mEntries[i];
        if (!e.inFlight) { continue; }
        ++e.weeksApplied;
        if (e.weeksApplied == 1) { e.landedDay = commitDay; }
        e.inFlight = false;
    }
    for (uint32_t i = mEntries.Size(); i > 0; --i)
    {
        const Entry& e = mEntries[i - 1];
        if (e.weeksApplied < e.lifetimeWeeks) { continue; }
        if (expired != nullptr)
        {
            InfluenceInfo info;
            info.id = e.id;
            info.desc.kind = e.kind;
            info.desc.source = e.source;
            info.desc.lifetimeWeeks = e.lifetimeWeeks;
            info.weeksApplied = e.weeksApplied;
            if (expired->Size() >= expired->Capacity()) { expired->Reserve(expired->Size() + 4); }
            expired->Add(info);
        }
        RemoveAtIndex(i - 1);
    }
    ++mRevision;
}

void InfluenceBook::Clear()
{
    mEntries.RemoveAll();
    mPoolUsed = 0;
    mNextId = 1;
    ++mRevision;
}

bool InfluenceBook::Restore(const InfluenceBookState& state)
{
    uint64_t totalCells = 0;
    for (uint32_t i = 0; i < state.items.Size(); ++i)
    {
        totalCells += state.items[i].desc.region.isCircle ? 0u : state.items[i].desc.region.cells.Size();
    }
    if (state.items.Size() > kMaxEntries || totalCells > kMaxPooledCells) { return false; }

    mEntries.RemoveAll();
    mPoolUsed = 0;
    for (uint32_t i = 0; i < state.items.Size(); ++i)
    {
        const InfluenceSavedItem& it = state.items[i];
        Entry e;
        e.id = it.id;
        e.kind = it.desc.kind;
        e.source = it.desc.source;
        e.mode = it.mode;
        e.pressure = it.pressure;
        e.temperature = it.temperature;
        e.moisture = it.moisture;
        e.water = it.water;
        e.isCircle = it.desc.region.isCircle;
        e.centre = it.desc.region.centre;
        e.radius = it.desc.region.radius;
        e.cellsBegin = mPoolUsed;
        e.cellsCount = e.isCircle ? 0u : it.desc.region.cells.Size();
        e.strength = it.desc.strength;
        e.lifetimeWeeks = it.desc.lifetimeWeeks;
        e.falloff = it.desc.falloff;
        e.addedDay = it.addedDay;
        e.weeksApplied = it.weeksApplied;
        e.landedDay = kNotLanded;
        e.inFlight = it.inFlight;
        for (uint32_t c = 0; c < e.cellsCount; ++c) { mPool[mPoolUsed + c] = it.desc.region.cells[c]; }
        mPoolUsed += e.cellsCount;
        mEntries.Add(e);
    }
    mNextId = state.nextId;
    ++mRevision;
    return true;
}

void InfluenceBook::List(Dia::Core::Containers::DynamicArray<InfluenceInfo>& out) const
{
    out.RemoveAll();
    if (mEntries.Size() > out.Capacity()) { out.Reserve(mEntries.Size()); }
    for (uint32_t i = 0; i < mEntries.Size(); ++i)
    {
        const Entry& e = mEntries[i];
        InfluenceInfo info;
        info.id = e.id;
        info.desc.kind = e.kind;
        info.desc.source = e.source;
        info.desc.region.isCircle = e.isCircle;
        info.desc.region.centre = e.centre;
        info.desc.region.radius = e.radius;
        if (e.cellsCount > 0) { info.desc.region.cells.Reserve(e.cellsCount); }
        for (uint32_t c = 0; c < e.cellsCount; ++c) { info.desc.region.cells.Add(mPool[e.cellsBegin + c]); }
        info.desc.strength = e.strength;
        info.desc.lifetimeWeeks = e.lifetimeWeeks;
        info.desc.falloff = e.falloff;
        info.addedDay = e.addedDay;
        info.weeksApplied = e.weeksApplied;
        info.weeksRemaining = e.lifetimeWeeks - e.weeksApplied;
        info.landedDay = e.landedDay;
        info.state = e.inFlight ? InfluenceState::InFlight
                   : (e.weeksApplied == 0 ? InfluenceState::Pending : InfluenceState::Active);
        out.Add(info);
    }
}

namespace
{
    // The one weight core. Only + - * and one divide by the integer (radius + 1); no trig.
    float WeightCore(bool isCircle, uint32_t centre, uint16_t radius, const uint32_t* cells, uint32_t cellCount,
                     float strength, InfluenceFalloff falloff, uint32_t cell, uint32_t width, uint32_t height)
    {
        if (cell >= width * height) { return 0.0f; }
        if (!isCircle)
        {
            uint32_t lo = 0, hi = cellCount;
            while (lo < hi)
            {
                const uint32_t mid = lo + (hi - lo) / 2;
                if (cells[mid] < cell) { lo = mid + 1; } else { hi = mid; }
            }
            return (lo < cellCount && cells[lo] == cell) ? strength : 0.0f;
        }
        if (centre >= width * height) { return 0.0f; }
        const Dia::Geometry2D::HexTopology topo(static_cast<int>(width), static_cast<int>(height));
        const uint32_t d = Dia::Geometry2D::HexTopology::Distance(topo.ToCoord(centre), topo.ToCoord(cell));
        if (d > radius) { return 0.0f; }
        const float t = static_cast<float>(d) / static_cast<float>(radius + 1u);
        float f = 1.0f;
        if (falloff == InfluenceFalloff::Linear) { f = 1.0f - t; }
        else if (falloff == InfluenceFalloff::Smooth) { f = 1.0f - t * t * (3.0f - 2.0f * t); }
        return strength * f;
    }
}

float InfluenceWeight(const InfluenceDesc& desc, uint32_t cell, uint32_t width, uint32_t height)
{
    const uint32_t n = desc.region.cells.Size();
    return WeightCore(desc.region.isCircle, desc.region.centre, desc.region.radius, n == 0 ? nullptr : &desc.region.cells[0], n,
                      desc.strength, desc.falloff, cell, width, height);
}

float InfluenceEntryWeight(const InfluenceSnapshotEntry& e, const uint32_t* cellPool, uint32_t cell, uint32_t width, uint32_t height)
{
    return WeightCore(e.isCircle, e.centre, e.radius, cellPool, e.cellsCount, e.strength, e.falloff, cell, width, height);
}

bool FillGroundWaterInfluence(const WeatherHandoff& handoff, float groundWaterFactor, bool anyActive,
                              Dia::Core::Containers::DynamicArray<float>& out)
{
    if (!anyActive) return false;
    const uint32_t n = handoff.influenceWater.Size();
    if (out.Size() != n)
    {
        out.RemoveAll();
        out.Reserve(n);
        for (uint32_t i = 0; i < n; ++i) out.Add(0.0f);
    }
    for (uint32_t c = 0; c < n; ++c) out[c] = handoff.influenceWater[c] * groundWaterFactor;
    return true;
}

} // namespace Weather
} // namespace HexWorld
} // namespace Draoi
