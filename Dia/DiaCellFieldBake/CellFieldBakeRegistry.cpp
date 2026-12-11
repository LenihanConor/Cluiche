#include <DiaCellFieldBake/CellFieldBakeRegistry.h>

#include <DiaCellLayers/CellLayerRegistry.h>
#include <DiaGraphics/CellField/CellGridDesc.h>

#include <cmath>
#include <cstring>
#include <utility>

namespace Dia::CellFieldBake
{
    InputScratch::InputScratch(InputScratch&& o) noexcept
        : mCellCount(o.mCellCount), mScalarCount(o.mScalarCount), mPrimary(o.mPrimary), mSecondary(o.mSecondary),
          mStorage(o.mStorage), mTable(o.mTable), mTemp(o.mTemp)
    {
        o.mCellCount = o.mScalarCount = 0;
        o.mPrimary = o.mSecondary = nullptr;
        o.mStorage = o.mTemp = nullptr;
        o.mTable = nullptr;
    }

    InputScratch& InputScratch::operator=(InputScratch&& o) noexcept
    {
        if (this != &o)
        {
            Release();
            new (this) InputScratch(std::move(o));
        }
        return *this;
    }

    void InputScratch::Release()
    {
        delete[] mPrimary;
        delete[] mSecondary;
        delete[] mStorage;
        delete[] mTable;
        delete[] mTemp;
        mPrimary = mSecondary = nullptr;
        mStorage = mTemp = nullptr;
        mTable = nullptr;
        mCellCount = mScalarCount = 0;
    }

    bool InputScratch::Resize(uint32_t cellCount, uint32_t scalarCount)
    {
        Release();
        if (cellCount == 0) return false;
        const uint64_t total = static_cast<uint64_t>(cellCount) * scalarCount;
        if (total > (1ull << 31)) return false;
        mPrimary = new uint8_t[cellCount]();
        mSecondary = new uint8_t[cellCount]();
        mTemp = new float[cellCount]();
        if (scalarCount > 0)
        {
            mStorage = new float[static_cast<size_t>(total)]();
            mTable = new const float*[scalarCount];
            for (uint32_t i = 0; i < scalarCount; ++i)
                mTable[i] = mStorage + static_cast<size_t>(i) * cellCount;
        }
        mCellCount = cellCount;
        mScalarCount = scalarCount;
        return true;
    }

    namespace
    {
        InputResult Fail(InputResult r, BakeInputs& out, Dia::Core::StringCRC* failedLayer, Dia::Core::StringCRC id)
        {
            out = BakeInputs();
            if (failedLayer) *failedLayer = id;
            return r;
        }

        // Reads a class layer through `temp` into dst; false when any value is not an integer in [0, cap).
        bool ReadClass(const Dia::CellLayers::CellLayerDesc& d, float* temp, uint32_t n, uint32_t cap, uint8_t* dst)
        {
            d.read(temp, n);
            for (uint32_t i = 0; i < n; ++i)
            {
                const float v = temp[i];
                if (!(v >= 0.0f) || v >= static_cast<float>(cap) || v != std::floor(v)) return false;   // NaN fails too
                dst[i] = static_cast<uint8_t>(v);
            }
            return true;
        }
    }

    InputResult GatherFromRegistry(const Dia::CellLayers::CellLayerRegistry& registry, const RegistryLayerIds& ids,
                                   InputScratch& scratch, BakeInputs& out, Dia::Core::StringCRC* failedLayer)
    {
        using Dia::Core::StringCRC;
        if (ids.scalarCount > 0 && ids.scalars == nullptr) return Fail(InputResult::NullArg, out, nullptr, StringCRC());

        const Dia::CellLayers::CellLayerDesc* prim = registry.Find(ids.primaryClass);
        if (!prim || !prim->read || !prim->grid) return Fail(InputResult::MissingLayer, out, failedLayer, ids.primaryClass);
        const Dia::CellLayers::CellLayerDesc* sec = registry.Find(ids.secondaryClass);
        if (!sec || !sec->read || !sec->grid) return Fail(InputResult::MissingLayer, out, failedLayer, ids.secondaryClass);

        // Look every scalar up first so MissingLayer wins over mismatch/read errors. Bounded by the registry capacity.
        const Dia::CellLayers::CellLayerDesc* scalarDescs[Dia::CellLayers::CellLayerRegistry::kMaxLayers];
        if (ids.scalarCount > Dia::CellLayers::CellLayerRegistry::kMaxLayers)
            return Fail(InputResult::NullArg, out, nullptr, StringCRC());
        for (uint32_t i = 0; i < ids.scalarCount; ++i)
        {
            const Dia::CellLayers::CellLayerDesc* d = registry.Find(ids.scalars[i]);
            if (!d || !d->read || !d->grid) return Fail(InputResult::MissingLayer, out, failedLayer, ids.scalars[i]);
            scalarDescs[i] = d;
        }

        const Dia::Graphics::CellGridDesc* grid = prim->grid;
        if (sec->grid != grid) return Fail(InputResult::GridMismatch, out, failedLayer, ids.secondaryClass);
        for (uint32_t i = 0; i < ids.scalarCount; ++i)
            if (scalarDescs[i]->grid != grid) return Fail(InputResult::GridMismatch, out, failedLayer, ids.scalars[i]);

        const uint32_t cells = static_cast<uint32_t>(grid->width) * grid->height;
        if (cells == 0) return Fail(InputResult::NullArg, out, nullptr, StringCRC());
        if (!scratch.Resize(cells, ids.scalarCount)) return Fail(InputResult::NullArg, out, nullptr, StringCRC());

        if (!ReadClass(*prim, scratch.Temp(), cells, kMaxPrimary, scratch.Primary()))
            return Fail(InputResult::TooManyClasses, out, failedLayer, ids.primaryClass);
        if (!ReadClass(*sec, scratch.Temp(), cells, kMaxSecondary, scratch.Secondary()))
            return Fail(InputResult::TooManyClasses, out, failedLayer, ids.secondaryClass);
        for (uint32_t i = 0; i < ids.scalarCount; ++i)
            scalarDescs[i]->read(scratch.Layer(i), cells);

        out = BakeInputs();
        out.grid = grid;
        out.primaryClass = scratch.Primary();
        out.secondaryClass = scratch.Secondary();
        out.scalarLayers = ids.scalarCount > 0 ? scratch.LayerTable() : nullptr;
        out.scalarCount = ids.scalarCount;
        return InputResult::Ok;
    }
}
