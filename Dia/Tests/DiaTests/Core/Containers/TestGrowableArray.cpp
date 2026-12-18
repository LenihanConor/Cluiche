// TestGrowableArray.cpp - Google Test unit tests for GrowableArray
//
// GrowableArray is the heap-backed, grow-on-demand array with the DynamicArrayC method names.

#include <gtest/gtest.h>
#include <DiaCore/Containers/Arrays/GrowableArray.h>
#include <DiaCore/Containers/Arrays/DynamicArrayC.h>

#include <string>

using namespace Dia::Core::Containers;

TEST(GrowableArray, DefaultConstruction_IsEmptyAndNeverFull)
{
    GrowableArray<int> a;
    EXPECT_TRUE(a.IsEmpty());
    EXPECT_EQ(a.Size(), 0u);
    EXPECT_FALSE(a.IsFull());
}

TEST(GrowableArray, Add_GrowsPastAnyFixedCapacity)
{
    GrowableArray<int> a;
    for (int i = 0; i < 1000; ++i) { a.Add(i); }

    ASSERT_EQ(a.Size(), 1000u);
    for (int i = 0; i < 1000; ++i) { EXPECT_EQ(a[i], i); }
    EXPECT_FALSE(a.IsFull());
}

TEST(GrowableArray, Add_OfOwnElement_SurvivesReallocation)
{
    GrowableArray<std::string> a;
    a.Add(std::string("alpha-long-enough-to-defeat-small-string-optimisation"));
    for (int i = 0; i < 64; ++i) { a.Add(a[0]); }   // grows while the source is an element of a

    ASSERT_EQ(a.Size(), 65u);
    EXPECT_EQ(a[64], a[0]);
    EXPECT_EQ(a[0], "alpha-long-enough-to-defeat-small-string-optimisation");
}

TEST(GrowableArray, AddDefault_AppendsDefaultElement)
{
    GrowableArray<int> a;
    a.Add(7);
    a.AddDefault();
    ASSERT_EQ(a.Size(), 2u);
    EXPECT_EQ(a[1], 0);
}

TEST(GrowableArray, AddAt_InsertsAndGrows)
{
    GrowableArray<int> a;
    for (int i = 0; i < 8; ++i) { a.Add(i); }
    a.AddAt(99, 2);
    ASSERT_EQ(a.Size(), 9u);
    EXPECT_EQ(a[2], 99);
    EXPECT_EQ(a[3], 2);
}

TEST(GrowableArray, CopyConstruct_IsDeep)
{
    GrowableArray<std::string> a;
    a.Add(std::string("one"));
    a.Add(std::string("two"));

    GrowableArray<std::string> b(a);
    b[0] = "changed";

    EXPECT_EQ(a[0], "one");
    EXPECT_EQ(b.Size(), 2u);
    EXPECT_EQ(b[1], "two");
}

TEST(GrowableArray, CopyAssign_IsDeepAndStillGrows)
{
    GrowableArray<int> a;
    a.Add(1);
    GrowableArray<int> b;
    for (int i = 0; i < 10; ++i) { b.Add(i); }

    b = a;
    ASSERT_EQ(b.Size(), 1u);
    for (int i = 0; i < 20; ++i) { b.Add(i); }
    EXPECT_EQ(b.Size(), 21u);
    EXPECT_EQ(a.Size(), 1u);
}

TEST(GrowableArray, CopyOfEmpty_IsEmpty)
{
    GrowableArray<int> a;
    GrowableArray<int> b(a);
    EXPECT_TRUE(b.IsEmpty());
    b.Add(5);
    EXPECT_EQ(b.Size(), 1u);
}

TEST(GrowableArray, Move_TransfersContents)
{
    GrowableArray<int> a;
    for (int i = 0; i < 5; ++i) { a.Add(i); }
    GrowableArray<int> b(static_cast<GrowableArray<int>&&>(a));
    EXPECT_EQ(b.Size(), 5u);
    EXPECT_EQ(b[4], 4);
}

TEST(GrowableArray, RemoveAtAndRemoveAll_Work)
{
    GrowableArray<int> a;
    for (int i = 0; i < 4; ++i) { a.Add(i); }
    a.RemoveAt(1);
    ASSERT_EQ(a.Size(), 3u);
    EXPECT_EQ(a[1], 2);
    a.RemoveAll();
    EXPECT_TRUE(a.IsEmpty());
    a.Add(3);
    EXPECT_EQ(a.Size(), 1u);
}

TEST(GrowableArray, StructOfFixedArrays_StaysSmallWhenEmpty)
{
    struct Holder { GrowableArray<int> a, b, c, d; };
    EXPECT_LT(sizeof(Holder), 256u);
}

TEST(GrowableArray, FindIndex_FindsValue)
{
    GrowableArray<int> a;
    a.Add(10); a.Add(20); a.Add(30);
    EXPECT_EQ(a.FindIndex(20), 1);
    EXPECT_EQ(a.FindIndex(99), -1);
}
