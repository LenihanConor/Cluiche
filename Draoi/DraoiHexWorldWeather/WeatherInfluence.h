#pragma once
// A4 weather influence: per-cell influence state from passes, committed on step completion.
// Spec: docs/specs/applications/cow/systems/draoihexworldweather/weather-influence.md

#include <DiaCore/Containers/Arrays/DynamicArray.h>
#include <DiaCore/CRC/StringCRC.h>

#include <cstdint>

namespace Draoi {
namespace HexWorld {
namespace Weather {

struct WeatherParameters;

enum class InfluenceFalloff : uint8_t { None, Linear, Smooth };

enum class InfluenceMode : uint8_t { Impulse, Sustained };

class InfluenceKindCatalogue;

enum class InfluenceRejectReason : uint8_t
{
    None, NotReady, BadKind, BadStrength, BadLifetime, EmptyRegion, CellOutOfRange, RadiusTooLarge,
    FalloffOnCellSet, RegionStorageFull, ActiveCapReached
};

enum class InfluenceState : uint8_t { Pending, InFlight, Active };

using InfluenceId = uint32_t;
constexpr uint32_t kNotLanded = 0xFFFFFFFFu;

struct InfluenceSource
{
    Dia::Core::StringCRC system;
    uint32_t             entity = 0;
};

struct InfluenceRegion
{
    bool                          isCircle = true;
    uint32_t                      centre = 0;
    uint16_t                      radius = 0;
    Dia::Core::Containers::DynamicArray<uint32_t> cells;

    InfluenceRegion() = default;
    // Deep copy: DynamicArray assignment truncates to the destination capacity, so copy by hand.
    InfluenceRegion(const InfluenceRegion& o) { CopyFrom(o); }
    InfluenceRegion& operator=(const InfluenceRegion& o) { if (this != &o) { CopyFrom(o); } return *this; }

private:
    void CopyFrom(const InfluenceRegion& o);
};

struct InfluenceDesc
{
    Dia::Core::StringCRC kind;   // catalogue id: kinds are data, not an enum
    InfluenceSource      source;
    InfluenceRegion      region;
    float                strength = 0.0f;
    uint16_t             lifetimeWeeks = 0;
    InfluenceFalloff     falloff = InfluenceFalloff::Smooth;
};

struct InfluenceResult
{
    InfluenceId           id = 0;
    InfluenceRejectReason reason = InfluenceRejectReason::None;
    bool Ok() const { return reason == InfluenceRejectReason::None; }
};

struct InfluenceInfo
{
    InfluenceId    id = 0;
    InfluenceDesc  desc;
    uint32_t       addedDay = 0;
    uint32_t       weeksApplied = 0;
    uint32_t       weeksRemaining = 0;
    InfluenceState state = InfluenceState::Pending;
    uint32_t       landedDay = kNotLanded;
};

// POD entry of a latched snapshot: the kind row's numbers are copied at Add time, so a later catalogue reload
// cannot change an in-flight step. Cells live in the snapshot-owned pool at [cellsBegin, cellsBegin + cellsCount).
struct InfluenceSnapshotEntry
{
    InfluenceId          id = 0;
    Dia::Core::StringCRC kind;
    InfluenceMode        mode = InfluenceMode::Impulse;
    float                pressure = 0.0f;
    float                temperature = 0.0f;
    float                moisture = 0.0f;
    float                water = 0.0f;
    bool                 isCircle = true;
    uint32_t             centre = 0;
    uint16_t             radius = 0;
    uint32_t             cellsBegin = 0;
    uint32_t             cellsCount = 0;
    float                strength = 0.0f;
    InfluenceFalloff     falloff = InfluenceFalloff::Smooth;
    bool                 firesImpulse = false;   // impulse kind and weeksApplied == 0 at latch time
};

// Value-type copy of the book as of one Latch. Entries are in ascending id order.
class InfluenceSnapshot
{
public:
    InfluenceSnapshot() {}
    InfluenceSnapshot(const InfluenceSnapshot& o) { CopyFrom(o); }
    InfluenceSnapshot& operator=(const InfluenceSnapshot& o) { if (this != &o) { CopyFrom(o); } return *this; }

    bool                          IsEmpty() const { return mEntries.Size() == 0; }
    uint32_t                      Count() const { return mEntries.Size(); }
    const InfluenceSnapshotEntry& Entry(uint32_t i) const { return mEntries[i]; }
    const uint32_t*               Cells(const InfluenceSnapshotEntry& e) const { return e.cellsCount == 0 ? nullptr : &mCells[e.cellsBegin]; }
    uint32_t                      CellCount() const { return mCells.Size(); }

    // Empties the snapshot, growing storage only if it is too small (no allocation otherwise).
    void Reset(uint32_t entryCapacity, uint32_t cellCapacity);
    void AddEntry(const InfluenceSnapshotEntry& e) { mEntries.Add(e); }
    void AddCell(uint32_t c) { mCells.Add(c); }

private:
    void CopyFrom(const InfluenceSnapshot& o);

    Dia::Core::Containers::DynamicArray<InfluenceSnapshotEntry> mEntries;
    Dia::Core::Containers::DynamicArray<uint32_t>               mCells;
};

const char* InfluenceRejectReasonName(InfluenceRejectReason reason);

// Caps from the sidecar (GDD section 14), copied out of WeatherParameters once per step.
struct InfluenceRules
{
    float    maxStrength = 0.0f;
    uint32_t maxLifetimeWeeks = 0;
    uint32_t maxActive = 0;
    float    maxDeltaPressure = 0.0f;
    float    maxDeltaMoisture = 0.0f;
    float    maxDeltaTemperature = 0.0f;
    float    capWater = 0.0f;
    uint32_t maxRadius = 0;
    uint32_t maxSetCells = 0;
    float    groundWaterFactor = 0.0f;
    float    pressureAnomalyMax = 0.0f;
};

// One restored item: the saved fields plus the kind row's numbers resolved at decode time (the book copies them at Add).
struct InfluenceSavedItem
{
    InfluenceId   id = 0;
    InfluenceDesc desc;
    uint32_t      addedDay = 0;
    uint32_t      weeksApplied = 0;
    bool          inFlight = false;
    InfluenceMode mode = InfluenceMode::Impulse;
    float         pressure = 0.0f, temperature = 0.0f, moisture = 0.0f, water = 0.0f;
};

// Scratch state a save decode fills; InfluenceBook::Restore copies it in. Items are in ascending id order.
struct InfluenceBookState
{
    InfluenceBookState() = default;
    InfluenceBookState(const InfluenceBookState&) = delete;
    InfluenceBookState& operator=(const InfluenceBookState&) = delete;

    InfluenceId                                             nextId = 1;
    Dia::Core::Containers::DynamicArray<InfluenceSavedItem> items;
};

// The influence book: every live influence, in ascending id order. Holds no pointer to rules or catalogue; both are
// passed on each Add so a parameter reload changes the next call only. Fixed storage allocated at construction.
class InfluenceBook
{
public:
    static constexpr uint32_t kMaxEntries = 256;
    static constexpr uint32_t kMaxPooledCells = 65536;

    InfluenceBook();
    InfluenceBook(const InfluenceBook&) = delete;
    InfluenceBook& operator=(const InfluenceBook&) = delete;

    // Validates everything first; a rejected call changes nothing (not the id counter, not the revision).
    InfluenceResult Add(const InfluenceDesc& desc, uint32_t addedDay, const InfluenceRules& rules,
                        const InfluenceKindCatalogue& catalogue, uint32_t cellCount, bool ready);
    bool     Remove(InfluenceId id);
    uint32_t RemoveBySource(Dia::Core::StringCRC system);

    // Marks every live entry in flight and returns a copy; LatchInto reuses the storage of `out`.
    InfluenceSnapshot Latch();
    void              LatchInto(InfluenceSnapshot& out);
    // Each in-flight entry lands one more week; entries that reach their lifetime are deleted.
    // `expired` (optional) receives one InfluenceInfo (id, kind, source, lifetime) per entry this call deleted.
    void              Age(uint32_t commitDay, Dia::Core::Containers::DynamicArray<InfluenceInfo>* expired = nullptr);
    void              Clear();
    // Replaces the whole book from a decoded state (in-flight items stay in flight; landedDay is not saved so it
    // becomes kNotLanded). Returns false and changes nothing if the state exceeds the fixed storage.
    bool              Restore(const InfluenceBookState& state);

    // Replaces the contents of `out` with one InfluenceInfo per live entry (ascending id).
    void     List(Dia::Core::Containers::DynamicArray<InfluenceInfo>& out) const;
    uint32_t Count() const { return mEntries.Size(); }
    uint32_t PooledCells() const { return mPoolUsed; }
    uint32_t Revision() const { return mRevision; }
    InfluenceId NextId() const { return mNextId; }

private:
    struct Entry
    {
        InfluenceId          id = 0;
        Dia::Core::StringCRC kind;
        InfluenceSource      source;
        InfluenceMode        mode = InfluenceMode::Impulse;
        float                pressure = 0.0f, temperature = 0.0f, moisture = 0.0f, water = 0.0f;
        bool                 isCircle = true;
        uint32_t             centre = 0;
        uint16_t             radius = 0;
        uint32_t             cellsBegin = 0;
        uint32_t             cellsCount = 0;
        float                strength = 0.0f;
        uint16_t             lifetimeWeeks = 0;
        InfluenceFalloff     falloff = InfluenceFalloff::Smooth;
        uint32_t             addedDay = 0;
        uint32_t             weeksApplied = 0;
        uint32_t             landedDay = kNotLanded;
        bool                 inFlight = false;
    };

    void RemoveAtIndex(uint32_t index);

    Dia::Core::Containers::DynamicArray<Entry>    mEntries;
    Dia::Core::Containers::DynamicArray<uint32_t> mPool;
    uint32_t                                      mPoolUsed = 0;
    InfluenceId                                   mNextId = 1;
    uint32_t                                      mRevision = 0;
};

InfluenceRules RulesFrom(const WeatherParameters& params);

// Per-cell weight of one influence on a flat-top odd-q grid of width x height (index = y * width + x).
// GridTables carries no width/height, so callers pass them. Cells >= width * height weigh 0 (no wrap).
// CellSet cells must be sorted ascending (the book stores them so). One shared core serves both overloads.
float InfluenceWeight(const InfluenceDesc& desc, uint32_t cell, uint32_t width, uint32_t height);
float InfluenceEntryWeight(const InfluenceSnapshotEntry& entry, const uint32_t* cellPool, uint32_t cell,
                           uint32_t width, uint32_t height);

// Summed, capped effect of a latched snapshot on one cell (pass 0). Pure; sums in snapshot (ascending id) order.
struct InfluenceCellDelta
{
    float dPressure = 0.0f;
    float dTemperature = 0.0f;
    float dMoisture = 0.0f;
    float waterWeight = 0.0f;
};

InfluenceCellDelta EvaluateInfluenceCell(const InfluenceSnapshot& snapshot, uint32_t cell, uint32_t width,
                                         uint32_t height, const InfluenceRules& rules);

struct WeatherHandoff;

// A5 hand-off (pure half): out[c] = handoff.influenceWater[c] * groundWaterFactor, out sized to the hand-off. Returns false
// and leaves out untouched when no influence is active.
bool FillGroundWaterInfluence(const WeatherHandoff& handoff, float groundWaterFactor, bool anyActive,
                              Dia::Core::Containers::DynamicArray<float>& out);

} // namespace Weather
} // namespace HexWorld
} // namespace Draoi
