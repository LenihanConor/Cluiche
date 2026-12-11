#include <DraoiHexWorldSimRunner/Bake/Recipe.h>

namespace Draoi::HexWorld::SimRunner::Bake
{
    void AddPrecheck(Recipe& recipe, Dia::Core::StringCRC id)
    {
        if (recipe.prechecks.IsFull())
        {
            recipe.prechecks.Reserve(recipe.prechecks.Capacity() < 4 ? 4 : recipe.prechecks.Capacity() * 2);
        }
        recipe.prechecks.Add(id);
    }

    bool ValidateRecipe(const Recipe& recipe, Dia::Core::Containers::String256& error)
    {
        error.Clear();
        if (recipe.id == Dia::Core::StringCRC() || recipe.id == Dia::Core::StringCRC::kZero)
        {
            error.Format("recipe id is empty");
            return false;
        }
        const char* id = recipe.id.AsChar();
        if (recipe.preset.IsEmpty())
        {
            error.Format("recipe %s: preset is empty", id);
            return false;
        }
        if (recipe.seed == 0 || recipe.seed > kMaxRecipeSeed)
        {
            error.Format("recipe %s: seed %llu out of range 1..2^53", id, static_cast<unsigned long long>(recipe.seed));
            return false;
        }
        if (recipe.size != kRecipeSizeSmall)
        {
            error.Format("recipe %s: size %u rejected, only Small is supported in version 1", id, static_cast<unsigned>(recipe.size));
            return false;
        }
        for (unsigned i = 0; i < recipe.prechecks.Size(); ++i)
        {
            const Dia::Core::StringCRC& p = recipe.prechecks[i];
            if (PrecheckName(p) == nullptr)
            {
                error.Format("recipe %s: unknown precheck id '%s'", id, p.AsChar());
                return false;
            }
            for (unsigned j = 0; j < i; ++j)
            {
                if (recipe.prechecks[j] == p)
                {
                    error.Format("recipe %s: duplicate precheck id '%s'", id, p.AsChar());
                    return false;
                }
            }
        }
        return true;
    }

    PrecheckReport RunPrechecks(const Recipe& recipe, const ::Draoi::HexWorld::WorldStructure& world, const Thresholds& thresholds, const WindInput& wind)
    {
        PrecheckReport report;
        if (!ValidateRecipe(recipe, report.firstFailure))
        {
            report.allPassed = false;
            return report;
        }
        report.allPassed = true;
        if (recipe.prechecks.Size() > 0)
        {
            report.results.Reserve(recipe.prechecks.Size());
        }
        for (unsigned i = 0; i < recipe.prechecks.Size(); ++i)
        {
            const PrecheckResult r = RunPrecheck(recipe.prechecks[i], world, thresholds, wind);
            report.results.Add(r);
            if (!r.passed)
            {
                if (report.allPassed)
                {
                    report.firstFailure.Format("%s: measured %.6g, threshold %.6g, margin %.6g", PrecheckName(r.id), r.measured, r.threshold, r.margin);
                }
                report.allPassed = false;
            }
        }
        return report;
    }
}
