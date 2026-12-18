#include <gtest/gtest.h>
#include <memory>
#include <DraoiHexWorldAssetBundle/Testing/ParticipantContractTests.h>

using namespace Draoi::HexWorld::AssetBundle;
using namespace Draoi::HexWorld::AssetBundle::Testing;

namespace
{
    // Stateful fake: stores what it is given, refuses a value marked bad, ready once initialised.
    // The mBroken* flags break one contract rule each so the fixture can be shown to catch it.
    class StoringParticipant : public IWorldAssetParticipant
    {
    public:
        bool mIgnoreBadInput = false;      // accepts the bad value and stores it
        bool mSilentRefusal = false;       // refuses the bad value without a message
        bool mMutateOnBad = false;         // clears state before refusing
        bool mReadyRegresses = false;      // IsReady drops back to false after being true
        bool mMergeOnApply = false;        // second Apply merges into the first
        bool mReadyBeforeInit = false;     // always ready

        Dia::Core::StringCRC Kind() const override { return Dia::Core::StringCRC("contractfake"); }
        Dia::Core::StringCRC PackFormat() const override { return Dia::Core::StringCRC("contractfake.v1"); }

        bool Apply(const Json::Value& rawPart, ApplyReport& report) override
        {
            const bool bad = rawPart.isObject() && rawPart.isMember("bad");
            if (bad && !mIgnoreBadInput)
            {
                if (mMutateOnBad) { mState = Json::Value(Json::objectValue); }
                if (!mSilentRefusal) { report.SetError("bad value"); }
                return false;
            }
            if (mMergeOnApply)
            {
                for (const auto& name : rawPart.getMemberNames()) { mState[name] = rawPart[name]; }
            }
            else
            {
                mState = rawPart;
            }
            return true;
        }

        Json::Value Capture() const override { return mState; }

        bool IsReady(uint32_t rev) const override
        {
            if (mReadyBeforeInit) { return true; }
            const bool ready = mInitialisedRev == rev && mCalls++ < (mReadyRegresses ? 1u : 0xFFFFFFFFu);
            return ready;
        }

        void Initialise(uint32_t rev) { mInitialisedRev = rev; mCalls = 0; }

    private:
        Json::Value mState = Json::Value(Json::objectValue);
        uint32_t mInitialisedRev = 0;
        mutable uint32_t mCalls = 0;
    };

    Json::Value Obj(const char* key, int v)
    {
        Json::Value j(Json::objectValue);
        j[key] = v;
        return j;
    }

    ParticipantContractFactory MakeFactory(const char* name, void (*tweak)(StoringParticipant&))
    {
        ParticipantContractFactory f;
        f.mName = name;
        f.mCreate = [tweak]() {
            auto p = std::make_unique<StoringParticipant>();
            if (tweak) { tweak(*p); }
            return std::unique_ptr<IWorldAssetParticipant>(std::move(p));
        };
        f.mDefaultsEquivalent = Json::Value(Json::objectValue);
        f.mValue = Obj("a", 1);
        f.mSecondValue = Obj("b", 2);
        f.mBadValue = Obj("bad", 1);
        f.mRevision = 7;
        f.mInitialise = [](IWorldAssetParticipant& p, uint32_t rev) { static_cast<StoringParticipant&>(p).Initialise(rev); };
        return f;
    }

    bool HasFailureMentioning(const std::vector<std::string>& failures, const char* text)
    {
        for (const auto& f : failures) { if (f.find(text) != std::string::npos) { return true; } }
        return false;
    }
}

DRAOI_PARTICIPANT_CONTRACT_TESTS(ParticipantContractTests)

INSTANTIATE_TEST_SUITE_P(ParticipantContract, ParticipantContractTests,
    ::testing::Values(MakeFactory("StoringParticipant", nullptr)),
    ParticipantContractNameGenerator);

TEST(ParticipantContractNegative, ConformingFakePassesEveryCheck)
{
    EXPECT_TRUE(ParticipantContract::RunAll(MakeFactory("ok", nullptr)).empty());
}

TEST(ParticipantContractNegative, IgnoringBadInputIsCaught)
{
    auto f = MakeFactory("broken", [](StoringParticipant& p) { p.mIgnoreBadInput = true; });
    EXPECT_TRUE(HasFailureMentioning(ParticipantContract::CheckBadValue(f), "Apply"));
}

TEST(ParticipantContractNegative, SilentRefusalIsCaught)
{
    auto f = MakeFactory("broken", [](StoringParticipant& p) { p.mSilentRefusal = true; });
    EXPECT_TRUE(HasFailureMentioning(ParticipantContract::CheckBadValue(f), "message"));
}

TEST(ParticipantContractNegative, MutatingOnRefusalIsCaught)
{
    auto f = MakeFactory("broken", [](StoringParticipant& p) { p.mMutateOnBad = true; });
    f.mValue = Obj("a", 1);
    EXPECT_TRUE(HasFailureMentioning(ParticipantContract::CheckBadValue(f), "Capture"));
}

TEST(ParticipantContractNegative, NonMonotonicReadinessIsCaught)
{
    auto f = MakeFactory("broken", [](StoringParticipant& p) { p.mReadyRegresses = true; });
    EXPECT_TRUE(HasFailureMentioning(ParticipantContract::CheckReadiness(f), "stay"));
}

TEST(ParticipantContractNegative, ReadyBeforeInitialisationIsCaught)
{
    auto f = MakeFactory("broken", [](StoringParticipant& p) { p.mReadyBeforeInit = true; });
    EXPECT_TRUE(HasFailureMentioning(ParticipantContract::CheckReadiness(f), "before"));
}

TEST(ParticipantContractNegative, MergingSecondApplyIsCaught)
{
    auto f = MakeFactory("broken", [](StoringParticipant& p) { p.mMergeOnApply = true; });
    EXPECT_FALSE(ParticipantContract::CheckSecondApplyReplaces(f).empty());
}

TEST(ParticipantContractNegative, EmptyApplyChangingStateIsCaught)
{
    auto f = MakeFactory("ok", nullptr);
    f.mDefaultsEquivalent = Obj("zzz", 9); // a "defaults" value that is not a no-op for this fake
    EXPECT_FALSE(ParticipantContract::CheckDefaultsEquivalentChangesNothing(f).empty());
}

TEST(ParticipantContractNegative, MissingCreateHookIsReportedNotCrashed)
{
    ParticipantContractFactory f;
    f.mName = "empty";
    EXPECT_FALSE(ParticipantContract::RunAll(f).empty());
}
