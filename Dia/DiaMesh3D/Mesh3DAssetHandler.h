#pragma once

#include <DiaAsset/IAssetTypeHandler.h>
#include <DiaMesh3D/Mesh3DAsset.h>
#include <DiaCore/CRC/StringCRC.h>
#include <DiaCore/Threading/FrameRetireQueue.h>
#include <DiaThreading/JobSystem.h>

#include <functional>

#include <mutex>
#include <shared_mutex>
#include <unordered_map>
#include <vector>

namespace Dia { namespace Mesh3D {

// Async .mesh3d asset loader. Worker thread reads binary data from disk;
// Tick() (owner thread) calls Populate/MarkFailed and fires callbacks.
//
// Thread contract:
//   Load()          — any thread
//   Unload()        — any thread
//   Tick()          — owner thread only
//   LookupMesh()    — any thread (shared lock)
//   GetLoadedCount() — any thread (shared lock)
//
// Callbacks fire on the owner thread during Tick().
class Mesh3DAssetHandler : public Dia::AssetRuntime::IAssetTypeHandler
{
public:
    Mesh3DAssetHandler();
    ~Mesh3DAssetHandler();

    void SetJobSystem(Dia::Core::JobSystem* jobSystem);

    // Optional callback fired on Unload() so GPU-side caches can evict in sync.
    // Called from whatever thread Unload() is called on — caller is responsible
    // for thread safety on the GPU cache side.
    using EvictCallback = std::function<void(uint32_t assetId)>;
    void SetEvictCallback(EvictCallback callback);

    // Render-frame retirement (see Dia::Core::FrameRetireQueue). The render module installs a source
    // returning the write count of each frame stream it draws from and calls
    // DrainRetired(channel, count-read-before-fetch) once per frame, on the render thread.
    // An unloaded (or replaced) mesh is then freed, and its GPU buffers evicted via the evict
    // callback, on the render thread between frames and only once the renderer holds a frame
    // published after the unload. Without a source (no render module) Unload frees immediately.
    void SetFrameSequenceSource(Dia::Core::FrameRetireQueue::SequenceSource source);
    void DrainRetired(unsigned channel, uint64_t heldSequenceLowerBound);
    size_t GetRetiredCount() const;

    // Render thread, before the GPU cache / canvas is destroyed: drops the sequence source, frees
    // everything retired and clears the evict callback (it points at the GPU cache).
    void Shutdown();

    // Thread-safe lookup. Returns nullptr if not loaded.
    Mesh3DAsset* LookupMesh(Dia::Core::StringCRC assetId) const;
    unsigned int GetLoadedCount() const;

    // Register a pre-built asset (ownership transferred to handler).
    // Replaces any existing asset with the same ID. Thread-safe.
    void RegisterMesh(Mesh3DAsset* asset);

    // IAssetTypeHandler
    void Load(const Dia::Core::StringCRC& assetId,
              const Dia::Core::Containers::String512& resolvedPath,
              Dia::AssetRuntime::IAssetLoadCallback* callback) override;

    void Unload(const Dia::Core::StringCRC& assetId) override;

    // Drain worker results on owner thread; fires OnLoadComplete/OnLoadFailed.
    void Tick();

private:
    // PendingResult is fully defined in the .cpp (includes ReadResult from Mesh3DBinaryReader.h).
    struct PendingResult;

    mutable std::shared_mutex                          mMeshMutex;
    std::unordered_map<unsigned int, Mesh3DAsset*>     mMeshMap;   // owned raw ptrs

    std::mutex                                         mPendingMutex;
    std::vector<PendingResult*>                        mPending;   // heap-allocated

    Dia::Core::JobSystem* mJobSystem = nullptr;
    mutable std::mutex    mEvictMutex;      // guards mEvictCallback (set/cleared on the render thread, read from Unload's thread)
    EvictCallback         mEvictCallback;
    Dia::Core::FrameRetireQueue mRetired;
};

} }
