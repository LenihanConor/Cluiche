#pragma once

#include <DiaCore/CRC/StringCRC.h>
#include <DiaCore/Time/TimeAbsolute.h>
#include <DiaCore/Memory/UniquePtr.h>
#include <DiaStreams/FrameStreamStore.h>
#include <DiaStreams/IStreamConnector.h>

namespace Dia { namespace ApplicationFlow {

class Module;

// StreamReader<T>
// ---------------------------------------------------------------------------
// Handle held by a Module for reading typed frame data from a FrameStreamStore.
// Constructed by the module; call Connect(app) from the module's
// OnConnectStreams() override to wire the backing store. IsConnected() returns
// false until Connect() is called.
// ---------------------------------------------------------------------------
template<typename T>
class StreamReader
{
public:
    StreamReader(Module* owner, const Dia::Core::StringCRC& streamId);

    const T* FetchLatest() const;
    const T* FetchLatestLinked(StreamLink& outLink) const;
    // FetchClosestTo: returns latest; ring-buffer interpolation is future work
    const T* FetchClosestTo(const Dia::Core::TimeAbsolute& time) const;
    // Completed writes to the backing store (0 if unconnected). Read BEFORE FetchLatest to get a
    // sequence the fetched frame is guaranteed to be at least as new as.
    uint64_t GetWriteCount() const;
    bool IsConnected() const;

    // Called from the owning module's OnConnectStreams() override.
    // Registers or finds the FrameStreamStore<T> with this ID in app.
    // The stream ID must be declared in the application manifest.
    void Connect(IStreamConnector& connector);

private:
    Module*               mOwner;
    Dia::Core::StringCRC  mStreamId;
    FrameStreamStore<T>*  mStore = nullptr;
};

// ---------------------------------------------------------------------------
// Inline implementation
// ---------------------------------------------------------------------------

template<typename T>
inline StreamReader<T>::StreamReader(Module* owner, const Dia::Core::StringCRC& streamId)
    : mOwner(owner)
    , mStreamId(streamId)
    , mStore(nullptr)
{
}

template<typename T>
inline const T* StreamReader<T>::FetchLatest() const
{
    return mStore ? mStore->FetchLatest() : nullptr;
}

template<typename T>
inline uint64_t StreamReader<T>::GetWriteCount() const
{
    return mStore ? mStore->GetWriteCount() : 0;
}

template<typename T>
inline const T* StreamReader<T>::FetchLatestLinked(StreamLink& outLink) const
{
    if (mStore)
        return mStore->FetchLatestLinked(outLink);
    outLink.valid = false;
    return nullptr;
}

template<typename T>
inline const T* StreamReader<T>::FetchClosestTo(const Dia::Core::TimeAbsolute& time) const
{
    return mStore ? mStore->FetchClosestTo(time) : nullptr;
}

template<typename T>
inline bool StreamReader<T>::IsConnected() const
{
    return mStore != nullptr;
}

template<typename T>
inline void StreamReader<T>::Connect(IStreamConnector& connector)
{
    IStreamStore* istore = connector.RegisterOrFindStreamStore(
        Dia::Core::UniquePtr<IStreamStore>(new FrameStreamStore<T>(mStreamId)));
    mStore = static_cast<FrameStreamStore<T>*>(istore);
}

}} // namespace Dia::ApplicationFlow
