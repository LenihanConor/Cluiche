#include "WindOverlayPlan.h"

#include <DiaCore/Core/Assert.h>

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace CoW {
namespace Weather {

namespace
{
    bool ReadUInt(const Json::Value& block, const char* key, uint32_t minV, uint32_t maxV, uint32_t& out,
                  ConfigError& err)
    {
        if (!block.isMember(key)) { return true; }
        const Json::Value& v = block[key];
        if (!v.isNumeric()) { err.Set(key, "not numeric"); return false; }
        const double d = v.asDouble();
        if (d != std::floor(d)) { err.Set(key, "not an integer"); return false; }
        if (d < static_cast<double>(minV) || d > static_cast<double>(maxV))
        {
            char msg[96];
            snprintf(msg, sizeof(msg), "out of range [%u, %u]", minV, maxV);
            err.Set(key, msg);
            return false;
        }
        out = static_cast<uint32_t>(d);
        return true;
    }

    bool ReadUnit(const Json::Value& block, const char* key, float& out, ConfigError& err)
    {
        if (!block.isMember(key)) { return true; }
        const Json::Value& v = block[key];
        if (!v.isNumeric()) { err.Set(key, "not numeric"); return false; }
        const double d = v.asDouble();
        if (!(d >= 0.0 && d <= 1.0)) { err.Set(key, "out of range [0, 1]"); return false; }
        out = static_cast<float>(d);
        return true;
    }

    void SizeTo(Dia::Core::Containers::DynamicArray<uint32_t>& a, uint32_t n)
    {
        a.Reserve(n > 0 ? n : 1);
        for (uint32_t i = 0; i < n; ++i) { a.Add(0u); }
    }
}

bool ValidateWindOverlayConfig(const Json::Value& block, WindOverlayConfig& out, ConfigError& err)
{
    out = WindOverlayConfig();
    err = ConfigError();
    if (block.isNull()) { return true; }
    if (!block.isObject()) { err.Set("wind_overlay", "not an object"); return false; }

    WindOverlayConfig c;
    bool ok = ReadUInt(block, "base_stride", 1u, 1024u, c.baseStride, err)
           && ReadUnit(block, "refine_low", c.refineLow, err)
           && ReadUnit(block, "refine_high", c.refineHigh, err)
           && ReadUnit(block, "storm_pressure", c.stormPressure, err)
           && ReadUInt(block, "max_arrows", 1u, WindOverlayConfig::kMaxArrowsCeiling, c.maxArrows, err);
    if (ok && c.refineLow > c.refineHigh)
    {
        err.Set("refine_low", "must be <= refine_high");
        ok = false;
    }
    if (!ok) { return false; }
    out = c;
    return true;
}

WindOverlayPlan::WindOverlayPlan(uint32_t width, uint32_t height, const WindOverlayConfig& config)
    : mWidth(width), mHeight(height), mConfig(config)
{
    if (mConfig.baseStride < 1) { mConfig.baseStride = 1; }
    if (mConfig.maxArrows > kMaxArrows) { mConfig.maxArrows = kMaxArrows; }
    const uint32_t s = mConfig.baseStride;
    mBlocksX = (width + s - 1) / s;
    mBlocksY = (height + s - 1) / s;
    const uint32_t blocks = mBlocksX * mBlocksY;
    // Base arrows are always kept, so the array must hold them even when they exceed kMaxArrows (tiny strides).
    mArrows.Reserve(std::max(kMaxArrows, blocks) + 1);
    mScore.Reserve(blocks > 0 ? blocks : 1);
    for (uint32_t i = 0; i < blocks; ++i) { mScore.Add(0.0f); }
    SizeTo(mStride, blocks);
    SizeTo(mExtra, blocks);
    mOrder.Reserve(blocks > 0 ? blocks : 1);
}

bool WindOverlayPlan::Update(uint64_t version, const float* windDirection, const float* windSpeed, const float* pressure)
{
    if (mComputed && version == mVersion) { return false; }
    mComputed = true;
    mVersion = version;
    mTruncated = false;
    mDropped = 0;
    mArrows.RemoveAll();
    mOrder.RemoveAll();

    const uint32_t S = mConfig.baseStride;
    const uint32_t half = std::max(1u, S / 2);

    auto baseCellOf = [&](uint32_t bx, uint32_t by)
    {
        const uint32_t col = std::min(bx * S + S / 2, mWidth - 1);
        const uint32_t row = std::min(by * S + S / 2, mHeight - 1);
        return row * mWidth + col;
    };
    // Visits the cells a block emits at `stride` (the base cell always, plus stride-aligned cells), in cell order.
    // Calm cells (speed < kMinSpeed) are skipped, including a calm base cell. Calls f(cell).
    auto forArrows = [&](uint32_t bx, uint32_t by, uint32_t stride, auto&& f)
    {
        const uint32_t base = baseCellOf(bx, by);
        const uint32_t r0 = by * S, r1 = std::min(r0 + S, mHeight);
        const uint32_t c0 = bx * S, c1 = std::min(c0 + S, mWidth);
        for (uint32_t r = r0; r < r1; ++r)
        {
            for (uint32_t c = c0; c < c1; ++c)
            {
                const uint32_t cell = r * mWidth + c;
                const bool aligned = ((r - r0) % stride == 0) && ((c - c0) % stride == 0);
                if (cell != base && !(stride < S && aligned)) { continue; }
                if (windSpeed[cell] < kMinSpeed) { continue; }
                f(cell);
            }
        }
    };

    // Score and stride per block.
    uint32_t total = 0;
    for (uint32_t by = 0; by < mBlocksY; ++by)
    {
        for (uint32_t bx = 0; bx < mBlocksX; ++bx)
        {
            const uint32_t b = by * mBlocksX + bx;
            double sx = 0.0, sy = 0.0, sum = 0.0;
            float minS = 2.0f, maxS = -1.0f;
            bool storm = false;
            const uint32_t r0 = by * S, r1 = std::min(r0 + S, mHeight);
            const uint32_t c0 = bx * S, c1 = std::min(c0 + S, mWidth);
            for (uint32_t r = r0; r < r1; ++r)
            {
                for (uint32_t c = c0; c < c1; ++c)
                {
                    const uint32_t cell = r * mWidth + c;
                    const double sp = windSpeed[cell];
                    sx += sp * std::cos(static_cast<double>(windDirection[cell]));
                    sy += sp * std::sin(static_cast<double>(windDirection[cell]));
                    sum += sp;
                    minS = std::min(minS, windSpeed[cell]);
                    maxS = std::max(maxS, windSpeed[cell]);
                    if (pressure[cell] < mConfig.stormPressure) { storm = true; }
                }
            }
            double spread = 0.0;
            if (sum > 0.0) { spread = 1.0 - std::sqrt(sx * sx + sy * sy) / sum; }
            double variation = 0.5 * (spread + static_cast<double>(maxS - minS));
            variation = std::min(1.0, std::max(0.0, variation));
            mScore[b] = static_cast<float>(storm ? 2.0 + variation : variation);

            uint32_t stride = S;
            if (storm || variation >= mConfig.refineHigh) { stride = 1; }
            else if (variation >= mConfig.refineLow) { stride = half; }
            mStride[b] = stride;

            uint32_t count = 0;
            forArrows(bx, by, stride, [&](uint32_t) { ++count; });
            uint32_t baseCount = 0;
            forArrows(bx, by, S, [&](uint32_t) { ++baseCount; });
            mExtra[b] = count - baseCount;
            total += count;
            if (mExtra[b] > 0) { mOrder.Add(b); }
        }
    }

    // Truncate: drop whole-block refinements, lowest score first, ties by descending block index.
    if (total > mConfig.maxArrows && mOrder.Size() > 0)
    {
        uint32_t* first = &mOrder[0];
        std::sort(first, first + mOrder.Size(), [&](uint32_t a, uint32_t b)
        {
            if (mScore[a] != mScore[b]) { return mScore[a] < mScore[b]; }
            return a > b;
        });
        for (uint32_t i = 0; i < static_cast<uint32_t>(mOrder.Size()) && total > mConfig.maxArrows; ++i)
        {
            const uint32_t b = mOrder[i];
            total -= mExtra[b];
            mDropped += mExtra[b];
            mStride[b] = S;
        }
    }
    mTruncated = total > mConfig.maxArrows || mDropped > 0;

    // Emit in block order, then cell order.
    for (uint32_t by = 0; by < mBlocksY; ++by)
    {
        for (uint32_t bx = 0; bx < mBlocksX; ++bx)
        {
            forArrows(bx, by, mStride[by * mBlocksX + bx], [&](uint32_t cell)
            {
                WindArrow a;
                a.cell = cell;
                a.speed = windSpeed[cell];
                a.direction = windDirection[cell];
                mArrows.Add(a);
            });
        }
    }
    return true;
}

}  // namespace Weather
}  // namespace CoW
