#include <DraoiHexWorldSimRunner/CheckGuards.h>

#include <cstdio>
#include <limits>

namespace Draoi::HexWorld::SimRunner
{
    namespace
    {
        CheckResult MakePending(const ICheck& check, const char* reason)
        {
            CheckResult r;
            r.id = check.Id();
            r.test = check.Test();
            r.kind = check.Kind();
            r.state = CheckState::Pending;
            r.measured = std::numeric_limits<double>::quiet_NaN();
            r.detail.SetText(reason);
            return r;
        }
    }

    CheckResult EvaluateWithGuards(const ICheck& check, const CheckInputs& inputs)
    {
        const CheckRequirements req = check.Requirements();
        char buf[200];

        if (inputs.primary.WeekCount() < req.minWeeks)
        {
            std::snprintf(buf, sizeof buf, "needs weeks %u..%u, have %u", req.firstWeek, req.minWeeks, inputs.primary.WeekCount());
            return MakePending(check, buf);
        }
        for (unsigned int l = 0; l < req.layers.Size(); ++l)
        {
            const LayerId layer = req.layers[l];
            for (uint32_t w = req.firstWeek; w <= req.minWeeks; ++w)
            {
                if (!inputs.primary.Has(layer, w))
                {
                    std::snprintf(buf, sizeof buf, "needs layer %s in week %u", inputs.primary.LayerName(layer), w);
                    return MakePending(check, buf);
                }
            }
        }
        if (req.needsComparison && inputs.comparison == nullptr)
            return MakePending(check, "needs a comparison run");

        return check.Evaluate(inputs);
    }
}
