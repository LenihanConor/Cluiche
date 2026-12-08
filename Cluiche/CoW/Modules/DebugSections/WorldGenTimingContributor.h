#pragma once

#ifdef DIA_DEBUG

#include "Modules/DebugSections/HealthSection.h"

#include <DiaVisualDebugger/Domain/DebugSectionRegistry.h>

#include <functional>
#include <string>

namespace CoW {
class WorldGenerationModule;
}

namespace CoW { namespace DebugSections {

// Plain read interface for the S-1 per-stage timings of the last generation.
struct WorldGenTimingSource
{
    std::function<int()>         stageCount;
    std::function<std::string(int)> stageName;
    std::function<float(int)>    stageMs;
    std::function<bool(int)>     stageRan;     // false = stage skipped on the last Update
};

// First health-section contributor: one kCellRow per S-1 stage plus a "total" row.
// Start contributes the rows (owner kOwner) to the "health" section; Update refreshes the values
// (call once per sim frame); Stop removes the contributions and the values. All idempotent.
class WorldGenTimingContributor
{
public:
    static const Dia::Core::StringCRC kOwner;   // "worldgen.timings"

    // registry and sink (the HealthSection) must outlive the contributor or Stop must run first.
    WorldGenTimingContributor(Dia::VisualDebugger::DebugSectionRegistry& registry, IHealthRowSink& sink, WorldGenTimingSource source);
    // Real owner: S-1 WorldGenerationModule (GetSession().Generator().GetTimings()).
    WorldGenTimingContributor(Dia::VisualDebugger::DebugSectionRegistry& registry, IHealthRowSink& sink, const WorldGenerationModule& worldGen);
    ~WorldGenTimingContributor() { Stop(); }
    WorldGenTimingContributor(const WorldGenTimingContributor&) = delete;
    WorldGenTimingContributor& operator=(const WorldGenTimingContributor&) = delete;

    // Returns the number of rows contributed (0 when the health section is not registered or already started).
    int  Start();
    void Update();
    void Stop();
    bool IsStarted() const { return mStarted; }

private:
    static std::string FormatMs(float ms, bool ran);

    Dia::VisualDebugger::DebugSectionRegistry* mRegistry;
    IHealthRowSink* mSink;
    WorldGenTimingSource mSource;
    bool mStarted = false;
    int  mRowStages = 0;   // stage count at Start
};

} } // namespace CoW::DebugSections

#endif // DIA_DEBUG
