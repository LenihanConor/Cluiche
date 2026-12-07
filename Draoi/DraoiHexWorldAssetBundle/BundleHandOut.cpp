#include <DraoiHexWorldAssetBundle/BundleHandOut.h>
#include <DraoiHexWorldAssetBundle/ParticipantRegistry.h>

#include <exception>

namespace Draoi::HexWorld::AssetBundle
{
    namespace
    {
        const char* SizeName(WorldSize size)
        {
            switch (size)
            {
            case WorldSize::Small:    return "Small";
            case WorldSize::Standard: return "Standard";
            case WorldSize::Large:    return "Large";
            }
            return "Small";
        }

        void AddParam(BundleHandOutPlan& plan, const ParticipantRegistry& registry, Dia::Core::StringCRC kind,
                      const char* label, const Json::Value& json)
        {
            IWorldAssetParticipant* p = registry.Find(kind);
            if (!p)
            {
                plan.skippedWarnings.push_back(std::string("no participant for ") + label + ": part skipped");
                plan.skippedLabels.push_back(label);
                return;
            }
            HandOutEntry e;
            e.kind = kind;
            e.participant = p;
            e.part = &json;
            e.label = label;
            plan.entries.push_back(std::move(e));
        }
    }

    BundleHandOutPlan BuildHandOutPlan(const CheckBundleResult& checked, const ParticipantRegistry& registry,
                                       const PartKinds& kinds)
    {
        BundleHandOutPlan plan;

        if (checked.hasWeather) AddParam(plan, registry, kinds.weather, "weather", checked.weatherJson);
        if (checked.hasEcology) AddParam(plan, registry, kinds.ecology, "ecology", checked.ecologyJson);
        if (checked.hasHydro)   AddParam(plan, registry, kinds.hydro, "hydro", checked.hydroJson);

        IWorldAssetParticipant* terrain = registry.Find(kinds.terrain);
        if (!terrain)
        {
            plan.errors.push_back("no participant for terrain: a bundle needs a world");
        }
        else
        {
            HandOutEntry e;
            e.kind = kinds.terrain;
            e.participant = terrain;
            e.label = "terrain";
            const TerrainSource& t = checked.spec.terrain;
            if (t.isPreset)
            {
                e.ownedPart = Json::Value(Json::objectValue);
                e.ownedPart["preset"] = t.preset;
                e.ownedPart["seed"] = Json::Value(static_cast<Json::UInt64>(t.seed));
                e.ownedPart["size"] = SizeName(t.size);
            }
            else
            {
                // Baked: the participant gets the baked terrain document CheckBundle already read and
                // validated (terrainJson), not the path, so it never needs file access.
                e.part = &checked.terrainJson;
            }
            plan.entries.push_back(std::move(e));
        }

        if (checked.hasStartState && !checked.startStateDropped)
            AddParam(plan, registry, kinds.startState, "start state", checked.startStateJson);

        plan.ok = plan.errors.empty();
        return plan;
    }

    bool SafeApply(IWorldAssetParticipant& participant, const Json::Value& part, ApplyReport& report)
    {
        try
        {
            return participant.Apply(part, report);
        }
        catch (const std::exception& e)
        {
            report.mError = std::string("participant threw: ") + e.what();
        }
        catch (...)
        {
            report.mError = "participant threw";
        }
        return false;
    }

    Json::Value SafeCapture(const IWorldAssetParticipant& participant)
    {
        try
        {
            return participant.Capture();
        }
        catch (...)
        {
            return Json::Value();
        }
    }

    bool ApplyEntry(const HandOutEntry& entry, ApplyReport& report)
    {
        return entry.participant && SafeApply(*entry.participant, entry.Get(), report);
    }
}
