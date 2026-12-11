#include <DraoiHexWorldSimRunner/RunPlan.h>

#include <cstdio>
#include <cstring>

namespace Draoi::HexWorld::SimRunner
{
    namespace
    {
        void Report(PlanError& err, const char* fmt, const char* a, const char* b = "")
        {
            char line[200];
            std::snprintf(line, sizeof line, fmt, a, b);
            if (err.message.Length() > 0)
            {
                err.message.AppendAsMuchAsCan("; ");
            }
            err.message.AppendAsMuchAsCan(line);
        }
    }

    void RunPlan::AddRun(const RunSpec& run)
    {
        if (runs.Size() == runs.Capacity())
        {
            runs.Reserve(runs.Capacity() < 4 ? 4 : runs.Capacity() * 2);
        }
        runs.Add(run);
    }

    int RunPlan::FindRun(const char* id) const
    {
        for (unsigned int i = 0; i < runs.Size(); ++i)
        {
            if (std::strcmp(runs[i].id.AsCStr(), id) == 0)
            {
                return static_cast<int>(i);
            }
        }
        return -1;
    }

    bool RunPlan::Validate(const CheckRegistry& checks, PlanError& err) const
    {
        err.message.SetText("");

        for (unsigned int i = 0; i < runs.Size(); ++i)
        {
            const RunSpec& run = runs[i];
            for (unsigned int j = 0; j < i; ++j)
            {
                if (std::strcmp(runs[j].id.AsCStr(), run.id.AsCStr()) == 0)
                {
                    Report(err, "duplicate run id '%s'", run.id.AsCStr());
                    break;
                }
            }
            if (!run.recordTrace && run.feeds.Size() > 0)
            {
                Report(err, "run '%s' feeds checks but does not record a trace", run.id.AsCStr());
            }
            for (unsigned int f = 0; f < run.feeds.Size(); ++f)
            {
                const RunFeed& feed = run.feeds[f];
                if (checks.Find(feed.check) == nullptr)
                {
                    Report(err, "run '%s' feeds unknown check '%s'", run.id.AsCStr(), feed.check.AsChar());
                }
                if (!feed.hasComparison)
                {
                    continue;
                }
                const int cmp = FindRun(feed.comparisonOf.AsCStr());
                if (cmp < 0)
                {
                    Report(err, "run '%s' compares with unknown run '%s'", run.id.AsCStr(), feed.comparisonOf.AsCStr());
                }
                else if (std::strcmp(runs[cmp].id.AsCStr(), run.id.AsCStr()) == 0)
                {
                    Report(err, "run '%s' compares with itself%s", run.id.AsCStr());
                }
                else if (!runs[cmp].recordTrace)
                {
                    Report(err, "run '%s' compares with run '%s' which does not record a trace", run.id.AsCStr(), runs[cmp].id.AsCStr());
                }
            }
        }

        for (unsigned int c = 0; c < checks.Count(); ++c)
        {
            const Dia::Core::StringCRC id = checks.At(c).Id();
            bool fed = false;
            for (unsigned int i = 0; i < runs.Size() && !fed; ++i)
            {
                for (unsigned int f = 0; f < runs[i].feeds.Size(); ++f)
                {
                    if (runs[i].feeds[f].check == id)
                    {
                        fed = true;
                        break;
                    }
                }
            }
            if (!fed)
            {
                Report(err, "check '%s' is fed by no run%s", id.AsChar());
            }
        }

        return err.message.Length() == 0;
    }
}
