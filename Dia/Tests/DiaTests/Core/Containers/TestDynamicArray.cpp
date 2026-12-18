// TestDynamicArray.cpp - Google Test unit tests for DynamicArray
//
// Tests the Dia::Core::Containers::DynamicArray template class

#include <gtest/gtest.h>
#include <DiaCore/Containers/Arrays/DynamicArray.h>

#include <type_traits>

using namespace Dia::Core::Containers;

// Test suite for DynamicArray
class DynamicArrayTest : public ::testing::Test {
protected:
    // Common test data
    static constexpr int kTestData3[3] = {1, 2, 3};
    static constexpr int kTestData5[5] = {1, 2, 3, 4, 5};
};

// Test: Default constructor creates empty array with specified capacity
TEST(DynamicArray, DefaultConstruction_CreatesEmptyArrayWithCapacity)
{
    DynamicArray<int> array(3);

    EXPECT_EQ(array.Capacity(), 3) << "Capacity should be 3";
    EXPECT_EQ(array.Size(), 0) << "Size should be 0 (empty)";
    EXPECT_FALSE(array.IsFull()) << "Array should not be full";
    EXPECT_TRUE(array.IsEmpty()) << "Array should be empty";
}

// Test: Construction from C array
TEST(DynamicArray, ConstructFromCArray_CopiesElements)
{
    int cArray[3] = {1, 2, 3};
    DynamicArray<int> array(&cArray[0], 3);

    EXPECT_EQ(array.Capacity(), 3);
    EXPECT_EQ(array.Size(), 3);
    EXPECT_TRUE(array.IsFull()) << "Array should be full after construction from C array";

    // Verify elements were copied correctly
    EXPECT_EQ(array.At(0), 1);
    EXPECT_EQ(array.At(1), 2);
    EXPECT_EQ(array.At(2), 3);
}

// Test: Construction from C array with more elements than capacity
TEST(DynamicArray, ConstructFromLargerCArray_OnlyCopiesUpToCapacity)
{
    int cArray[5] = {1, 2, 3, 4, 5};
    DynamicArray<int> array(&cArray[0], 3);  // Only copy first 3 elements

    EXPECT_EQ(array.Capacity(), 3);
    EXPECT_EQ(array.Size(), 3);
    EXPECT_TRUE(array.IsFull());

    // Only first 3 elements should be copied
    EXPECT_EQ(array.At(0), 1);
    EXPECT_EQ(array.At(1), 2);
    EXPECT_EQ(array.At(2), 3);
}

// Test: Copy constructor
TEST(DynamicArray, CopyConstructor_CreatesIndependentCopy)
{
    int cArray[3] = {1, 2, 3};
    DynamicArray<int> original(&cArray[0], 3);
    DynamicArray<int> copy(original);

    EXPECT_EQ(copy.Capacity(), 3);
    EXPECT_EQ(copy.Size(), 3);
    EXPECT_TRUE(copy.IsFull());

    // Verify all elements were copied
    EXPECT_EQ(copy.At(0), 1);
    EXPECT_EQ(copy.At(1), 2);
    EXPECT_EQ(copy.At(2), 3);

    // Modify original to ensure copy is independent
    const_cast<int&>(original.At(0)) = 99;
    EXPECT_EQ(copy.At(0), 1) << "Copy should be independent of original";
}

// Test: Copy constructor from empty sources must not assert
TEST(DynamicArray, CopyConstructor_DefaultConstructedEmptySource_Works)
{
    DynamicArray<int> original;
    DynamicArray<int> copy(original);

    EXPECT_EQ(copy.Size(), 0);
    EXPECT_EQ(copy.Capacity(), 0);
    EXPECT_TRUE(copy.IsEmpty());
}

TEST(DynamicArray, CopyConstructor_EmptySourceWithCapacity_KeepsCapacity)
{
    DynamicArray<int> original(4);
    DynamicArray<int> copy(original);

    EXPECT_EQ(copy.Size(), 0);
    EXPECT_EQ(copy.Capacity(), 4);
    copy.Add(7);
    EXPECT_EQ(copy.At(0), 7);
}

// Test: Add single element
TEST(DynamicArray, Add_AppendsElementAndIncreasesSize)
{
    DynamicArray<int> array(5);
    EXPECT_EQ(array.Size(), 0);

    array.Add(10);
    EXPECT_EQ(array.Size(), 1);
    EXPECT_EQ(array.At(0), 10);

    array.Add(20);
    EXPECT_EQ(array.Size(), 2);
    EXPECT_EQ(array.At(1), 20);
}

// Test: Add until full
TEST(DynamicArray, Add_FillsArrayToCapacity)
{
    DynamicArray<int> array(3);

    array.Add(1);
    array.Add(2);
    array.Add(3);

    EXPECT_TRUE(array.IsFull());
    EXPECT_EQ(array.Size(), 3);
    EXPECT_EQ(array.Capacity(), 3);
}

// Test: Remove element
TEST(DynamicArray, Remove_DecreasesSize)
{
    int cArray[3] = {1, 2, 3};
    DynamicArray<int> array(&cArray[0], 3);

    array.Remove();
    EXPECT_EQ(array.Size(), 2);
    EXPECT_FALSE(array.IsFull());

    array.Remove();
    EXPECT_EQ(array.Size(), 1);

    array.Remove();
    EXPECT_EQ(array.Size(), 0);
    EXPECT_TRUE(array.IsEmpty());
}

// Test: RemoveAll empties array
TEST(DynamicArray, RemoveAll_EmptiesArrayButKeepsCapacity)
{
    int cArray[3] = {1, 2, 3};
    DynamicArray<int> array(&cArray[0], 3);

    EXPECT_EQ(array.Size(), 3);

    array.RemoveAll();

    EXPECT_EQ(array.Size(), 0);
    EXPECT_TRUE(array.IsEmpty());
    EXPECT_EQ(array.Capacity(), 3) << "Capacity should remain unchanged after RemoveAll()";
}

// Test: Operator[] access
TEST(DynamicArray, OperatorBracket_AccessesElements)
{
    int cArray[3] = {10, 20, 30};
    DynamicArray<int> array(&cArray[0], 3);

    EXPECT_EQ(array[0], 10);
    EXPECT_EQ(array[1], 20);
    EXPECT_EQ(array[2], 30);
}

// Death test: Out of bounds access should assert in debug
#ifdef DEBUG
TEST(DynamicArrayDeathTest, At_OutOfBounds_Asserts)
{
    DynamicArray<int> array(3);
    array.Add(1);

    // Access beyond size should assert
    EXPECT_DEATH({
        volatile int x = array.At(1);  // Size is 1, so index 1 is out of bounds
        (void)x;
    }, "");  // Match any assertion message
}
#endif

// Test: Assignment operator
TEST(DynamicArray, AssignmentOperator_CopiesElements)
{
    int cArray[3] = {1, 2, 3};
    DynamicArray<int> source(&cArray[0], 3);
    DynamicArray<int> dest(5);  // Different capacity

    dest = source;

    EXPECT_EQ(dest.Size(), 3);
    EXPECT_EQ(dest.At(0), 1);
    EXPECT_EQ(dest.At(1), 2);
    EXPECT_EQ(dest.At(2), 3);
}

//------------------------------------------------------------------------------------
// Swap, nested arrays and non-trivially-copyable elements
//------------------------------------------------------------------------------------
namespace
{
    // Non-trivial copy assignment that counts how often it runs.
    struct CopyCounter
    {
        int value = 0;
        static int sCopies;
        CopyCounter() = default;
        CopyCounter(const CopyCounter&) = default;
        CopyCounter& operator=(const CopyCounter& other)
        {
            value = other.value;
            ++sCopies;
            return *this;
        }
    };
    int CopyCounter::sCopies = 0;

    static_assert(!std::is_trivially_copyable_v<CopyCounter>, "CopyCounter must take the non-trivial path");
    static_assert(!std::is_trivially_copyable_v<DynamicArray<int>>, "Nested DynamicArray must take the non-trivial path");

    // Builds a populated int array (DynamicArray copy construction is explicit, so no return-by-value helper).
    struct Ints : DynamicArray<int>
    {
        Ints(unsigned int capacity, int first, unsigned int count)
            : DynamicArray<int>(capacity)
        {
            for (unsigned int i = 0; i < count; i++)
            {
                Add(first + static_cast<int>(i));
            }
        }
    };
}

TEST(DynamicArray, Swap_WithEmpty_ExchangesContents)
{
    Ints full(4, 10, 3);
    DynamicArray<int> empty(2);

    full.Swap(empty);

    EXPECT_EQ(full.Size(), 0u);
    EXPECT_EQ(full.Capacity(), 2u);
    ASSERT_EQ(empty.Size(), 3u);
    EXPECT_EQ(empty.Capacity(), 4u);
    EXPECT_EQ(empty.At(0), 10);
    EXPECT_EQ(empty.At(2), 12);
}

TEST(DynamicArray, Swap_DefaultConstructedWithPopulated_Works)
{
    DynamicArray<int> none;
    Ints some(3, 1, 3);

    none.Swap(some);

    EXPECT_EQ(some.Size(), 0u);
    EXPECT_EQ(some.Capacity(), 0u);
    ASSERT_EQ(none.Size(), 3u);
    EXPECT_EQ(none.At(1), 2);
}

TEST(DynamicArray, Swap_SmallReceivesLarge_NoHeapCorruption)
{
    // Regression: the old Swap shrank the other array to this->Size() and then memcpy'd past the end.
    Ints small(2, 1, 1);
    Ints large(64, 100, 50);

    small.Swap(large);

    ASSERT_EQ(small.Size(), 50u);
    EXPECT_EQ(small.Capacity(), 64u);
    for (unsigned int i = 0; i < 50; i++)
    {
        EXPECT_EQ(small.At(i), 100 + static_cast<int>(i));
    }
    ASSERT_EQ(large.Size(), 1u);
    EXPECT_EQ(large.Capacity(), 2u);
    EXPECT_EQ(large.At(0), 1);
}

TEST(DynamicArray, Swap_ExchangesCapacitiesAndSizes)
{
    Ints a(8, 1, 5);
    Ints b(3, 50, 2);

    a.Swap(b);

    EXPECT_EQ(a.Capacity(), 3u);
    EXPECT_EQ(a.Size(), 2u);
    EXPECT_EQ(b.Capacity(), 8u);
    EXPECT_EQ(b.Size(), 5u);
    EXPECT_EQ(a.At(1), 51);
    EXPECT_EQ(b.At(4), 5);
}

TEST(DynamicArray, Swap_IsConstantTimeBufferExchange)
{
    Ints a(8, 1, 5);
    Ints b(3, 50, 2);
    const int* aBuffer = &a.At(0);
    const int* bBuffer = &b.At(0);

    a.Swap(b);

    EXPECT_EQ(&a.At(0), bBuffer) << "Swap must exchange the buffers, not copy elements";
    EXPECT_EQ(&b.At(0), aBuffer);
}

TEST(DynamicArray, Swap_WithSelf_LeavesArrayUnchanged)
{
    Ints a(4, 7, 3);

    a.Swap(a);

    ASSERT_EQ(a.Size(), 3u);
    EXPECT_EQ(a.Capacity(), 4u);
    EXPECT_EQ(a.At(0), 7);
    EXPECT_EQ(a.At(2), 9);
}

TEST(DynamicArray, Swap_NestedArrays_ExchangesWithoutAliasing)
{
    DynamicArray<DynamicArray<int>> a(2);
    DynamicArray<DynamicArray<int>> b(4);
    a.Add(Ints(3, 1, 3));
    b.Add(Ints(3, 10, 2));
    b.Add(Ints(3, 20, 1));

    a.Swap(b);

    ASSERT_EQ(a.Size(), 2u);
    ASSERT_EQ(b.Size(), 1u);
    ASSERT_EQ(a.At(0).Size(), 2u);
    EXPECT_EQ(a.At(0).At(1), 11);
    EXPECT_EQ(a.At(1).At(0), 20);
    ASSERT_EQ(b.At(0).Size(), 3u);
    EXPECT_EQ(b.At(0).At(2), 3);
}

TEST(DynamicArray, Nested_AddThenReadBack_KeepsInnerContents)
{
    DynamicArray<DynamicArray<int>> outer(3);
    outer.Add(Ints(4, 1, 3));
    outer.Add(Ints(2, 40, 2));

    ASSERT_EQ(outer.Size(), 2u);
    ASSERT_EQ(outer.At(0).Size(), 3u);
    EXPECT_EQ(outer.At(0).At(0), 1);
    EXPECT_EQ(outer.At(0).At(2), 3);
    EXPECT_GE(outer.At(0).Capacity(), 3u);
    ASSERT_EQ(outer.At(1).Size(), 2u);
    EXPECT_EQ(outer.At(1).At(1), 41);
}

TEST(DynamicArray, Nested_Add_DoesNotAliasTheSource)
{
    DynamicArray<DynamicArray<int>> outer(1);
    Ints inner(4, 5, 2);
    outer.Add(inner);

    inner.RemoveAll();
    inner.Add(99);

    ASSERT_EQ(outer.At(0).Size(), 2u);
    EXPECT_EQ(outer.At(0).At(0), 5);
    EXPECT_EQ(outer.At(0).At(1), 6);
}

TEST(DynamicArray, Nested_CopyConstruct_IsDeep)
{
    DynamicArray<DynamicArray<int>> original(2);
    original.Add(Ints(3, 1, 3));
    original.Add(Ints(3, 10, 1));

    DynamicArray<DynamicArray<int>> copy(original);
    copy.At(0).RemoveAll();
    copy.At(0).Add(777);

    ASSERT_EQ(copy.Size(), 2u);
    EXPECT_EQ(copy.At(0).Size(), 1u);
    EXPECT_EQ(copy.At(0).At(0), 777);
    ASSERT_EQ(original.At(0).Size(), 3u);
    EXPECT_EQ(original.At(0).At(0), 1);
    EXPECT_EQ(original.At(0).At(2), 3);
    EXPECT_EQ(original.At(1).At(0), 10);
    EXPECT_EQ(copy.At(1).At(0), 10);
}

TEST(DynamicArray, Nested_OperatorAssign_IsDeepAndGrowsCapacity)
{
    DynamicArray<DynamicArray<int>> source(3);
    source.Add(Ints(3, 1, 3));
    source.Add(Ints(3, 4, 3));
    source.Add(Ints(3, 7, 3));
    DynamicArray<DynamicArray<int>> target(1);

    target = source;

    ASSERT_EQ(target.Size(), 3u) << "Non-trivial operator= must grow to fit rather than cap";
    EXPECT_GE(target.Capacity(), 3u);
    EXPECT_EQ(target.At(2).At(2), 9);
    target.At(0).RemoveAll();
    EXPECT_EQ(source.At(0).Size(), 3u);
}

TEST(DynamicArray, Nested_SelfAssign_LeavesContentsIntact)
{
    DynamicArray<DynamicArray<int>> outer(2);
    outer.Add(Ints(3, 1, 3));
    DynamicArray<DynamicArray<int>>& alias = outer;

    outer = alias;

    ASSERT_EQ(outer.Size(), 1u);
    ASSERT_EQ(outer.At(0).Size(), 3u);
    EXPECT_EQ(outer.At(0).At(1), 2);
}

TEST(DynamicArray, Nested_AssignOverloads_AreDeepAndGrow)
{
    DynamicArray<DynamicArray<int>> source(3);
    source.Add(Ints(2, 1, 2));
    source.Add(Ints(2, 3, 2));
    source.Add(Ints(2, 5, 2));

    DynamicArray<DynamicArray<int>> whole(1);
    whole.Assign(source);
    ASSERT_EQ(whole.Size(), 3u);
    EXPECT_EQ(whole.At(2).At(1), 6);

    DynamicArray<DynamicArray<int>> slice(1);
    slice.Assign(source, 1, 2);
    ASSERT_EQ(slice.Size(), 2u);
    EXPECT_EQ(slice.At(0).At(0), 3);
    EXPECT_EQ(slice.At(1).At(1), 6);

    DynamicArray<DynamicArray<int>> fromPointer(1);
    fromPointer.Assign(&source.At(0), 3);
    ASSERT_EQ(fromPointer.Size(), 3u);
    EXPECT_EQ(fromPointer.At(1).At(0), 3);

    whole.At(0).RemoveAll();
    EXPECT_EQ(source.At(0).Size(), 2u);
}

TEST(DynamicArray, Nested_ConstructFromRangeAndSlice_AreDeep)
{
    DynamicArray<DynamicArray<int>> source(3);
    source.Add(Ints(2, 1, 2));
    source.Add(Ints(2, 3, 2));
    source.Add(Ints(2, 5, 2));

    DynamicArray<DynamicArray<int>> slice(source, 1, 2);
    DynamicArray<DynamicArray<int>> fromPointer(&source.At(0), 2);

    ASSERT_EQ(slice.Size(), 2u);
    EXPECT_EQ(slice.At(0).At(0), 3);
    ASSERT_EQ(fromPointer.Size(), 2u);
    EXPECT_EQ(fromPointer.At(1).At(1), 4);
    slice.At(0).RemoveAll();
    EXPECT_EQ(source.At(1).Size(), 2u);
}

TEST(DynamicArray, Nested_ReserveGrowth_PreservesInnerContents)
{
    DynamicArray<DynamicArray<int>> outer(2);
    outer.Add(Ints(3, 1, 3));
    outer.Add(Ints(3, 10, 2));

    outer.Reserve(50);
    for (int i = 0; i < 20; i++)
    {
        outer.Add(Ints(2, 100 + i, 1));
    }

    EXPECT_EQ(outer.Capacity(), 50u);
    ASSERT_EQ(outer.Size(), 22u);
    EXPECT_EQ(outer.At(0).At(2), 3);
    EXPECT_EQ(outer.At(1).At(1), 11);
    EXPECT_EQ(outer.At(21).At(0), 119);
}

TEST(DynamicArray, Nested_CopyMutateSwapAndDestroy_NoDoubleFree)
{
    // A memcpy of an owning element would double-free here. Completing under the Debug heap is the check.
    for (int round = 0; round < 50; round++)
    {
        DynamicArray<DynamicArray<int>> a(4);
        for (int i = 0; i < 4; i++)
        {
            a.Add(Ints(8, i, 5));
        }
        DynamicArray<DynamicArray<int>> b(a);
        DynamicArray<DynamicArray<int>> c(1);
        c = a;
        a.Reserve(16);
        a.Swap(c);
        b.RemoveAll();
        EXPECT_EQ(c.Size(), 4u);
        EXPECT_EQ(a.At(3).At(4), 7);
    }
}

TEST(DynamicArray, NonTrivialElement_CopyConstruct_UsesElementCopyAssignment)
{
    DynamicArray<CopyCounter> source(4);
    CopyCounter v;
    for (int i = 0; i < 3; i++)
    {
        v.value = i + 1;
        source.Add(v);
    }
    CopyCounter::sCopies = 0;

    DynamicArray<CopyCounter> copy(source);

    EXPECT_EQ(CopyCounter::sCopies, 3);
    ASSERT_EQ(copy.Size(), 3u);
    EXPECT_EQ(copy.At(2).value, 3);
}

TEST(DynamicArray, NonTrivialElement_OperatorAssign_GrowsAndCopiesEachElement)
{
    DynamicArray<CopyCounter> source(5);
    CopyCounter v;
    for (int i = 0; i < 5; i++)
    {
        v.value = i * 2;
        source.Add(v);
    }
    DynamicArray<CopyCounter> target(2);
    CopyCounter::sCopies = 0;

    target = source;

    EXPECT_EQ(CopyCounter::sCopies, 5);
    ASSERT_EQ(target.Size(), 5u);
    EXPECT_GE(target.Capacity(), 5u);
    EXPECT_EQ(target.At(4).value, 8);
}

TEST(DynamicArray, NonTrivialElement_Reserve_PreservesValues)
{
    DynamicArray<CopyCounter> arr(2);
    CopyCounter v;
    v.value = 11;
    arr.Add(v);
    v.value = 22;
    arr.Add(v);

    arr.Reserve(10);

    EXPECT_EQ(arr.Capacity(), 10u);
    ASSERT_EQ(arr.Size(), 2u);
    EXPECT_EQ(arr.At(0).value, 11);
    EXPECT_EQ(arr.At(1).value, 22);
}

TEST(DynamicArray, TrivialElement_OperatorAssign_StillCapsAtDestinationCapacity)
{
    Ints source(4, 1, 4);
    DynamicArray<int> target(2);

    target = source;

    EXPECT_EQ(target.Size(), 2u) << "Trivially copyable T keeps the historical cap-at-capacity behaviour";
    EXPECT_EQ(target.Capacity(), 2u);
    EXPECT_EQ(target.At(0), 1);
    EXPECT_EQ(target.At(1), 2);
}
