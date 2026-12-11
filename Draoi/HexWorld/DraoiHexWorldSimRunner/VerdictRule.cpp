#include <DraoiHexWorldSimRunner/VerdictRule.h>

namespace Draoi::HexWorld::SimRunner
{
    Verdict VerdictRule::Derive(const Dia::Core::Containers::DynamicArray<CheckResult>& results, unsigned int worldFailures)
    {
        bool invalidWorld = worldFailures > 0;
        bool hardFail = false;
        bool pending = false;
        bool miss = false;
        for (unsigned int i = 0; i < results.Size(); ++i)
        {
            const CheckResult& r = results[i];
            switch (r.state)
            {
            case CheckState::InvalidWorld: invalidWorld = true; break;
            case CheckState::Pending:      pending = true; break;
            case CheckState::Fail:
                if (r.kind == CheckKind::Hard) { hardFail = true; } else { miss = true; }
                break;
            case CheckState::MagnitudeMiss: miss = true; break;
            case CheckState::Pass: break;
            }
        }
        if (invalidWorld) { return Verdict::InvalidWorld; }
        if (hardFail)     { return Verdict::HardFail; }
        if (pending)      { return Verdict::Incomplete; }
        if (miss)         { return Verdict::MagnitudeMisses; }
        return Verdict::Pass;
    }
}
