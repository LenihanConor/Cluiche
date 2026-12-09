#include <DraoiHexWorldSimRunner/RecordingTrace.h>

#include <string>
#include <vector>

namespace Draoi::HexWorld::SimRunner
{
    namespace
    {
        class SingleRegion final : public IRegionMap
        {
        public:
            uint32_t RegionCount() const override { return 1; }
            uint32_t RegionOf(uint32_t) const override { return 0; }
        };
    }

    struct RecordingTrace::Impl
    {
        std::shared_ptr<const void> runData;
        struct Frame
        {
            bool               has = false;
            std::vector<float> values;
        };
        struct Layer
        {
            LayerId            id;
            std::string        name;
            std::vector<Frame> weeks;   // index = week - 1
        };

        Dia::Core::StringCRC simKind;
        const IWorldView*    world = nullptr;
        const IRegionMap*    regions = nullptr;
        SingleRegion         singleRegion;
        uint32_t             weekCount = 0;
        std::vector<Layer>   layers;

        const Layer* FindLayer(const LayerId& id) const
        {
            for (const Layer& l : layers)
            {
                if (l.id == id)
                {
                    return &l;
                }
            }
            return nullptr;
        }
    };

    RecordingTrace::RecordingTrace(Dia::Core::StringCRC simKind, const IWorldView& world)
        : mImpl(std::make_unique<Impl>())
    {
        mImpl->simKind = simKind;
        mImpl->world = &world;
    }

    RecordingTrace::~RecordingTrace() = default;

    void RecordingTrace::SetRunData(std::shared_ptr<const void> data)
    {
        mImpl->runData = std::move(data);
    }

    const void* RecordingTrace::RunData(Dia::Core::StringCRC simKind) const
    {
        return simKind == mImpl->simKind ? mImpl->runData.get() : nullptr;
    }

    void RecordingTrace::SetRegions(const IRegionMap* regions)
    {
        mImpl->regions = regions;
    }

    void RecordingTrace::BeginWeek()
    {
        ++mImpl->weekCount;
    }

    bool RecordingTrace::AppendLayer(LayerId layer, const char* name, const float* values, uint32_t count)
    {
        if (mImpl->weekCount == 0 || values == nullptr || count != mImpl->world->CellCount())
        {
            return false;
        }
        Impl::Layer* target = nullptr;
        for (Impl::Layer& l : mImpl->layers)
        {
            if (l.id == layer)
            {
                target = &l;
                break;
            }
        }
        if (target == nullptr)
        {
            mImpl->layers.emplace_back();
            target = &mImpl->layers.back();
            target->id = layer;
            target->name = (name != nullptr) ? name : "?";
        }
        if (target->weeks.size() < mImpl->weekCount)
        {
            target->weeks.resize(mImpl->weekCount);
        }
        Impl::Frame& frame = target->weeks[mImpl->weekCount - 1];
        if (frame.has)
        {
            return false;
        }
        frame.has = true;
        frame.values.assign(values, values + count);
        return true;
    }

    Dia::Core::StringCRC RecordingTrace::SimKind() const { return mImpl->simKind; }
    uint32_t RecordingTrace::WeekCount() const { return mImpl->weekCount; }

    bool RecordingTrace::Has(LayerId layer, uint32_t week) const
    {
        const Impl::Layer* l = mImpl->FindLayer(layer);
        return l != nullptr && week >= 1 && week <= l->weeks.size() && l->weeks[week - 1].has;
    }

    float RecordingTrace::Cell(LayerId layer, uint32_t week, uint32_t cell) const
    {
        const Impl::Layer* l = mImpl->FindLayer(layer);
        if (l == nullptr || week < 1 || week > l->weeks.size() || !l->weeks[week - 1].has || cell >= l->weeks[week - 1].values.size())
        {
            return 0.0f;
        }
        return l->weeks[week - 1].values[cell];
    }

    const char* RecordingTrace::LayerName(LayerId layer) const
    {
        const Impl::Layer* l = mImpl->FindLayer(layer);
        return l != nullptr ? l->name.c_str() : "?";
    }

    const IWorldView& RecordingTrace::World() const { return *mImpl->world; }

    const IRegionMap& RecordingTrace::Regions() const
    {
        return mImpl->regions != nullptr ? *mImpl->regions : static_cast<const IRegionMap&>(mImpl->singleRegion);
    }
}
