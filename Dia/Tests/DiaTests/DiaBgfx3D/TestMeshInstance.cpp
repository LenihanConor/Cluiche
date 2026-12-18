// TestMeshInstance.cpp - MeshInstance layout (AC 1), InstancedMeshRenderer CPU-side static-set
// rules (AC 6) and the variant colour table. No bgfx needed.

#include <gtest/gtest.h>
#include <DiaBgfx3D/InstancedMeshRenderer.h>
#include <DiaBgfx3D/InstanceBuffer.h>

#include <cstddef>
#include <cstdio>
#include <vector>

using namespace Dia::Bgfx3D;
using Dia::Core::StringCRC;

namespace
{
    std::vector<MeshInstance> Make(uint32_t n, float x = 1.0f)
    {
        std::vector<MeshInstance> v(n);
        for (auto& i : v) { i = MeshInstance{}; i.x = x; }
        return v;
    }
}

TEST(MeshInstance, SizeIs32AndMultipleOf16)
{
    EXPECT_EQ(32u, sizeof(MeshInstance));
    EXPECT_EQ(0u, sizeof(MeshInstance) % 16u);
}

TEST(MeshInstance, FieldOffsetsMatchSpec)
{
    EXPECT_EQ(0u, offsetof(MeshInstance, x));
    EXPECT_EQ(4u, offsetof(MeshInstance, y));
    EXPECT_EQ(8u, offsetof(MeshInstance, z));
    EXPECT_EQ(12u, offsetof(MeshInstance, scale));
    EXPECT_EQ(16u, offsetof(MeshInstance, yaw));
    EXPECT_EQ(20u, offsetof(MeshInstance, tint));
    EXPECT_EQ(24u, offsetof(MeshInstance, variant));
    EXPECT_EQ(26u, offsetof(MeshInstance, flags));
    EXPECT_EQ(28u, offsetof(MeshInstance, reserved));
}

TEST(MeshInstance, StaticSetAcceptedAndCounted)
{
    InstancedMeshRenderer r;
    auto v = Make(10);
    EXPECT_TRUE(r.SetStaticInstances(StringCRC("rock"), v.data(), 10));
    EXPECT_EQ(10u, r.StaticCount(StringCRC("rock")));
    EXPECT_EQ(1u, r.MeshIdCount());
    EXPECT_EQ(0u, r.StaticCount(StringCRC("tree")));
}

TEST(MeshInstance, NullWithCountRejectedPreviousKept)
{
    InstancedMeshRenderer r;
    auto v = Make(5);
    ASSERT_TRUE(r.SetStaticInstances(StringCRC("rock"), v.data(), 5));
    EXPECT_FALSE(r.SetStaticInstances(StringCRC("rock"), nullptr, 3));
    EXPECT_EQ(5u, r.StaticCount(StringCRC("rock")));
}

TEST(MeshInstance, NullWithCountRejectedForNewIdAddsNothing)
{
    InstancedMeshRenderer r;
    EXPECT_FALSE(r.SetStaticInstances(StringCRC("rock"), nullptr, 3));
    EXPECT_EQ(0u, r.MeshIdCount());
}

TEST(MeshInstance, OverLimitRejectedPreviousKept)
{
    InstancedMeshRenderer r;
    auto v = Make(kMaxInstances + 1);
    auto small = Make(4);
    ASSERT_TRUE(r.SetStaticInstances(StringCRC("rock"), small.data(), 4));
    EXPECT_FALSE(r.SetStaticInstances(StringCRC("rock"), v.data(), kMaxInstances + 1));
    EXPECT_EQ(4u, r.StaticCount(StringCRC("rock")));
}

TEST(MeshInstance, ExactlyMaxAccepted)
{
    InstancedMeshRenderer r;
    auto v = Make(kMaxInstances);
    EXPECT_TRUE(r.SetStaticInstances(StringCRC("rock"), v.data(), kMaxInstances));
    EXPECT_EQ(kMaxInstances, r.StaticCount(StringCRC("rock")));
}

TEST(MeshInstance, ZeroCountClearsAndReturnsTrue)
{
    InstancedMeshRenderer r;
    auto v = Make(5);
    ASSERT_TRUE(r.SetStaticInstances(StringCRC("rock"), v.data(), 5));
    EXPECT_TRUE(r.SetStaticInstances(StringCRC("rock"), nullptr, 0));
    EXPECT_EQ(0u, r.StaticCount(StringCRC("rock")));
    EXPECT_EQ(0u, r.MeshIdCount());
    // Clearing an unknown id is a valid no-op.
    EXPECT_TRUE(r.SetStaticInstances(StringCRC("nothing"), nullptr, 0));
}

TEST(MeshInstance, ReplaceShrinksAndGrows)
{
    InstancedMeshRenderer r;
    auto a = Make(8);
    auto b = Make(3);
    ASSERT_TRUE(r.SetStaticInstances(StringCRC("rock"), a.data(), 8));
    ASSERT_TRUE(r.SetStaticInstances(StringCRC("rock"), b.data(), 3));
    EXPECT_EQ(3u, r.StaticCount(StringCRC("rock")));
    EXPECT_EQ(1u, r.MeshIdCount());
}

TEST(MeshInstance, TwoMeshIdsIndependent)
{
    InstancedMeshRenderer r;
    auto a = Make(2);
    auto b = Make(7);
    ASSERT_TRUE(r.SetStaticInstances(StringCRC("rock"), a.data(), 2));
    ASSERT_TRUE(r.SetStaticInstances(StringCRC("tree"), b.data(), 7));
    EXPECT_EQ(2u, r.MeshIdCount());
    EXPECT_EQ(2u, r.StaticCount(StringCRC("rock")));
    EXPECT_EQ(7u, r.StaticCount(StringCRC("tree")));
    EXPECT_TRUE(r.SetStaticInstances(StringCRC("rock"), nullptr, 0));
    EXPECT_EQ(0u, r.StaticCount(StringCRC("rock")));
    EXPECT_EQ(7u, r.StaticCount(StringCRC("tree")));
    EXPECT_EQ(1u, r.MeshIdCount());
}

TEST(MeshInstance, SixtyFifthMeshIdRejected)
{
    InstancedMeshRenderer r;
    auto v = Make(1);
    char name[16];
    for (uint32_t i = 0; i < kMaxInstancedMeshIds; ++i)
    {
        std::snprintf(name, sizeof(name), "mesh%u", i);
        ASSERT_TRUE(r.SetStaticInstances(StringCRC(name), v.data(), 1)) << i;
    }
    EXPECT_EQ(kMaxInstancedMeshIds, r.MeshIdCount());
    EXPECT_FALSE(r.SetStaticInstances(StringCRC("one_too_many"), v.data(), 1));
    EXPECT_EQ(kMaxInstancedMeshIds, r.MeshIdCount());
    // An existing id can still be replaced at the cap.
    EXPECT_TRUE(r.SetStaticInstances(StringCRC("mesh0"), v.data(), 1));
    // Clearing frees a slot.
    EXPECT_TRUE(r.SetStaticInstances(StringCRC("mesh0"), nullptr, 0));
    EXPECT_TRUE(r.SetStaticInstances(StringCRC("one_too_many"), v.data(), 1));
}

TEST(MeshInstance, VariantTableSetAndClear)
{
    InstancedMeshRenderer r;
    const uint32_t t[3] = { 0x11111111u, 0x22222222u, 0x33333333u };
    EXPECT_TRUE(r.SetVariantColours(t, 3));
    EXPECT_EQ(3u, r.VariantCount());
    EXPECT_EQ(0x22222222u, r.VariantTable()[1]);
    EXPECT_TRUE(r.SetVariantColours(nullptr, 0));
    EXPECT_EQ(0u, r.VariantCount());
}

TEST(MeshInstance, VariantTableRejectsNullAndOverCapKeepingPrevious)
{
    InstancedMeshRenderer r;
    const uint32_t t[2] = { 5u, 6u };
    ASSERT_TRUE(r.SetVariantColours(t, 2));
    EXPECT_FALSE(r.SetVariantColours(nullptr, 2));
    EXPECT_EQ(2u, r.VariantCount());
    std::vector<uint32_t> big(kMaxMeshVariants + 1, 7u);
    EXPECT_FALSE(r.SetVariantColours(big.data(), kMaxMeshVariants + 1));
    EXPECT_EQ(2u, r.VariantCount());
    EXPECT_EQ(6u, r.VariantTable()[1]);
    std::vector<uint32_t> full(kMaxMeshVariants, 9u);
    EXPECT_TRUE(r.SetVariantColours(full.data(), kMaxMeshVariants));
    EXPECT_EQ(kMaxMeshVariants, r.VariantCount());
}

TEST(MeshInstance, ResolveVariantColour)
{
    const uint32_t t[3] = { 0xAAu, 0xBBu, 0xCCu };
    uint32_t out = 0xDEADu;
    EXPECT_FALSE(ResolveVariantColour(t, 3, 0, out));
    EXPECT_EQ(0xDEADu, out);
    EXPECT_TRUE(ResolveVariantColour(t, 3, 1, out));
    EXPECT_EQ(0xBBu, out);
    EXPECT_TRUE(ResolveVariantColour(t, 3, 2, out));
    EXPECT_EQ(0xCCu, out);
    out = 0xDEADu;
    EXPECT_FALSE(ResolveVariantColour(t, 3, 3, out));
    EXPECT_FALSE(ResolveVariantColour(t, 3, 65535, out));
    EXPECT_FALSE(ResolveVariantColour(nullptr, 0, 1, out));
    EXPECT_FALSE(ResolveVariantColour(t, 0, 1, out));
    EXPECT_EQ(0xDEADu, out);
}
