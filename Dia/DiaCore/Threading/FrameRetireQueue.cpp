#include "DiaCore/Threading/FrameRetireQueue.h"

#include <utility>

namespace Dia { namespace Core {

FrameRetireQueue::~FrameRetireQueue()
{
    DrainAll();
}

void FrameRetireQueue::SetSequenceSource(SequenceSource source)
{
    std::lock_guard<std::mutex> lock(mMutex);
    mSource = std::move(source);
}

bool FrameRetireQueue::HasSequenceSource() const
{
    std::lock_guard<std::mutex> lock(mMutex);
    return static_cast<bool>(mSource);
}

void FrameRetireQueue::Retire(Deleter deleter)
{
    if (!deleter)
        return;
    {
        std::lock_guard<std::mutex> lock(mMutex);
        if (mSource)
        {
            mEntries.push_back(Entry{std::move(deleter), mSource()});
            return;
        }
    }
    // No consumer installed: nothing can be holding a stale frame, so there is nothing to wait for.
    deleter();
}

void FrameRetireQueue::Drain(unsigned channel, uint64_t heldSequenceLowerBound)
{
    if (channel >= kChannels)
        return;

    std::vector<Deleter> ready;
    {
        std::lock_guard<std::mutex> lock(mMutex);
        size_t kept = 0;
        for (size_t i = 0; i < mEntries.size(); ++i)
        {
            if (heldSequenceLowerBound > mEntries[i].stamp[channel])
            {
                ready.push_back(std::move(mEntries[i].deleter));
            }
            else
            {
                if (kept != i)
                    mEntries[kept] = std::move(mEntries[i]);
                ++kept;
            }
        }
        mEntries.resize(kept);
    }
    for (Deleter& d : ready)
        d();
}

void FrameRetireQueue::DrainAll()
{
    std::vector<Entry> all;
    {
        std::lock_guard<std::mutex> lock(mMutex);
        all.swap(mEntries);
    }
    for (Entry& e : all)
        e.deleter();
}

size_t FrameRetireQueue::PendingCount() const
{
    std::lock_guard<std::mutex> lock(mMutex);
    return mEntries.size();
}

}} // namespace Dia::Core
