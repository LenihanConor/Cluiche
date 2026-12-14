// DiaCellFieldBake: AffectedRect dilation rule
#include "AffectedRect.h"
#include "TexelOwner.h"

#include <cmath>

namespace Dia::CellFieldBake
{
    TexelRect AffectedRect(const ITexelOwner& owner, const BakeParams& params, const uint16_t* cells, uint32_t count,
                           float extraRadius, float margin)
    {
        TexelRect empty;
        if (!cells || count == 0)
        {
            return empty;
        }
        TexelGrid tg;
        if (!ComputeTexelGrid(owner, params, tg))
        {
            return empty;
        }

        const double sq3 = 1.7320508075688772935;
        const double extra = (extraRadius > 0.0f ? extraRadius : 0.0f) + (margin > 0.0f ? margin : 0.0f);
        // The warp displaces by |amplitude| * noise, so a negative amplitude dilates like its magnitude.
        const double r = 2.0 * sq3 + 1.0 + 1.35 * std::fabs(static_cast<double>(params.warpAmplitude)) + extra;
        const double t = static_cast<double>(params.texelsPerUnit);
        const bool wholeGrid = !std::isfinite(r);   // NaN / infinite amplitude or radius: be conservative

        // Texel i covers [i, i + 1) in texel units; take every texel overlapping [c - r, c + r].
        double minX = 0.0, minY = 0.0, maxX = 0.0, maxY = 0.0;
        bool any = false;
        for (uint32_t k = 0; k < count; ++k)
        {
            if (cells[k] == kNoOwner)
            {
                continue;
            }
            float cx = 0.0f, cy = 0.0f;
            owner.CellCentre(cells[k], cx, cy);
            if (!std::isfinite(cx) || !std::isfinite(cy))
            {
                continue;
            }
            if (wholeGrid)
            {
                minX = 0.0; minY = 0.0; maxX = tg.width; maxY = tg.height;
                any = true;
                break;
            }
            const double x0 = std::floor((static_cast<double>(cx) - r) * t);
            const double y0 = std::floor((static_cast<double>(cy) - r) * t);
            const double x1 = std::ceil((static_cast<double>(cx) + r) * t);
            const double y1 = std::ceil((static_cast<double>(cy) + r) * t);
            // Cells whose dilated box misses the grid entirely (ids beyond the grid) are ignored
            if (x1 <= 0.0 || y1 <= 0.0 || x0 >= tg.width || y0 >= tg.height)
            {
                continue;
            }
            if (!any)
            {
                minX = x0; minY = y0; maxX = x1; maxY = y1;
                any = true;
            }
            else
            {
                if (x0 < minX) minX = x0;
                if (y0 < minY) minY = y0;
                if (x1 > maxX) maxX = x1;
                if (y1 > maxY) maxY = y1;
            }
        }
        if (!any)
        {
            return empty;
        }

        // Clip to the texel grid
        if (minX < 0.0) minX = 0.0;
        if (minY < 0.0) minY = 0.0;
        if (maxX > tg.width) maxX = tg.width;
        if (maxY > tg.height) maxY = tg.height;

        TexelRect out;
        out.x = static_cast<uint32_t>(minX);
        out.y = static_cast<uint32_t>(minY);
        out.w = static_cast<uint32_t>(maxX) - out.x;
        out.h = static_cast<uint32_t>(maxY) - out.y;
        return out;
    }
}
