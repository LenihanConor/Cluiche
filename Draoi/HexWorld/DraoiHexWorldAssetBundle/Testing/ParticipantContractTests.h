#pragma once

#include <functional>
#include <memory>
#include <ostream>
#include <string>
#include <vector>
#include <gtest/gtest.h>
#include <DraoiHexWorldAssetBundle/IWorldAssetParticipant.h>

// Shared contract for IWorldAssetParticipant implementations. Every participant, whatever it
// carries, must behave the same way under Apply / Capture / IsReady. Participants instantiate the
// contract by supplying a factory (see ParticipantContractFactory); no world vocabulary lives here.
//
//   DRAOI_PARTICIPANT_CONTRACT_TESTS(MyParticipantContract)
//   INSTANTIATE_TEST_SUITE_P(MyParticipant, MyParticipantContract,
//       ::testing::Values(MakeMyFactory()), ParticipantContractNameGenerator);
//
// Each contract rule is also a plain function returning a list of failure descriptions, so a
// deliberately broken participant can be checked without leaving failing tests in the suite.
namespace Draoi::HexWorld::AssetBundle::Testing
{
    struct ParticipantContractFactory
    {
        using Participant = std::unique_ptr<IWorldAssetParticipant>;

        std::string mName = "unnamed";

        // Required. Builds a fresh participant over a small fixture world, not yet initialised.
        std::function<Participant()> mCreate;

        // Values the factory supplies. A null value skips the rule that needs it.
        Json::Value mDefaultsEquivalent;  // applying it must change nothing observable
        Json::Value mValue;               // a valid value; Capture() after Apply(mValue) equals it
        Json::Value mSecondValue;         // a valid value that differs from mValue
        Json::Value mBadValue;            // a value Apply must refuse

        // Optional hooks.
        uint32_t mRevision = 1;
        // Brings the participant to the ready state for a world revision. Absent -> readiness rule skipped.
        std::function<void(IWorldAssetParticipant&, uint32_t)> mInitialise;
        // Compares two captured values. Absent -> Json equality. Use it for diff-shaped values.
        std::function<bool(const Json::Value&, const Json::Value&)> mEquals;
        // Reduces a captured value before comparison (e.g. strips volatile fields). Absent -> identity.
        std::function<Json::Value(const Json::Value&)> mNormalise;

        friend void PrintTo(const ParticipantContractFactory& f, std::ostream* os) { *os << f.mName; }
    };

    namespace ParticipantContract
    {
        using Failures = std::vector<std::string>;

        inline bool Same(const ParticipantContractFactory& f, const Json::Value& a, const Json::Value& b)
        {
            const Json::Value na = f.mNormalise ? f.mNormalise(a) : a;
            const Json::Value nb = f.mNormalise ? f.mNormalise(b) : b;
            return f.mEquals ? f.mEquals(na, nb) : (na == nb);
        }

        inline ParticipantContractFactory::Participant Make(const ParticipantContractFactory& f, Failures& out)
        {
            ParticipantContractFactory::Participant p;
            if (f.mCreate) { p = f.mCreate(); }
            if (!p) { out.push_back("factory mCreate is missing or returned no participant"); }
            return p;
        }

        // 1. An empty / defaults-equivalent pack changes nothing observable.
        inline Failures CheckDefaultsEquivalentChangesNothing(const ParticipantContractFactory& f)
        {
            Failures out;
            auto p = Make(f, out);
            if (!p || f.mDefaultsEquivalent.isNull()) { return out; }
            // Compared against a fresh participant: the world's defaults are what Capture shows.
            const Json::Value before = p->Capture();
            ApplyReport report;
            if (!p->Apply(f.mDefaultsEquivalent, report))
            {
                out.push_back("Apply of the defaults-equivalent value was refused: " + report.mError);
            }
            if (!Same(f, before, p->Capture()))
            {
                out.push_back("Capture changed after applying the defaults-equivalent value");
            }
            return out;
        }

        // 2. Apply(x) then Capture() equals x.
        inline Failures CheckApplyThenCapture(const ParticipantContractFactory& f)
        {
            Failures out;
            auto p = Make(f, out);
            if (!p || f.mValue.isNull()) { return out; }
            ApplyReport report;
            if (!p->Apply(f.mValue, report))
            {
                out.push_back("Apply of a valid value was refused: " + report.mError);
                return out;
            }
            if (!Same(f, f.mValue, p->Capture())) { out.push_back("Capture differs from the applied value"); }
            return out;
        }

        // 3. A bad value: Apply returns false, the report carries a message, Capture is unchanged.
        inline Failures CheckBadValue(const ParticipantContractFactory& f)
        {
            Failures out;
            auto p = Make(f, out);
            if (!p || f.mBadValue.isNull()) { return out; }
            ApplyReport seed;
            if (!f.mValue.isNull()) { p->Apply(f.mValue, seed); }
            const Json::Value before = p->Capture();
            ApplyReport report;
            if (p->Apply(f.mBadValue, report)) { out.push_back("Apply must return false for a bad value"); }
            if (report.mError.empty()) { out.push_back("ApplyReport message must be non-empty after a refusal"); }
            if (!Same(f, before, p->Capture())) { out.push_back("Capture changed after a refused Apply"); }
            return out;
        }

        // 4. IsReady(rev) is false before initialisation, true after, and stays true.
        inline Failures CheckReadiness(const ParticipantContractFactory& f)
        {
            Failures out;
            auto p = Make(f, out);
            if (!p || !f.mInitialise) { return out; }
            if (p->IsReady(f.mRevision)) { out.push_back("IsReady must be false before initialisation"); }
            f.mInitialise(*p, f.mRevision);
            if (!p->IsReady(f.mRevision)) { out.push_back("IsReady must be true after initialisation"); }
            for (int i = 0; i < 3; ++i)
            {
                if (!p->IsReady(f.mRevision))
                {
                    out.push_back("IsReady must stay true once true");
                    break;
                }
            }
            return out;
        }

        // 5. A second Apply replaces the first completely.
        inline Failures CheckSecondApplyReplaces(const ParticipantContractFactory& f)
        {
            Failures out;
            auto p = Make(f, out);
            if (!p || f.mValue.isNull() || f.mSecondValue.isNull()) { return out; }
            ApplyReport r1, r2;
            if (!p->Apply(f.mValue, r1) || !p->Apply(f.mSecondValue, r2))
            {
                out.push_back("Apply of a valid value was refused");
                return out;
            }
            if (!Same(f, f.mSecondValue, p->Capture()))
            {
                out.push_back("Capture after a second Apply is not exactly the second value");
            }
            return out;
        }

        inline Failures RunAll(const ParticipantContractFactory& f)
        {
            Failures all;
            for (const Failures& part : { CheckDefaultsEquivalentChangesNothing(f), CheckApplyThenCapture(f),
                                          CheckBadValue(f), CheckReadiness(f), CheckSecondApplyReplaces(f) })
            {
                all.insert(all.end(), part.begin(), part.end());
            }
            return all;
        }

        inline std::string Join(const Failures& failures)
        {
            std::string s;
            for (const auto& f : failures) { s += f + "; "; }
            return s;
        }
    }
}

inline std::string ParticipantContractNameGenerator(
    const ::testing::TestParamInfo<Draoi::HexWorld::AssetBundle::Testing::ParticipantContractFactory>& info)
{
    std::string name = info.param.mName;
    for (char& c : name) { if (!isalnum(static_cast<unsigned char>(c))) { c = '_'; } }
    return name;
}

#define DRAOI_PARTICIPANT_CONTRACT_EXPECT_(checkFn)                                                            \
    const auto failures = ::Draoi::HexWorld::AssetBundle::Testing::ParticipantContract::checkFn(GetParam());   \
    EXPECT_TRUE(failures.empty()) << ::Draoi::HexWorld::AssetBundle::Testing::ParticipantContract::Join(failures)

// Defines the contract test cases under the fixture name Suite; pair with INSTANTIATE_TEST_SUITE_P.
#define DRAOI_PARTICIPANT_CONTRACT_TESTS(Suite)                                                                \
    class Suite : public ::testing::TestWithParam<                                                             \
                      ::Draoi::HexWorld::AssetBundle::Testing::ParticipantContractFactory> {};                 \
    TEST_P(Suite, FactoryBuildsAParticipant)                                                                   \
    {                                                                                                          \
        ASSERT_TRUE(static_cast<bool>(GetParam().mCreate));                                                    \
        EXPECT_NE(GetParam().mCreate(), nullptr);                                                              \
    }                                                                                                          \
    TEST_P(Suite, DefaultsEquivalentApplyChangesNothing)                                                       \
    { DRAOI_PARTICIPANT_CONTRACT_EXPECT_(CheckDefaultsEquivalentChangesNothing); }                             \
    TEST_P(Suite, ApplyThenCaptureRoundTrips)                                                                  \
    { DRAOI_PARTICIPANT_CONTRACT_EXPECT_(CheckApplyThenCapture); }                                             \
    TEST_P(Suite, BadValueIsRefusedWithMessageAndNoChange)                                                     \
    { DRAOI_PARTICIPANT_CONTRACT_EXPECT_(CheckBadValue); }                                                     \
    TEST_P(Suite, ReadinessIsMonotonic)                                                                        \
    { DRAOI_PARTICIPANT_CONTRACT_EXPECT_(CheckReadiness); }                                                    \
    TEST_P(Suite, SecondApplyReplacesFirst)                                                                    \
    { DRAOI_PARTICIPANT_CONTRACT_EXPECT_(CheckSecondApplyReplaces); }
