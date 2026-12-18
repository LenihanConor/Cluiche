#include <World/Hydrology/Debug/HydrologyDebugStats.h>

#include <DiaAttribute/ParameterFile.h>
#include <DraoiHexWorldHydrology/HydrologyParameters.h>
#include <DraoiHexWorldHydrology/HydrologySimulation.h>
#include <World/Hydrology/HydrologyParameterRules.h>
#include <World/Hydrology/HydrologyStage.h>

#include <cstring>

namespace CoW::Hydrology {

namespace {

using Draoi::HexWorld::Hydrology::HydrologyParameters;

// The init-only keys (HydrologyParameterRules) and the struct member each one fills. A test checks the table covers every rule key.
struct InitOnlyMember
{
    const char* key;
    float (*get)(const HydrologyParameters&);
};

const InitOnlyMember kInitOnlyMembers[] = {
    { "basin.depth_scale",       [](const HydrologyParameters& p) { return p.basinDepthScale; } },
    { "basin.min_cells",         [](const HydrologyParameters& p) { return static_cast<float>(p.basinMinCells); } },
    { "basin.min_capacity",      [](const HydrologyParameters& p) { return p.basinMinCapacity; } },
    { "init.soil_fraction",      [](const HydrologyParameters& p) { return p.initSoilFraction; } },
    { "init.ground_fraction",    [](const HydrologyParameters& p) { return p.initGroundFraction; } },
    { "init.river_baseline",     [](const HydrologyParameters& p) { return p.initRiverBaseline; } },
    { "spinup.lake_seed_cold",   [](const HydrologyParameters& p) { return p.spinupLakeSeedCold; } },
    { "spinup.glacier_seed_max", [](const HydrologyParameters& p) { return p.spinupGlacierSeedMax; } },
};

} // namespace

bool InitOnlyValueOf(const char* key, const HydrologyParameters& p, float& value)
{
    if (key == nullptr) { return false; }
    for (const InitOnlyMember& m : kInitOnlyMembers)
    {
        if (std::strcmp(key, m.key) == 0) { value = m.get(p); return true; }
    }
    return false;
}

HydrologyParamRow MakeParamRow(const char* key, float stored, float minimum, float maximum, bool initOnly, bool inUseKnown,
                               float inUse)
{
    HydrologyParamRow row;
    row.key = key != nullptr ? key : "";
    row.stored = stored;
    row.minimum = minimum;
    row.maximum = maximum;
    row.initOnly = initOnly;
    row.inUseKnown = initOnly && inUseKnown;
    row.inUse = row.inUseKnown ? inUse : stored;
    row.pendingUntilNextWorld = row.inUseKnown && row.inUse != row.stored;
    return row;
}

HydrologyDebugStats BuildHydrologyDebugStats(HydrologyStage& stage, const Draoi::HexWorld::Hydrology::HydrologySimulation* sim,
                                             uint64_t week, const HydrologyEventCounts& events, bool commandsRegistered)
{
    HydrologyDebugStats s;
    s.events = events;
    s.commandsRegistered = commandsRegistered;

    if (sim != nullptr)
    {
        s.committed = true;
        s.week = week;
        s.water = WaterByStore::FromTotals(sim->LastTotals());
    }

    s.inputSource = stage.InputSourceName();
    const HydrologyHooks::AppliedInput& input = stage.LastAppliedInput();
    s.inputKnown = input.valid;
    if (input.valid)
    {
        s.meanWater = input.meanWater;
        s.meanTemperature = input.meanTemperature;
    }

    // The value in use for an init-only key is what the running sim was initialised with (the per-step latched parameters
    // come from the live file, so they would always equal the stored value).
    const bool simRuns = stage.CommittedSim() != nullptr;
    const HydrologyParameters inUse = stage.LastInitialiseParameters();
    if (Dia::Attribute::ParameterFile* file = stage.ParameterFile())
    {
        s.paramsLoaded = true;
        s.parameterSource = "file";
        const Dia::Attribute::AttributeSchema& schema = file->Schema();
        s.params.reserve(schema.GetAttributeCount());
        for (unsigned i = 0; i < schema.GetAttributeCount(); ++i)
        {
            const Dia::Attribute::AttributeDefinition& def = schema.GetAttributeByIndex(i);
            const char* key = def.fullKey.AsCStr();
            if (std::strstr(key, "Biome.") != nullptr) { continue; }   // per-biome table columns are not on the card
            const float stored = file->Values().GetValue(Dia::Core::StringCRC(key));
            float used = stored;
            const bool initOnly = ParameterRules::IsInitOnlyKey(key);
            const bool known = initOnly && simRuns && InitOnlyValueOf(key, inUse, used);
            HydrologyParamRow row = MakeParamRow(key, stored, def.minimum_value, def.maximum_value, initOnly, known, used);
            if (row.pendingUntilNextWorld) { ++s.pendingInitOnlyCount; }
            s.params.push_back(std::move(row));
        }
    }

    const Dia::Observation::Health::Health health = stage.GetHealth();
    if (health.status != Dia::Observation::Health::HealthStatus::kOK)
    {
        const char* reason = health.reason.AsChar();
        s.healthText = (reason != nullptr && reason[0] != '\0') ? reason : "unhealthy";
        s.failing = health.status == Dia::Observation::Health::HealthStatus::kFailing;
        s.degraded = !s.failing;
    }
    return s;
}

} // namespace CoW::Hydrology
