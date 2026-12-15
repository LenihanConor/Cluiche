#pragma once

#include "CellFieldBake.h"

#include <cstdint>

// Optional per-tile post-pass run by BakeWorld / BakedWorld on the worker that baked the tile.
namespace Dia::CellFieldBake
{
    class ITilePostPass
    {
    public:
        virtual ~ITilePostPass() = default;

        // Cells of influence beyond a changed cell; dilates AffectedRect for incremental rebakes.
        virtual float    InfluenceRadius() const = 0;
        // Bytes per texel of the pass's own world-sized arrays (feeds ChooseTexelsPerUnit).
        virtual uint32_t ExtraBytesPerTexel() const = 0;
        // Called once per world bake with the texel grid size, before any Run. Stages the new world-sized arrays:
        // Run writes to them, and any live arrays from an earlier bake stay untouched until CommitAllocate.
        virtual void     Allocate(uint32_t texW, uint32_t texH) = 0;
        // The fresh bake succeeded: the staged arrays (sized by Allocate) replace the live arrays.
        virtual void     CommitAllocate() = 0;
        // The fresh bake failed: drop the staged arrays; live arrays and any pending rebake are untouched.
        virtual void     DiscardAllocate() = 0;
        // After the bake of `region`, on the same worker. Reads/modifies the tile's scalars, writes own arrays.
        // Called concurrently for DIFFERENT regions.
        virtual void     Run(const TexelRect& region, const BakeParams& params, BakedFields& tile) = 0;
        // A rebake starts with nothing pending: subsequent Run calls write to pending storage.
        virtual void     RebakeBegin() = 0;
        // Pending results become live for `changed` (bounding rect of committed tiles).
        virtual void     Commit(const TexelRect& changed) = 0;
        // Drop pending results ; live untouched.
        virtual void     Discard() = 0;
        virtual uint64_t Hash() const = 0;
    };

    // Non-owning ordered list; passes must outlive the world that uses them.
    struct PostPassList
    {
        ITilePostPass* const* passes = nullptr;
        uint32_t count = 0;

        // False for count > 0 with a null array or any null element. BakeWorld / BakedWorld::Bake reject such a list.
        bool IsValid() const
        {
            if (count == 0)
                return true;
            if (passes == nullptr)
                return false;
            for (uint32_t i = 0; i < count; ++i)
                if (passes[i] == nullptr)
                    return false;
            return true;
        }

        // The aggregates below skip null entries (and a null array), so they are safe on an invalid list.
        float MaxInfluenceRadius() const
        {
            float r = 0.0f;
            for (uint32_t i = 0; passes != nullptr && i < count; ++i)
            {
                if (passes[i] == nullptr) continue;
                const float v = passes[i]->InfluenceRadius();
                if (v > r) r = v;
            }
            return r;
        }
        uint32_t TotalExtraBytesPerTexel() const
        {
            uint32_t b = 0;
            for (uint32_t i = 0; passes != nullptr && i < count; ++i)
                if (passes[i] != nullptr) b += passes[i]->ExtraBytesPerTexel();
            return b;
        }
    };
}
