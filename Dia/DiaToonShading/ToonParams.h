#pragma once

// toon parameter convention (Feature 1 Goal 3): one plain struct per technique, a dia.value_schema sidecar that owns
// every field's range and default, bound with ParamBinding, backed by a ParameterFile (so an AttributeSet that the
// Inspector / DiaAPI can tweak). Pack() snapshots the attributes then writes a FIXED vec4-slot uniform layout, so a
// change made through the AttributeSet shows up on the next Pack with no rebuild or reload.
//
// A technique struct T (standard-layout, plain members) provides:
//   static constexpr uint32_t kSlotCount;                           // vec4 slots in its uniform array
//   static void Bind(Dia::Attribute::ParamBinding<T>& binding);     // key -> member (no defaults in code)
//   void Pack(Dia::ToonShading::SlotWriter& out) const;             // documented layout, see the technique's header
//
// Clamping: ParameterFile::ApplyPack clamps an out-of-range value and adds one warning (reused, nothing new here).
// A value written straight to the AttributeSet is clamped silently when read (AttributeSet resolves within the
// schema range).
// Shader side: toon/params.sh reads the same layout. No world vocabulary (TOON-001).

#include <array>
#include <cstdint>

#include <DiaAttribute/ParamBinding.h>
#include <DiaAttribute/ParameterFile.h>
#include <DiaToonShading/ToonLog.h>
#include <DiaObservation/Log/DiaLog.h>

namespace Dia::ToonShading
{
    constexpr uint32_t kSlotComponents = 4;   // a vec4 slot

    // Writes values into a flat float array viewed as vec4 slots.
    class SlotWriter
    {
    public:
        SlotWriter(float* data, uint32_t slotCount) : mData(data), mSlotCount(slotCount) {}

        void Float(uint32_t slot, uint32_t comp, float v)
        {
            if (slot < mSlotCount && comp < kSlotComponents) mData[slot * kSlotComponents + comp] = v;
        }
        void Bool(uint32_t slot, uint32_t comp, bool v) { Float(slot, comp, v ? 1.0f : 0.0f); }
        void Int(uint32_t slot, uint32_t comp, int32_t v) { Float(slot, comp, static_cast<float>(v)); }

    private:
        float*   mData;
        uint32_t mSlotCount;
    };

    template<class T>
    class ToonParamBlock
    {
    public:
        static constexpr uint32_t kSlotCount = T::kSlotCount;
        using Packed = std::array<float, kSlotCount * kSlotComponents>;

        // Loads the sidecar strictly, binds every field and checks the binding covers the schema both ways.
        // Returns false (err set for a load failure; Report() non-clean for a binding gap) otherwise.
        bool Load(const char* sidecarText, const char* sidecarName, Dia::Attribute::ParamError& err)
        {
            if (!mFile.Load(sidecarText, sidecarName, nullptr, err))
            {
                DIA_LOG_ERROR(kLogChannel, "sidecar load failed: %s — %s", sidecarName, err.reason.AsCStr());
                return false;
            }
            T::Bind(mBinding);
            const bool clean = mBinding.Resolve(mFile.Schema(), mReport);
            if (!clean)
            {
                err.reason = Dia::Core::Containers::String256("binding does not cover the sidecar");
                DIA_LOG_ERROR(kLogChannel, "binding failure for sidecar: %s — %s", sidecarName, err.reason.AsCStr());
            }
            return clean;
        }

        // Lenient parameter-file pack: out-of-range values clamp with one warning each.
        bool ApplyPack(const Json::Value& pack, Dia::Attribute::ParamWarnings& warn, Dia::Attribute::ParamError& err)
        {
            return mFile.ApplyPack(pack, warn, err);
        }

        // The backing set: tweak a field here (as the Inspector would) and the next Pack reflects it.
        Dia::Attribute::AttributeSet&       Attributes()       { return mFile.Values(); }
        const Dia::Attribute::AttributeSet& Attributes() const { return mFile.Values(); }
        const Dia::Attribute::ParameterFile& File() const { return mFile; }
        const Dia::Attribute::BindingReport& Report() const { return mReport; }
        const Dia::Attribute::ParamBinding<T>& Binding() const { return mBinding; }

        // Resolved attribute values copied into the plain struct.
        const T& Snapshot()
        {
            mBinding.Snapshot(mFile.Values(), mValues);
            return mValues;
        }

        // Snapshot, then write the fixed uniform layout.
        Packed Pack()
        {
            Snapshot();
            Packed out{};
            SlotWriter w(out.data(), kSlotCount);
            mValues.Pack(w);
            return out;
        }

    private:
        Dia::Attribute::ParameterFile      mFile;
        Dia::Attribute::ParamBinding<T>    mBinding;
        Dia::Attribute::BindingReport      mReport;
        T                                  mValues{};
    };
}
