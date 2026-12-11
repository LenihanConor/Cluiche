// Test double: an ICheck whose outcome a test scripts. With needsComparison it compares the first required layer of
// the primary and comparison traces cell by cell (any difference fails it), which proves comparison wiring.
#pragma once

#include <DraoiHexWorldSimRunner/CheckTypes.h>

#include <cmath>
#include <limits>

namespace Draoi::HexWorld::SimRunner::Testing
{
    class ScriptedCheck final : public ICheck
    {
    public:
        explicit ScriptedCheck(const char* id, CheckKind kind = CheckKind::Hard, CheckState result = CheckState::Pass)
            : mId(id), mKind(kind), mResult(result) {}

        ScriptedCheck& Layer(LayerId layer) { mReq.layers.Add(layer); return *this; }
        ScriptedCheck& MinWeeks(uint32_t weeks) { mReq.minWeeks = weeks; return *this; }
        ScriptedCheck& NeedsComparison() { mReq.needsComparison = true; return *this; }
        ScriptedCheck& FixedMeasured(double value) { mFixed = value; return *this; }   // else measured = sum of the first layer
        ScriptedCheck& Result(CheckState state) { mResult = state; return *this; }

        Dia::Core::StringCRC Id() const override { return mId; }
        uint8_t              Test() const override { return 1; }
        CheckKind            Kind() const override { return mKind; }
        CheckRequirements    Requirements() const override { return mReq; }
        CheckResult Evaluate(const CheckInputs& in) const override
        {
            ++mCalls;
            CheckResult r;
            r.id = mId;
            r.test = 1;
            r.kind = mKind;
            r.state = mResult;
            r.threshold = 1.0;
            r.measured = std::isnan(mFixed) ? Sum(in.primary) : mFixed;
            if (mReq.needsComparison && in.comparison != nullptr && mReq.layers.Size() > 0)
            {
                const LayerId layer = mReq.layers[0];
                bool same = in.primary.WeekCount() == in.comparison->WeekCount();
                const uint32_t cells = in.primary.World().CellCount();
                for (uint32_t w = 1; same && w <= in.primary.WeekCount(); ++w)
                    for (uint32_t c = 0; same && c < cells; ++c)
                        same = in.primary.Cell(layer, w, c) == in.comparison->Cell(layer, w, c);
                r.state = same ? CheckState::Pass : (mKind == CheckKind::Hard ? CheckState::Fail : CheckState::MagnitudeMiss);
            }
            r.detail.SetText("scripted");
            if (mKind == CheckKind::Hard && r.state == CheckState::Fail) r.reopenSection.SetText("sec-1");
            return r;
        }
        mutable int mCalls = 0;

    private:
        double Sum(const IWorldSimTrace& t) const
        {
            if (mReq.layers.Size() == 0) return 0.0;
            double s = 0.0;
            for (uint32_t w = 1; w <= t.WeekCount(); ++w)
                for (uint32_t c = 0; c < t.World().CellCount(); ++c) s += t.Cell(mReq.layers[0], w, c);
            return s;
        }

        Dia::Core::StringCRC mId;
        CheckKind            mKind;
        CheckState           mResult;
        CheckRequirements    mReq;
        double               mFixed = std::numeric_limits<double>::quiet_NaN();
    };
}
