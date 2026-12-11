// RecordingTrace: the IWorldSimTrace the runner fills week by week from an adapter's committed layers.
#pragma once

#include <DraoiHexWorldSimRunner/WorldSimTrace.h>

#include <DiaCore/CRC/StringCRC.h>

#include <cstdint>
#include <memory>

namespace Draoi::HexWorld::SimRunner
{
    class RecordingTrace final : public IWorldSimTrace
    {
    public:
        // `world` is not owned and must outlive the trace.
        RecordingTrace(Dia::Core::StringCRC simKind, const IWorldView& world);
        ~RecordingTrace() override;
        RecordingTrace(const RecordingTrace&) = delete;
        RecordingTrace& operator=(const RecordingTrace&) = delete;

        // Not owned. Null (the default) reports a single region.
        void SetRegions(const IRegionMap* regions);

        // Run data the adapter supplied (see IWorldSimTrace::RunData). The trace shares ownership, so the data lives as long
        // as the trace. Null clears it.
        void SetRunData(std::shared_ptr<const void> data);

        // Opens the next week (WeekCount() grows by one).
        void BeginWeek();

        // Appends one layer's cell values to the open week. False (nothing stored) when no week is open, `count` is not
        // the world's cell count, or the layer was already appended this week.
        bool AppendLayer(LayerId layer, const char* name, const float* values, uint32_t count);

        // IWorldSimTrace
        Dia::Core::StringCRC SimKind() const override;
        uint32_t     WeekCount() const override;
        bool         Has(LayerId layer, uint32_t week) const override;
        float        Cell(LayerId layer, uint32_t week, uint32_t cell) const override;   // 0 when absent
        const char*  LayerName(LayerId layer) const override;
        const IWorldView& World() const override;
        const IRegionMap& Regions() const override;
        const void*  RunData(Dia::Core::StringCRC simKind) const override;

    private:
        struct Impl;
        std::unique_ptr<Impl> mImpl;
    };
}
