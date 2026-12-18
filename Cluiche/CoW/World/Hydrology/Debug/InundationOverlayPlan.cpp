#include <World/Hydrology/Debug/InundationOverlayPlan.h>

#include <algorithm>

namespace CoW::Hydrology {

namespace {

// Flat-top odd-q: odd columns sit half a cell lower.
bool IsBoundary(uint32_t col, uint32_t row, uint32_t w, uint32_t h, const float* ow)
{
    const bool odd = (col & 1u) != 0;
    const int32_t dRowSide = odd ? 1 : -1;   // the second side neighbour on each side
    const int32_t dc[6] = { 0, 0, -1, -1, 1, 1 };
    const int32_t dr[6] = { -1, 1, 0, dRowSide, 0, dRowSide };
    for (uint32_t d = 0; d < 6; ++d)
    {
        const int32_t c = static_cast<int32_t>(col) + dc[d];
        const int32_t r = static_cast<int32_t>(row) + dr[d];
        if (c < 0 || r < 0 || c >= static_cast<int32_t>(w) || r >= static_cast<int32_t>(h)) { continue; }  // grid edge: not a boundary
        if (!(ow[static_cast<uint32_t>(r) * w + static_cast<uint32_t>(c)] > 0.0f)) { return true; }
    }
    return false;
}

}  // namespace

InundationOverlayPlan::InundationOverlayPlan(uint32_t width, uint32_t height, uint32_t maxPrimitives)
    : mWidth(width), mHeight(height), mMax(maxPrimitives < 1 ? 1 : maxPrimitives)
{
    mPrims.Reserve(mMax);
}

bool InundationOverlayPlan::Update(uint64_t version, const float* openWater)
{
    if (mComputed && version == mVersion) { return false; }
    mComputed = true;
    mVersion = version;
    ++mRecomputes;
    mPrims.RemoveAll();
    mFills = 0;
    mOutlines = 0;
    mStride = 1;
    mTruncated = false;
    if (mWidth == 0 || mHeight == 0 || openWater == nullptr) { return true; }

    // Visits kept cells at `stride` in cell order; f(cell, isOutline) is called for the fill, then the outline if any.
    auto visit = [&](uint32_t stride, auto&& f)
    {
        for (uint32_t row = 0; row < mHeight; row += stride)
        {
            for (uint32_t col = 0; col < mWidth; col += stride)
            {
                const uint32_t cell = row * mWidth + col;
                if (!(openWater[cell] > 0.0f)) { continue; }
                if (!f(cell, false)) { return; }
                if (IsBoundary(col, row, mWidth, mHeight, openWater) && !f(cell, true)) { return; }
            }
        }
    };

    uint32_t stride = 1;
    const uint32_t maxStride = std::max(mWidth, mHeight);
    for (;; ++stride)
    {
        uint32_t count = 0;
        visit(stride, [&](uint32_t, bool) { ++count; return true; });
        if (count <= mMax || stride >= maxStride) { break; }
    }
    mStride = stride;

    // At the largest stride only cell 0 can remain; the cap still wins (emission stops at mMax).
    uint32_t total = 0;
    visit(stride, [&](uint32_t, bool) { ++total; return true; });
    mTruncated = stride > 1 || total > mMax;
    visit(stride, [&](uint32_t cell, bool outline)
    {
        if (static_cast<uint32_t>(mPrims.Size()) >= mMax) { return false; }
        InundationPrimitive p;
        p.cell = cell;
        p.kind = outline ? InundationPrimitive::Kind::Outline : InundationPrimitive::Kind::Fill;
        mPrims.Add(p);
        if (outline) { ++mOutlines; } else { ++mFills; }
        return true;
    });
    if (mTruncated) { mTruncatedThisWorld = true; }
    return true;
}

bool InundationOverlayPlan::TakeTruncationWarning()
{
    if (!mTruncatedThisWorld || mWarned) { return false; }
    mWarned = true;
    return true;
}

void InundationOverlayPlan::ResetWorld()
{
    mPrims.RemoveAll();
    mFills = 0;
    mOutlines = 0;
    mStride = 1;
    mTruncated = false;
    mTruncatedThisWorld = false;
    mWarned = false;
    mComputed = false;
}

}  // namespace CoW::Hydrology
