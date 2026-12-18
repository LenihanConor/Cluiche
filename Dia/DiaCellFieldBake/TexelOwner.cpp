#include "TexelOwner.h"
#include "CellFieldBake.h"
#include <cmath>

namespace Dia::CellFieldBake
{
    namespace
    {
        const double kSq3 = 1.7320508075688772935;

        // Round half up, matching JS Math.round used by the prototype
        double RoundHalfUp(double v) { return std::floor(v + 0.5); }
    }

    HexFlatTopOddQOwner::HexFlatTopOddQOwner(uint32_t width, uint32_t height)
        : mWidth(width)
        , mHeight(height)
    {
    }

    void HexFlatTopOddQOwner::Bounds(float& extentX, float& extentY) const
    {
        extentX = static_cast<float>((static_cast<double>(mWidth) - 1.0) * 1.5 + 2.0);
        extentY = static_cast<float>(static_cast<double>(mHeight) * kSq3 + kSq3 / 2.0);
    }

    uint16_t HexFlatTopOddQOwner::OwnerOf(float x, float y) const
    {
        float ex = 0.0f, ey = 0.0f;
        Bounds(ex, ey);
        // Rejects NaN too, since comparisons with NaN are false
        if (!(x >= 0.0f && y >= 0.0f && x <= ex && y <= ey))
        {
            return kNoOwner;
        }

        // Cube rounding, same as the prototype's pointToCell
        const double px = static_cast<double>(x) - 1.0;
        const double py = static_cast<double>(y) - kSq3 / 2.0;
        const double q = (2.0 / 3.0) * px;
        const double r = (-1.0 / 3.0) * px + (kSq3 / 3.0) * py;
        const double s = -q - r;

        double rq = RoundHalfUp(q);
        double rr = RoundHalfUp(r);
        const double rs = RoundHalfUp(s);
        const double dq = std::fabs(rq - q);
        const double dr = std::fabs(rr - r);
        const double ds = std::fabs(rs - s);
        if (dq > dr && dq > ds)
        {
            rq = -rr - rs;
        }
        else if (dr > ds)
        {
            rr = -rq - rs;
        }

        const int64_t col = static_cast<int64_t>(rq);
        const int64_t row = static_cast<int64_t>(rr) + (col - (col & 1)) / 2;
        if (col < 0 || row < 0 || col >= static_cast<int64_t>(mWidth) || row >= static_cast<int64_t>(mHeight))
        {
            return kNoOwner;
        }
        const int64_t index = row * static_cast<int64_t>(mWidth) + col;
        if (index >= static_cast<int64_t>(kNoOwner))
        {
            return kNoOwner;
        }
        return static_cast<uint16_t>(index);
    }

    void HexFlatTopOddQOwner::CellCentre(uint16_t cell, float& x, float& y) const
    {
        const uint32_t col = mWidth ? cell % mWidth : 0;
        const uint32_t row = mWidth ? cell / mWidth : 0;
        x = static_cast<float>(col * 1.5 + 1.0);
        y = static_cast<float>(row * kSq3 + (col & 1) * kSq3 / 2.0 + kSq3 / 2.0);
    }
}
