#pragma once

#include <string>
#include <vector>
#include <DraoiHexWorldAssetBundle/IWorldAssetParticipant.h>

namespace Draoi::HexWorld::AssetBundle::Testing
{
    // Test double: records calls in order, with configurable refusal, readiness delay and capture value.
    class FakeParticipant : public IWorldAssetParticipant
    {
    public:
        enum class CallType { Apply, Capture, IsReady };

        struct Call
        {
            CallType     mType = CallType::Apply;
            Json::Value  mPart;          // Apply argument
            uint32_t     mRevision = 0;  // IsReady argument
        };

        explicit FakeParticipant(const char* kind, const char* packFormat = "")
            : mKind(kind), mPackFormat(packFormat) {}

        void RefuseApply(const char* message) { mRefuse = true; mRefuseMessage = message; }
        void SetNotReadyCalls(uint32_t count) { mNotReadyRemaining = count; }
        void SetCaptureValue(const Json::Value& value) { mCaptureValue = value; }

        Dia::Core::StringCRC Kind() const override { return mKind; }
        Dia::Core::StringCRC PackFormat() const override
        {
            return mPackFormat.empty() ? Dia::Core::StringCRC::kZero : Dia::Core::StringCRC(mPackFormat.c_str());
        }

        bool Apply(const Json::Value& rawPart, ApplyReport& report) override
        {
            Call call;
            call.mType = CallType::Apply;
            call.mPart = rawPart;
            mCalls.push_back(call);
            if (mRefuse)
            {
                report.SetError(mRefuseMessage.c_str());
                return false;
            }
            return true;
        }

        Json::Value Capture() const override
        {
            Call call;
            call.mType = CallType::Capture;
            mCalls.push_back(call);
            return mCaptureValue;
        }

        bool IsReady(uint32_t worldRevision) const override
        {
            Call call;
            call.mType = CallType::IsReady;
            call.mRevision = worldRevision;
            mCalls.push_back(call);
            if (mNotReadyRemaining > 0)
            {
                --mNotReadyRemaining;
                return false;
            }
            return true;
        }

        mutable std::vector<Call> mCalls;

    private:
        Dia::Core::StringCRC mKind;
        std::string          mPackFormat;
        bool                 mRefuse = false;
        std::string          mRefuseMessage;
        mutable uint32_t     mNotReadyRemaining = 0;
        Json::Value          mCaptureValue;
    };
}
