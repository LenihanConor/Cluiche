#pragma once
// Hydrology save: the ISaveable for the committed hydrology record (id cow.hydro, version kFormatVersion).
// Thin: the record codec is HydrologySaveFields, the restore sequence is WorldStepStageBase::Restore. Mirrors
// WeatherSaveParticipant. Registration with SaveLoadModule belongs to the owning module.
#include <DiaSaveGame/ISaveable.h>
#include <DiaSaveGame/LoadContext.h>
#include <DiaSaveGame/SaveContext.h>
#include <World/Hydrology/HydrologySaveFields.h>
#include <World/Hydrology/HydrologyStage.h>

namespace CoW {
namespace Hydrology {

class HydrologySaveParticipant final : public Dia::SaveGame::ISaveable
{
public:
    static constexpr uint32_t kFormatVersion = 1;

    explicit HydrologySaveParticipant(HydrologyStage& stage) : mStage(stage) {}
    HydrologySaveParticipant(const HydrologySaveParticipant&) = delete;
    HydrologySaveParticipant& operator=(const HydrologySaveParticipant&) = delete;

    // Resolves the field ranges from the sidecar schema and hands the record spec to the stage. Until it succeeds
    // Validate accepts only a ready:false record.
    template <class TSchema>
    bool ConfigureSchema(const TSchema& schema, Draoi::HexWorld::SaveError& err)
    {
        if (!ResolveHydrologySaveFields(schema, mFields, err)) { return false; }
        mSpec = HydrologySaveRecordSpec(mFields);
        mConfigured = true;
        mStage.SetSaveSpec(&mSpec);
        return true;
    }
    bool IsConfigured() const { return mConfigured; }
    const WorldStep::RecordSpec* Spec() const { return mConfigured ? &mSpec : nullptr; }

    void     Serialize(Dia::SaveGame::SaveContext& ctx) const override;
    bool     Validate(Dia::SaveGame::LoadContext& ctx) const override;
    void     Deserialize(Dia::SaveGame::LoadContext& ctx) override;
    uint32_t GetVersion() const override { return kFormatVersion; }

private:
    HydrologyStage& mStage;
    Draoi::HexWorld::SavedField mFields[kHydrologySaveFieldCount];
    WorldStep::RecordSpec mSpec;
    bool mConfigured = false;
};

} // namespace Hydrology
} // namespace CoW
