#include <World/Hydrology/Debug/FlowArrowsOverlayPlan.h>

#include <DraoiHexWorldHydrology/HydrologySimulation.h>

#include <algorithm>
#include <cmath>

namespace CoW::Hydrology {

float FlowArrowMagnitude(float flow, float scale)
{
    if (!(scale > 0.0f) || !std::isfinite(scale) || !std::isfinite(flow)) { return 0.0f; }
    return std::min(1.0f, std::max(0.0f, flow / scale));
}

FlowArrowsOverlayPlan::FlowArrowsOverlayPlan(uint32_t width, uint32_t height, uint32_t maxPrimitives)
    : mWidth(width), mHeight(height), mMax(maxPrimitives < 1 ? 1 : maxPrimitives)
{
    mPrims.Reserve(mMax);
}

void FlowArrowsOverlayPlan::SetConfig(float scale, float threshold)
{
    if (!(scale > 0.0f) || !std::isfinite(scale) || !(threshold >= 0.0f) || !std::isfinite(threshold)) { return; }
    if (scale == mScale && threshold == mThreshold) { return; }
    mScale = scale;
    mThreshold = threshold;
    mComputed = false;
}

bool FlowArrowsOverlayPlan::Update(uint64_t version, const float* riverFlow, const uint8_t* flowDirection)
{
    if (mComputed && version == mVersion) { return false; }
    mComputed = true;
    mVersion = version;
    ++mRecomputes;
    mPrims.RemoveAll();
    mStride = 1;
    mTruncated = false;
    if (mWidth == 0 || mHeight == 0 || riverFlow == nullptr || flowDirection == nullptr) { return true; }

    // f(cell) per qualifying cell kept at `stride`; returning false stops the walk.
    auto visit = [&](uint32_t stride, auto&& f)
    {
        for (uint32_t row = 0; row < mHeight; row += stride)
        {
            for (uint32_t col = 0; col < mWidth; col += stride)
            {
                const uint32_t cell = row * mWidth + col;
                if (flowDirection[cell] > 5) { continue; }
                if (!(riverFlow[cell] >= mThreshold)) { continue; }   // also rejects NaN
                if (!f(cell)) { return; }
            }
        }
    };

    uint32_t stride = 1;
    const uint32_t maxStride = std::max(mWidth, mHeight);
    for (;; ++stride)
    {
        uint32_t count = 0;
        visit(stride, [&](uint32_t) { ++count; return true; });
        if (count <= mMax || stride >= maxStride) { break; }
    }
    mStride = stride;

    uint32_t total = 0;
    visit(stride, [&](uint32_t) { ++total; return true; });
    mTruncated = stride > 1 || total > mMax;
    visit(stride, [&](uint32_t cell)
    {
        if (static_cast<uint32_t>(mPrims.Size()) >= mMax) { return false; }
        FlowArrowPrimitive p;
        p.cell = cell;
        p.direction = flowDirection[cell];
        p.flow = riverFlow[cell];
        p.magnitude = FlowArrowMagnitude(p.flow, mScale);
        mPrims.Add(p);
        return true;
    });
    if (mTruncated) { mTruncatedThisWorld = true; }
    return true;
}

bool FlowArrowsOverlayPlan::Update(uint64_t version, const Draoi::HexWorld::Hydrology::HydrologySimulation& sim)
{
    if (mComputed && version == mVersion) { return false; }
    const uint32_t n = mWidth * mHeight;
    if (!sim.IsInitialised() || sim.Fields().riverFlow.Size() < n || sim.FlowDirection().Size() < n)
    {
        return Update(version, nullptr, nullptr);
    }
    return Update(version, &sim.Fields().riverFlow[0], &sim.FlowDirection()[0]);
}

bool FlowArrowsOverlayPlan::TakeTruncationWarning()
{
    if (!mTruncatedThisWorld || mWarned) { return false; }
    mWarned = true;
    return true;
}

void FlowArrowsOverlayPlan::ResetWorld()
{
    mPrims.RemoveAll();
    mStride = 1;
    mTruncated = false;
    mTruncatedThisWorld = false;
    mWarned = false;
    mComputed = false;
}

}  // namespace CoW::Hydrology
