// TestManifestFootprint.cpp - ApplicationManifestV3 must stay small enough to copy/return by value
// on a default (1 MB main / 8 MB test) stack. It was 2.39 MB when every array was a fixed worst case.

#include <gtest/gtest.h>
#include <DiaApplicationFlow/Manifest/ApplicationManifestV3.h>

using namespace Dia::ApplicationFlow;

TEST(ManifestFootprint, ManifestIsSmall)
{
    EXPECT_LT(sizeof(ApplicationManifestV3), 128u * 1024u);
}

TEST(ManifestFootprint, ModuleDeclarationIsSmall)
{
    EXPECT_LT(sizeof(ModuleDeclaration), 512u);
}

TEST(ManifestFootprint, ModuleCanListMoreThanOldCaps)
{
    ProcessingUnitDeclaration pu;
    for (int i = 0; i < 100; ++i)
    {
        ModuleDeclaration m;
        for (int s = 0; s < 80; ++s) { m.stages.Add(Dia::Core::StringCRC("stage")); }
        for (int d = 0; d < 20; ++d) { m.dependencies.Add(Dia::Core::StringCRC("dep")); }
        pu.modules.Add(m);
    }
    EXPECT_EQ(pu.modules.Size(), 100u);
    EXPECT_EQ(pu.modules[99].stages.Size(), 80u);
    EXPECT_EQ(pu.modules[99].dependencies.Size(), 20u);
}

TEST(ManifestFootprint, MovedManifestKeepsContents)
{
    ApplicationManifestV3 a;
    ProcessingUnitDeclaration pu;
    pu.instanceId = Dia::Core::StringCRC("main");
    ModuleDeclaration m;
    m.instanceId = Dia::Core::StringCRC("mod");
    pu.modules.Add(m);
    a.processingUnits.Add(pu);
    StageDeclaration st;
    st.name = Dia::Core::StringCRC("s");
    st.transitions.Add(Dia::Core::StringCRC("t"));
    a.stages.Add(st);

    ApplicationManifestV3 b(std::move(a));
    ASSERT_EQ(b.processingUnits.Size(), 1u);
    EXPECT_EQ(b.processingUnits[0].modules.Size(), 1u);
    ASSERT_EQ(b.stages.Size(), 1u);
    EXPECT_EQ(b.stages[0].transitions.Size(), 1u);
}
