#include <World/Hydrology/Debug/BasinFullnessOverlayPlan.h>

#include <DraoiHexWorldHydrology/BasinCurve.h>
#include <DraoiHexWorldHydrology/HydrologySimulation.h>

#include <algorithm>
#include <cmath>
#include <vector>

namespace CoW::Hydrology {

namespace HH = Draoi::HexWorld::Hydrology;

float BasinFullnessValue(float volume, float capacity)
{
    if (!(capacity > 0.0f) || !std::isfinite(capacity) || !std::isfinite(volume)) { return 0.0f; }
    return std::min(1.0f, std::max(0.0f, volume / capacity));
}

BasinFullnessOverlayPlan::BasinFullnessOverlayPlan(uint32_t width, uint32_t height, uint32_t maxPrimitives)
    : mWidth(width), mHeight(height), mMax(maxPrimitives < 1 ? 1 : maxPrimitives)
{
    mPrims.Reserve(mMax);
}

bool BasinFullnessOverlayPlan::Update(uint64_t version, const BasinFullnessInput* basins, uint32_t basinCount)
{
    if (mComputed && version == mVersion) { return false; }
    mComputed = true;
    mVersion = version;
    ++mRecomputes;
    mPrims.RemoveAll();
    mStride = 1;
    mTruncated = false;
    if (mWidth == 0 || mHeight == 0 || basins == nullptr) { return true; }
    const uint32_t cellTotal = mWidth * mHeight;

    // f(cell, fullness) per kept footprint cell; returning false stops the walk.
    auto visit = [&](uint32_t stride, auto&& f)
    {
        for (uint32_t b = 0; b < basinCount; ++b)
        {
            const BasinFullnessInput& in = basins[b];
            if (in.cells == nullptr) { continue; }
            const float fullness = BasinFullnessValue(in.volume, in.capacity);
            for (uint32_t i = 0; i < in.cellCount; ++i)
            {
                const uint32_t cell = in.cells[i];
                if (cell >= cellTotal) { continue; }
                if (stride > 1 && ((cell % mWidth) % stride != 0 || (cell / mWidth) % stride != 0)) { continue; }
                if (!f(cell, fullness)) { return; }
            }
        }
    };

    uint32_t stride = 1;
    const uint32_t maxStride = std::max(mWidth, mHeight);
    for (;; ++stride)
    {
        uint32_t count = 0;
        visit(stride, [&](uint32_t, float) { ++count; return true; });
        if (count <= mMax || stride >= maxStride) { break; }
    }
    mStride = stride;

    uint32_t total = 0;
    visit(stride, [&](uint32_t, float) { ++total; return true; });
    mTruncated = stride > 1 || total > mMax;
    visit(stride, [&](uint32_t cell, float fullness)
    {
        if (static_cast<uint32_t>(mPrims.Size()) >= mMax) { return false; }
        BasinFullnessPrimitive p;
        p.cell = cell;
        p.fullness = fullness;
        mPrims.Add(p);
        return true;
    });
    if (mTruncated) { mTruncatedThisWorld = true; }
    return true;
}

bool BasinFullnessOverlayPlan::Update(uint64_t version, const HH::HydrologySimulation& sim, const HH::HydrologyParameters& params)
{
    if (mComputed && version == mVersion) { return false; }
    std::vector<BasinFullnessInput> inputs;
    if (sim.IsInitialised())
    {
        const HH::HydrologyTerrain& t = sim.Terrain();
        const uint32_t n = static_cast<uint32_t>(sim.WorkingBasins().Size());
        inputs.reserve(n);
        for (uint32_t i = 0; i < n; ++i)
        {
            const HH::BasinRecord& rec = t.basins[sim.WorkingBasins()[i]];
            HH::BasinCurve curve;
            curve.Build(t, rec, params.basinDepthScale);
            BasinFullnessInput in;
            in.cells = t.basinCells.Size() > 0 ? &t.basinCells[rec.firstCell] : nullptr;
            in.cellCount = rec.cellCount;
            in.volume = sim.Basins().volume[i];
            in.capacity = curve.Capacity();
            inputs.push_back(in);
        }
    }
    return Update(version, inputs.data(), static_cast<uint32_t>(inputs.size()));
}

bool BasinFullnessOverlayPlan::TakeTruncationWarning()
{
    if (!mTruncatedThisWorld || mWarned) { return false; }
    mWarned = true;
    return true;
}

void BasinFullnessOverlayPlan::ResetWorld()
{
    mPrims.RemoveAll();
    mStride = 1;
    mTruncated = false;
    mTruncatedThisWorld = false;
    mWarned = false;
    mComputed = false;
}

}  // namespace CoW::Hydrology
