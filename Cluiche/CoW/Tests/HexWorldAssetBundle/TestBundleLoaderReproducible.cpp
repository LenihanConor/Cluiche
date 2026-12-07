#include "pch.h"
#include <gtest/gtest.h>
#include <Modules/HexWorldAssetBundle/Testing/BundleLoaderFixture.h>
#include <DiaAttribute/AssetEnvelope.h>

using namespace CoW;
using namespace CoW::Testing;

TEST(TestBundleLoaderReproducible, SameBundleTwiceGivesByteEqualApplyArguments)
{
    BundleLoaderFixture f;
    BundleLoader loader(f.seams);
    std::string err;
    ASSERT_TRUE(loader.RequestLoad("isle", err));
    RunToEnd(loader, f);
    ASSERT_EQ(loader.State(), BundleLoadState::Done);
    ASSERT_TRUE(loader.RequestLoad("isle", err));
    RunToEnd(loader, f);
    ASSERT_EQ(loader.State(), BundleLoadState::Done);

    LoggingParticipant* all[] = { &f.weather, &f.ecology, &f.hydro, &f.terrain, &f.start };
    for (LoggingParticipant* p : all)
    {
        ASSERT_EQ(p->mApplied.size(), 2u);
        EXPECT_EQ(Dia::Attribute::SerialiseStable(p->mApplied[0]),
                  Dia::Attribute::SerialiseStable(p->mApplied[1]));
    }
    EXPECT_EQ(f.events.loaded.size(), 2u);
}
