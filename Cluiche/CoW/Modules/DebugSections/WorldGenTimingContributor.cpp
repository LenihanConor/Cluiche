#include "Modules/DebugSections/WorldGenTimingContributor.h"

#ifdef DIA_DEBUG

#include "Modules/WorldGen/WorldGenerationModule.h"
#include <DraoiHexWorldTerrain/TerrainGenerator.h>

#include <DiaObservation/Log/DiaLog.h>

#include <cstdio>

namespace CoW { namespace DebugSections {

const Dia::Core::StringCRC WorldGenTimingContributor::kOwner("worldgen.timings");

namespace {
const char* const kHealthSection = "health";

Dia::Core::StringCRC StageRowId(const std::string& name)
{
    return Dia::Core::StringCRC(("stage." + name).c_str());
}
const Dia::Core::StringCRC kTotalId("total");
}

WorldGenTimingContributor::WorldGenTimingContributor(Dia::VisualDebugger::DebugSectionRegistry& registry, IHealthRowSink& sink, WorldGenTimingSource source)
    : mRegistry(&registry)
    , mSink(&sink)
    , mSource(std::move(source))
{
}

WorldGenTimingContributor::WorldGenTimingContributor(Dia::VisualDebugger::DebugSectionRegistry& registry, IHealthRowSink& sink, const WorldGenerationModule& worldGen)
    : mRegistry(&registry)
    , mSink(&sink)
{
    const WorldGenerationModule* gen = &worldGen;
    mSource.stageCount = []() { return Draoi::HexWorld::kImplementedStageCount; };
    mSource.stageName = [](int i) { return std::string(Draoi::HexWorld::TerrainStageName(static_cast<Draoi::HexWorld::TerrainStage>(i))); };
    mSource.stageMs = [gen](int i) { return gen->GetSession().Generator().GetTimings()[i].milliseconds; };
    mSource.stageRan = [gen](int i) { return gen->GetSession().Generator().GetTimings()[i].ranLastUpdate; };
}

std::string WorldGenTimingContributor::FormatMs(float ms, bool ran)
{
    char buf[48];
    std::snprintf(buf, sizeof(buf), ran ? "%.2f ms" : "%.2f ms (skipped)", static_cast<double>(ms));
    return buf;
}

int WorldGenTimingContributor::Start()
{
    if (mStarted || !mRegistry || !mSource.stageCount || !mSource.stageName)
    {
        return 0;
    }
    const Dia::Core::StringCRC section(kHealthSection);
    int added = 0;
    const int count = mSource.stageCount();
    for (int i = 0; i < count; ++i)
    {
        const std::string name = mSource.stageName(i);
        Dia::VisualDebugger::SectionContribution c;
        c.owner = kOwner;
        c.kind = Dia::VisualDebugger::ContributionKind::kCellRow;
        c.id = StageRowId(name);
        c.label = "S-1 " + name;
        if (mRegistry->Contribute(section, c)) { ++added; }
    }
    Dia::VisualDebugger::SectionContribution total;
    total.owner = kOwner;
    total.kind = Dia::VisualDebugger::ContributionKind::kCellRow;
    total.id = kTotalId;
    total.label = "S-1 total";
    if (mRegistry->Contribute(section, total)) { ++added; }

    if (added == 0)
    {
        DIA_LOG_WARNING("CoW", "WorldGenTimingContributor: no health rows contributed (section missing or rows rejected)");
        return 0;
    }
    mStarted = true;
    mRowStages = count;
    Update();
    return added;
}

void WorldGenTimingContributor::Update()
{
    if (!mStarted || !mSink || !mSource.stageName || !mSource.stageMs)
    {
        return;
    }
    float totalMs = 0.0f;
    for (int i = 0; i < mRowStages; ++i)
    {
        const float ms = mSource.stageMs(i);
        const bool ran = mSource.stageRan ? mSource.stageRan(i) : true;
        totalMs += ms;
        mSink->SetRowValue(kOwner, StageRowId(mSource.stageName(i)), FormatMs(ms, ran));
    }
    mSink->SetRowValue(kOwner, kTotalId, FormatMs(totalMs, true));
}

void WorldGenTimingContributor::Stop()
{
    if (!mStarted)
    {
        return;
    }
    mStarted = false;
    if (mRegistry) { mRegistry->RemoveContributions(kOwner); }
    if (mSink) { mSink->RemoveRowValues(kOwner); }
}

} } // namespace CoW::DebugSections

#endif // DIA_DEBUG
