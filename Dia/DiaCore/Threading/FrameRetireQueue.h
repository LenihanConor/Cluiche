#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <mutex>
#include <vector>

namespace Dia { namespace Core {

// FrameRetireQueue
// ---------------------------------------------------------------------------
// Frees a render-consumed resource only after the render thread holds a frame published after the
// resource was retired. Frames cross the Sim -> Render boundary holding raw pointers to resources
// owned elsewhere (e.g. ITexture* in SpriteDrawCommand); freeing on unload would leave the render
// thread drawing a stale frame through a dangling pointer.
//
// The render side owns the frame streams, so it installs a sequence source: a callable returning
// the write count of each frame stream it can draw from, one slot per channel (readable from any
// thread). Protocol:
//
//   SetSequenceSource(fn)  render module, at start; SetSequenceSource(nullptr) before the streams go.
//   Retire(deleter)        any thread. Stamps the entry with fn() at retire time: every frame
//                          published before the retire has a sequence <= the stamp.
//   Drain(channel, bound)  render thread, once per frame. `bound` is that channel's write count read
//                          BEFORE fetching the frame, so the frame it then holds has sequence >=
//                          bound. An entry runs when bound > its stamp for that channel, i.e. the
//                          held frame was published after the retire.
//   DrainAll()             render thread, before graphics shutdown. Runs everything.
//
// Deleters run on the thread that calls Drain/DrainAll (the render thread, where bgfx::destroy is
// valid). Resource-agnostic: textures, meshes and any future render-owned asset use the same path.
// Without a sequence source (hosts with no render module, or after the render module cleared it)
// there is no consumer to wait for: Retire() runs the deleter immediately on the calling thread.
// ---------------------------------------------------------------------------
class FrameRetireQueue
{
public:
    static constexpr unsigned kChannels = 2;
    using Sequences      = std::array<uint64_t, kChannels>;
    using SequenceSource = std::function<Sequences()>;
    using Deleter        = std::function<void()>;

    FrameRetireQueue() = default;
    ~FrameRetireQueue();
    FrameRetireQueue(const FrameRetireQueue&) = delete;
    FrameRetireQueue& operator=(const FrameRetireQueue&) = delete;

    // Pass nullptr to clear. When this returns, the previous source is no longer being called.
    void SetSequenceSource(SequenceSource source);
    bool HasSequenceSource() const;

    // With a source installed: queue until safe. Without one: run the deleter now.
    void Retire(Deleter deleter);
    void Drain(unsigned channel, uint64_t heldSequenceLowerBound);
    void DrainAll();

    // Retired and not yet freed. Any thread.
    size_t PendingCount() const;

private:
    struct Entry
    {
        Deleter   deleter;
        Sequences stamp;
    };

    mutable std::mutex mMutex;
    SequenceSource     mSource;     // guarded by mMutex
    std::vector<Entry> mEntries;    // guarded by mMutex
};

}} // namespace Dia::Core
