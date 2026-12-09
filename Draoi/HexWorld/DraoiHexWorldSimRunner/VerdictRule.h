// VerdictRule: the one stated rule that turns check results into a Verdict. Pure.
#pragma once

#include <DraoiHexWorldSimRunner/RunReport.h>

#include <DiaCore/Containers/Arrays/DynamicArray.h>

namespace Draoi::HexWorld::SimRunner
{
    class VerdictRule
    {
    public:
        // Precedence: Cancelled > InvalidWorld > HardFail > Incomplete > MagnitudeMisses > Pass.
        //   InvalidWorld    : worldFailures > 0, or any check is InvalidWorld
        //   HardFail        : any Hard check is Fail
        //   Incomplete      : any check is Pending
        //   MagnitudeMisses : any Default check is MagnitudeMiss (a Default check in state Fail counts as a miss)
        //   Pass            : otherwise
        // No cancel input exists: Cancelled is never derived in version 1.
        static Verdict Derive(const Dia::Core::Containers::DynamicArray<CheckResult>& results, unsigned int worldFailures);
    };
}
