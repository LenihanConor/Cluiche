#include <gtest/gtest.h>

#include <DiaCore/Threading/FrameRetireQueue.h>
#include <DiaStreams/FrameStreamStore.h>
#include <DiaCore/CRC/StringCRC.h>
#include <DiaCore/Time/TimeAbsolute.h>

#include <atomic>
#include <thread>

using Dia::Core::FrameRetireQueue;

namespace
{
    struct Payload { int value; };
}

namespace
{
    struct Source
    {
        std::atomic<uint64_t> ch0{0};
        std::atomic<uint64_t> ch1{0};
        FrameRetireQueue::SequenceSource Fn()
        {
            return [this] { return FrameRetireQueue::Sequences{ch0.load(), ch1.load()}; };
        }
    };
}

TEST(FrameRetireQueue, SurvivesTheFrameHeldAtRetireTime)
{
    Source src; src.ch0 = 5;
    FrameRetireQueue q;
    q.SetSequenceSource(src.Fn());
    int freed = 0;
    q.Retire([&] { ++freed; });

    q.Drain(0, 5);   // held frame is <= the retire stamp: it may still reference the resource
    EXPECT_EQ(freed, 0);
    q.Drain(0, 4);
    EXPECT_EQ(freed, 0);
}

TEST(FrameRetireQueue, FreedOnceHeldFrameWasPublishedAfterRetire)
{
    Source src; src.ch0 = 5;
    FrameRetireQueue q;
    q.SetSequenceSource(src.Fn());
    int freed = 0;
    q.Retire([&] { ++freed; });

    q.Drain(0, 6);
    EXPECT_EQ(freed, 1);
    EXPECT_EQ(q.PendingCount(), 0u);
}

// The race the crash came from: a frame published after the renderer's last fetch but BEFORE the
// retire must not count as "after the retire".
TEST(FrameRetireQueue, FramePublishedJustBeforeRetireDoesNotFreeIt)
{
    Source src; src.ch0 = 5;
    FrameRetireQueue q;
    q.SetSequenceSource(src.Fn());
    int freed = 0;

    q.Drain(0, 5);         // renderer last looked at frame 5
    src.ch0 = 6;           // Sim publishes frame 6 (still holds the resource)
    q.Retire([&] { ++freed; });   // then the unload retires it: stamp 6
    q.Drain(0, 6);         // renderer picks up frame 6
    EXPECT_EQ(freed, 0);
    src.ch0 = 7;           // Sim publishes frame 7 (post-stop, resource gone)
    q.Drain(0, 7);
    EXPECT_EQ(freed, 1);
}

TEST(FrameRetireQueue, ChannelsAreIndependent)
{
    Source src; src.ch0 = 5; src.ch1 = 9;
    FrameRetireQueue q;
    q.SetSequenceSource(src.Fn());
    int freed = 0;
    q.Retire([&] { ++freed; });

    q.Drain(0, 5);
    q.Drain(1, 9);
    EXPECT_EQ(freed, 0);
    q.Drain(1, 10);
    EXPECT_EQ(freed, 1);
}

TEST(FrameRetireQueue, EntriesAreStampedIndividually)
{
    Source src; src.ch0 = 5;
    FrameRetireQueue q;
    q.SetSequenceSource(src.Fn());
    int a = 0, b = 0;
    q.Retire([&] { ++a; });
    src.ch0 = 8;
    q.Retire([&] { ++b; });

    q.Drain(0, 6);
    EXPECT_EQ(a, 1);
    EXPECT_EQ(b, 0);
    q.Drain(0, 9);
    EXPECT_EQ(b, 1);
}

TEST(FrameRetireQueue, ClearingTheSourceKeepsExistingStamps)
{
    Source src; src.ch0 = 5;
    FrameRetireQueue q;
    q.SetSequenceSource(src.Fn());
    EXPECT_TRUE(q.HasSequenceSource());
    int freed = 0;
    q.Retire([&] { ++freed; });
    q.SetSequenceSource(nullptr);
    EXPECT_FALSE(q.HasSequenceSource());

    q.Drain(0, 5);
    EXPECT_EQ(freed, 0);
    q.Drain(0, 6);
    EXPECT_EQ(freed, 1);
}

TEST(FrameRetireQueue, OutOfRangeChannelIsIgnored)
{
    Source src;
    FrameRetireQueue q;
    q.SetSequenceSource(src.Fn());
    int freed = 0;
    q.Retire([&] { ++freed; });
    q.Drain(FrameRetireQueue::kChannels, 1000);
    EXPECT_EQ(freed, 0);
}

TEST(FrameRetireQueue, DrainAllFreesEverything)
{
    Source src;
    FrameRetireQueue q;
    q.SetSequenceSource(src.Fn());
    int freed = 0;
    q.Retire([&] { ++freed; });
    q.Retire([&] { ++freed; });
    q.DrainAll();
    EXPECT_EQ(freed, 2);
    EXPECT_EQ(q.PendingCount(), 0u);
}

TEST(FrameRetireQueue, DestructorFreesRemaining)
{
    Source src;
    int freed = 0;
    {
        FrameRetireQueue q;
        q.SetSequenceSource(src.Fn());
        q.Retire([&] { ++freed; });
        EXPECT_EQ(freed, 0);
    }
    EXPECT_EQ(freed, 1);
}

TEST(FrameRetireQueue, WithoutASourceRetireRunsTheDeleterImmediately)
{
    FrameRetireQueue q;
    int freed = 0;
    q.Retire([&] { ++freed; });
    EXPECT_EQ(freed, 1);
    EXPECT_EQ(q.PendingCount(), 0u);
}

TEST(FrameRetireQueue, NullDeleterIsIgnored)
{
    FrameRetireQueue q;
    q.Retire(nullptr);
    EXPECT_EQ(q.PendingCount(), 0u);
}

TEST(FrameRetireQueue, RetireFromOtherThreadsIsSafe)
{
    Source src;
    FrameRetireQueue q;
    q.SetSequenceSource(src.Fn());
    std::atomic<int> freed{0};
    std::thread t1([&] { for (int i = 0; i < 500; ++i) q.Retire([&] { ++freed; }); });
    std::thread t2([&] { for (int i = 0; i < 500; ++i) q.Retire([&] { ++freed; }); });
    t1.join();
    t2.join();
    q.Drain(0, 1);
    EXPECT_EQ(freed.load(), 1000);
}

TEST(FrameStreamWriteCount, StartsAtZeroAndCountsEveryWrite)
{
    Dia::ApplicationFlow::FrameStreamStore<Payload> store(Dia::Core::StringCRC("wc_frame"));
    EXPECT_EQ(store.GetWriteCount(), 0u);
    store.Write(Payload{1}, Dia::Core::TimeAbsolute::Zero());
    store.Write(Payload{2}, Dia::Core::TimeAbsolute::Zero());
    EXPECT_EQ(store.GetWriteCount(), 2u);
}

// The contract the render thread relies on: a count read BEFORE FetchLatest is never newer than the
// frame FetchLatest then returns.
TEST(FrameStreamWriteCount, CountReadBeforeFetchNeverExceedsFetchedFrameSequence)
{
    Dia::ApplicationFlow::FrameStreamStore<Payload> store(Dia::Core::StringCRC("wc_frame_order"));
    for (int i = 1; i <= 20; ++i)
    {
        store.Write(Payload{i}, Dia::Core::TimeAbsolute::Zero());
        const uint64_t before = store.GetWriteCount();
        const Payload* p = store.FetchLatest();
        ASSERT_NE(p, nullptr);
        EXPECT_GE(static_cast<uint64_t>(p->value), before);
    }
}
