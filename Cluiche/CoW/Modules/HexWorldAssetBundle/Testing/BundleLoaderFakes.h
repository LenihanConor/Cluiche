#pragma once
#include <Modules/HexWorldAssetBundle/BundleLoader.h>

#include <stdexcept>
#include <string>
#include <vector>

namespace CoW::Testing {

// Shared, ordered record of every call across fakes.
struct CallLog { std::vector<std::string> entries; };

// Participant that writes "<name>:Capture|Apply|IsReady" into a shared log. Unlike the Draoi
// FakeParticipant it keeps one global order, so cross-participant ordering can be asserted.
class LoggingParticipant : public Draoi::HexWorld::AssetBundle::IWorldAssetParticipant
{
public:
    LoggingParticipant(const char* kind, const char* packFormat, CallLog& log)
        : mName(kind), mKind(kind), mPackFormat(packFormat), mLog(log) {}

    void RefuseApply(const char* message) { mRefuse = true; mRefuseMessage = message; }
    void SetNotReadyCalls(uint32_t n) { mNotReady = n; }
    void SetCapture(const Json::Value& v) { mCapture = v; }
    void RefuseApplyWithoutMessage() { mRefuseSilently = true; }
    // Apply call number n (1-based) throws; 0 = never.
    void ThrowOnApplyCall(uint32_t n) { mThrowOnApply = n; }
    void ThrowOnCapture() { mThrowOnCapture = true; }
    void AddWarningsOnApply(uint32_t n) { mWarnings = n; }

    Dia::Core::StringCRC Kind() const override { return mKind; }
    Dia::Core::StringCRC PackFormat() const override
    {
        return mPackFormat.empty() ? Dia::Core::StringCRC::kZero : Dia::Core::StringCRC(mPackFormat.c_str());
    }
    bool Apply(const Json::Value& part, Draoi::HexWorld::AssetBundle::ApplyReport& report) override
    {
        mLog.entries.push_back(mName + ":Apply");
        mApplied.push_back(part);
        if (mThrowOnApply != 0 && mApplied.size() == mThrowOnApply) throw std::runtime_error("apply boom");
        for (uint32_t i = 0; i < mWarnings; ++i) report.AddWarning(("warn " + std::to_string(i)).c_str());
        if (mRefuseSilently) return false;
        if (mRefuse)
        {
            report.SetError(mRefuseMessage.c_str());
            return false;
        }
        return true;
    }
    Json::Value Capture() const override
    {
        mLog.entries.push_back(mName + ":Capture");
        if (mThrowOnCapture) throw std::runtime_error("capture boom");
        return mCapture;
    }
    bool IsReady(uint32_t) const override
    {
        mLog.entries.push_back(mName + ":IsReady");
        if (mNotReady > 0) { --mNotReady; return false; }
        return true;
    }

    std::vector<Json::Value> mApplied;

private:
    std::string mName;
    Dia::Core::StringCRC mKind;
    std::string mPackFormat;
    CallLog& mLog;
    bool mRefuse = false;
    bool mRefuseSilently = false;
    uint32_t mThrowOnApply = 0;
    bool mThrowOnCapture = false;
    uint32_t mWarnings = 0;
    std::string mRefuseMessage;
    mutable uint32_t mNotReady = 0;
    Json::Value mCapture;
};

class FakeTerrain : public ITerrainLoadSignal
{
public:
    // framesUntilDone polls return Pending before the result; 0 = result on the first poll.
    explicit FakeTerrain(uint32_t framesUntilDone = 0, bool fail = false, uint32_t revision = 7)
        : mFrames(framesUntilDone), mFail(fail), mRevision(revision) {}
    void NeverFinish() { mNever = true; }
    Result Poll() override
    {
        ++mPolls;
        if (mNever) return Result::Pending;
        if (mFrames > 0) { --mFrames; return Result::Pending; }
        return mFail ? Result::Failed : Result::Complete;
    }
    uint32_t WorldRevision() const override { return mRevision; }
    uint32_t mPolls = 0;
private:
    uint32_t mFrames;
    bool mFail;
    uint32_t mRevision;
    bool mNever = false;
};

struct FakeEventSink : IBundleEventSink
{
    struct Failure { uint32_t bundleId; uint32_t step; std::string message; };
    std::vector<uint32_t> loaded;
    std::vector<Failure> failed;
    void OnLoaded(uint32_t id) override { loaded.push_back(id); }
    void OnFailed(uint32_t id, uint32_t step, const std::string& m) override { failed.push_back({ id, step, m }); }
};

struct FakeClock
{
    double now = 0.0;
    std::function<double()> Fn() { return [this]() { return now; }; }
};

} // namespace CoW::Testing
