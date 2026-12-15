#include <World/Hydrology/HydrologySaveParticipant.h>

#include <DiaObservation/Log/DiaLog.h>
#include <DiaObservation/Profile/DiaProfile.h>
#include <DiaObservation/Trace/DiaTrace.h>

namespace CoW {
namespace Hydrology {

void HydrologySaveParticipant::Serialize(Dia::SaveGame::SaveContext& ctx) const
{
    DIA_TRACE_ZONE("HydrologySaveParticipant::Serialize", Dia::Observation::Trace::Category::kNone);
    DIA_PROFILE_SCOPE("HydrologySaveParticipant::Serialize", Dia::Observation::Profile::Category::kNone);
    Json::Value record(Json::objectValue);
    const Draoi::HexWorld::Hydrology::HydrologySimulation* sim = mStage.CommittedSim();
    const Draoi::HexWorld::BiomeRegistry* registry = mStage.GetRegistry();
    // The world's content hash as the world source reported it at the announce (0 = absent).
    if (sim == nullptr || registry == nullptr
        || !EncodeRecord(*sim, mStage.CommittedParametersHash(), mStage.GetWorld().contentHash, *registry, record))
    {
        if (sim != nullptr && registry == nullptr) { DIA_LOG_ERROR(kLogChannel, "HYD: hydrology save wrote not-ready, the biome registry is not available"); }
        record = Json::Value(Json::objectValue);
        Draoi::HexWorld::WriteNotReady(record);
    }
    Json::Value& root = ctx.CurrentNode();   // the SaveManager opened this participant's object
    const Json::Value::Members names = record.getMemberNames();
    for (const std::string& name : names) { root[name] = record[name]; }
}

// All-or-nothing: decodes into a local, mutates no field, week, sim or queue. The one stage call is
// NoteCommittedRecord, which only remembers the record for ValidatePending (which runs before Restore).
bool HydrologySaveParticipant::Validate(Dia::SaveGame::LoadContext& ctx) const
{
    DIA_PROFILE_SCOPE("HydrologySaveParticipant::Validate", Dia::Observation::Profile::Category::kNone);
    const Json::Value& root = ctx.Root();
    const bool notReady = root.isObject() && root["ready"].isBool() && !root["ready"].asBool();
    if (notReady)
    {
        mStage.NoteCommittedRecord(root);
        return true;
    }
    const Draoi::HexWorld::BiomeRegistry* registry = mStage.GetRegistry();
    if (!mConfigured || registry == nullptr)
    {
        DIA_LOG_ERROR(kLogChannel, "HYD: saved hydrology rejected, the save spec or biome registry is not available");
        return false;
    }
    HydrologyRecord rec;
    Draoi::HexWorld::SaveError err;
    if (!DecodeRecord(root, mSpec, *registry, rec, err))
    {
        DIA_LOG_ERROR(kLogChannel, "HYD: saved hydrology rejected at '%s': %s", err.field.AsCStr(), err.reason.AsCStr());
        return false;
    }
    mStage.NoteCommittedRecord(root);
    return true;
}

void HydrologySaveParticipant::Deserialize(Dia::SaveGame::LoadContext& ctx)
{
    DIA_PROFILE_SCOPE("HydrologySaveParticipant::Deserialize", Dia::Observation::Profile::Category::kNone);
    mStage.Restore(ctx.Root());
}

} // namespace Hydrology
} // namespace CoW
