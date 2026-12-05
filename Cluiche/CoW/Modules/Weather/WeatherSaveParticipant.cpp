#include <Modules/Weather/WeatherSaveParticipant.h>

#include <DiaObservation/Log/DiaLog.h>
#include <DiaObservation/Profile/DiaProfile.h>
#include <DiaObservation/Trace/DiaTrace.h>

namespace CoW {
namespace Weather {

void WeatherSaveParticipant::Serialize(Dia::SaveGame::SaveContext& ctx) const
{
    DIA_TRACE_ZONE("WeatherSaveParticipant::Serialize", Dia::Observation::Trace::Category::kNone);
    DIA_PROFILE_SCOPE("WeatherSaveParticipant::Serialize", Dia::Observation::Profile::Category::kNone);
    Json::Value record(Json::objectValue);
    const Draoi::HexWorld::Weather::WeatherSimulation* sim = mStage.ReadableSim();
    const Draoi::HexWorld::BiomeRegistry* registry = mStage.GetRegistry();
    if (sim == nullptr || !sim->IsInitialised() || registry == nullptr
        || !EncodeRecord(*sim, mStage.ParametersHash(), *registry, record))
    {
        if (registry == nullptr) { DIA_LOG_ERROR(kLogChannel, "WTH: weather save wrote not-ready, the biome registry is not available"); }
        record = Json::Value(Json::objectValue);
        Draoi::HexWorld::WriteNotReady(record);
    }
    else
    {
        // The influence book rides in the committed record (not the pending blob). A failed encode omits the block.
        Json::Value influences(Json::objectValue);
        if (mStage.EncodeInfluenceBlock(influences)) { record["influences"] = influences; }
        else { DIA_LOG_ERROR(kLogChannel, "WTH: weather save omitted the influence book, a kind has no id text"); }
        // The cycle phases ride in the committed record too, as they stand after the latest Capture.
        Json::Value climate(Json::objectValue);
        if (mStage.EncodeClimateBlock(climate)) { record["climate"] = climate; }
    }
    Json::Value& root = ctx.CurrentNode();   // the SaveManager opened this participant's object
    const Json::Value::Members names = record.getMemberNames();
    for (const std::string& name : names) { root[name] = record[name]; }
}

// All-or-nothing: decodes into a local, mutates no field, week, sim or queue. The one stage call is
// NoteCommittedRecord, which only remembers the record for ValidatePending (which runs before Restore).
bool WeatherSaveParticipant::Validate(Dia::SaveGame::LoadContext& ctx) const
{
    DIA_PROFILE_SCOPE("WeatherSaveParticipant::Validate", Dia::Observation::Profile::Category::kNone);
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
        DIA_LOG_ERROR(kLogChannel, "WTH: saved weather rejected, the save spec or biome registry is not available");
        return false;
    }
    WeatherRecord rec;
    Draoi::HexWorld::SaveError err;
    if (!DecodeRecord(root, mSpec, *registry, rec, err))
    {
        DIA_LOG_ERROR(kLogChannel, "WTH: saved weather rejected at '%s': %s", err.field.AsCStr(), err.reason.AsCStr());
        return false;
    }
    Draoi::HexWorld::Weather::InfluenceCodecError ierr;
    if (!mStage.ValidateInfluenceBlock(root, ierr))
    {
        DIA_LOG_ERROR(kLogChannel, "WTH: saved weather rejected at 'influences.%s': %s", ierr.key.AsCStr(), ierr.reason.AsCStr());
        return false;
    }
    Draoi::HexWorld::Weather::ClimateCodecError cerr;
    if (!mStage.ValidateClimateBlock(root, cerr))
    {
        DIA_LOG_ERROR(kLogChannel, "WTH: saved weather rejected at 'climate.%s': %s", cerr.key.AsCStr(), cerr.reason.AsCStr());
        return false;
    }
    mStage.NoteCommittedRecord(root);
    return true;
}

void WeatherSaveParticipant::Deserialize(Dia::SaveGame::LoadContext& ctx)
{
    DIA_PROFILE_SCOPE("WeatherSaveParticipant::Deserialize", Dia::Observation::Profile::Category::kNone);
    mStage.ClearInfluencesForLoad();   // a load replaces the live book; a discarded restore leaves it empty
    mStage.Restore(ctx.Root());
}

} // namespace Weather
} // namespace CoW
