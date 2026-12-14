// ResolutionPolicy.cpp - Resolution policy for choosing texels per unit

#include "ResolutionPolicy.h"
#include <cmath>

namespace Dia::CellFieldBake
{
    float ChooseTexelsPerUnit(float extentX, float extentY, uint32_t scalarCount,
                              uint32_t extraBytesPerTexel, const ResolutionPolicy& policy)
    {
        // Non-positive or NaN extents return tMax
        if (!(extentX > 0.0f) || !(extentY > 0.0f))
        {
            return policy.tMax;
        }

        // Zero or tiny budget returns tMax
        if (policy.budgetBytes == 0)
        {
            return policy.tMax;
        }

        // bytesPerTexel = 2 * scalarCount + 4 + 3 + 2 + extraBytesPerTexel
        // The 4+3+2 breakdown matches BakedFields::ByteSize():
        //   4 bytes: scalars in IEEE half (2 bytes each)
        //   3 bytes: primaryFraction, primary, secondary (3x uint8_t)
        //   2 bytes: margin (uint8_t), padding, owner (uint16_t)
        // Note: kMaxPrimary = 4, so 4 bytes for primaryFraction array per texel
        // Summed in 64 bits: scalarCount / extraBytesPerTexel near UINT32_MAX must not wrap.
        const uint64_t kBytesForClasses = 4 + 3 + 2;  // 9 bytes base per texel
        const uint64_t bytesPerTexel = 2ull * scalarCount + kBytesForClasses + extraBytesPerTexel;

        // T = clamp(sqrt(budgetBytes / (bytesPerTexel * extentX * extentY)), tMin, tMax)
        // Compute in double for precision
        const double dBudget = static_cast<double>(policy.budgetBytes);
        const double dBytesPerTexel = static_cast<double>(bytesPerTexel);
        const double dExtentX = static_cast<double>(extentX);
        const double dExtentY = static_cast<double>(extentY);

        const double denominator = dBytesPerTexel * dExtentX * dExtentY;
        double t = std::sqrt(dBudget / denominator);

        // Clamp to [lo, hi]; an inverted range (tMin > tMax) is treated as swapped.
        const float lo = policy.tMin < policy.tMax ? policy.tMin : policy.tMax;
        const float hi = policy.tMin < policy.tMax ? policy.tMax : policy.tMin;
        if (t < static_cast<double>(lo))
        {
            return lo;
        }
        if (t > static_cast<double>(hi))
        {
            return hi;
        }

        return static_cast<float>(t);
    }

    float ChooseTexelsPerUnit(float extentX, float extentY, uint32_t scalarCount,
                              const PostPassList& passes, const ResolutionPolicy& policy)
    {
        return ChooseTexelsPerUnit(extentX, extentY, scalarCount, passes.TotalExtraBytesPerTexel(), policy);
    }
}
