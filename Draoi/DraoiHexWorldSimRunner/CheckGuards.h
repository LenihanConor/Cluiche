// SimRunner requirement guard.
#pragma once

#include <DraoiHexWorldSimRunner/CheckTypes.h>

namespace Draoi::HexWorld::SimRunner
{
    // Returns Pending (with the reason in detail) when the primary trace has fewer than Requirements().minWeeks weeks,
    // lacks a required layer in any week firstWeek..minWeeks, or the check needs a comparison and none is supplied.
    // Otherwise returns check.Evaluate(inputs). Never passes or fails on missing data.
    CheckResult EvaluateWithGuards(const ICheck& check, const CheckInputs& inputs);
}
