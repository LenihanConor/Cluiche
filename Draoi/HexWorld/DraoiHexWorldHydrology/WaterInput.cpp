#include <DraoiHexWorldHydrology/WaterInput.h>

#include <cmath>

namespace Draoi::HexWorld::Hydrology {

namespace
{
using Dia::Core::Containers::DynamicArray;

bool ValidWater(float w) { return std::isfinite(w) && w >= 0.0f; }
bool ValidTemp(float t)  { return std::isfinite(t) && t >= 0.0f && t <= 1.0f; }

void Fill(DynamicArray<float>& a, uint32_t n, float v)
{
    a.RemoveAll();
    if (n > 0) a.Reserve(n);
    for (uint32_t i = 0; i < n; ++i) a.Add(v);
}
}

FixedWaterInput::FixedWaterInput(uint32_t cellCount) : mCellCount(cellCount)
{
    mWater.Reserve(1); mWater.Add(0.0f);
    mTemp.Reserve(1);  mTemp.Add(0.0f);
    Fill(mWaterCells, cellCount, 0.0f);
    Fill(mTempCells, cellCount, 0.0f);
    Fill(mZeroCells, cellCount, 0.0f);
}

bool FixedWaterInput::SetConstant(float waterToGround, float temperature)
{
    if (!ValidWater(waterToGround) || !ValidTemp(temperature)) return false;
    mWater.RemoveAll(); mWater.Reserve(1); mWater.Add(waterToGround);
    mTemp.RemoveAll();  mTemp.Reserve(1);  mTemp.Add(temperature);
    return true;
}

bool FixedWaterInput::SetScript(const DynamicArray<float>& weeklyWater, const DynamicArray<float>& weeklyTemp)
{
    const unsigned int n = weeklyWater.Size();
    if (n == 0 || n != weeklyTemp.Size()) return false;
    for (unsigned int i = 0; i < n; ++i)
        if (!ValidWater(weeklyWater[i]) || !ValidTemp(weeklyTemp[i])) return false;
    mWater.RemoveAll(); mTemp.RemoveAll();
    mWater.Reserve(n); mTemp.Reserve(n);
    for (unsigned int i = 0; i < n; ++i) { mWater.Add(weeklyWater[i]); mTemp.Add(weeklyTemp[i]); }
    return true;
}

WaterInput FixedWaterInput::ForWeek(uint32_t week) const
{
    const unsigned int idx = week % mWater.Size();
    for (uint32_t i = 0; i < mCellCount; ++i)
    {
        mWaterCells[i] = mWater[idx];
        mTempCells[i]  = mTemp[idx];
    }
    WaterInput in;
    in.waterToGround = mCellCount ? &mWaterCells[0] : nullptr;
    in.temperature   = mCellCount ? &mTempCells[0] : nullptr;
    in.snowPack      = mCellCount ? &mZeroCells[0] : nullptr;
    in.glacierInput  = in.snowPack;
    in.week          = static_cast<uint8_t>(week % 52);
    return in;
}

}
