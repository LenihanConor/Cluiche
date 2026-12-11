#include "BundleBusEventSink.h"
#include "HexWorldAssetBundleMessages.h"

#include <DiaMessageBus/Bus.h>

namespace CoW {

Dia::MessageBus::Bus* BundleBusEventSink::Resolve()
{
    Dia::MessageBus::Bus* bus = mResolver ? mResolver() : nullptr;
    if (bus != nullptr && bus != mRegisteredOn)
    {
        // Returns false when someone already registered the type; that is fine.
        bus->RegisterType<WorldBundleLoaded, 4>();
        bus->RegisterType<WorldBundleFailed, 4>();
        bus->RegisterType<WorldAssetSaved, 4>();
        mRegisteredOn = bus;
    }
    return bus;
}

void BundleBusEventSink::OnLoaded(uint32_t bundleId)
{
    Dia::MessageBus::Bus* bus = Resolve();
    if (bus == nullptr) { return; }
    WorldBundleLoaded m;
    m.bundleId = bundleId;
    bus->Broadcast(m);
}

void BundleBusEventSink::OnFailed(uint32_t bundleId, uint32_t step, const std::string& message)
{
    Dia::MessageBus::Bus* bus = Resolve();
    if (bus == nullptr) { return; }
    bus->Broadcast(MakeFailed(bundleId, step, message.c_str()));
}

void BundleBusEventSink::OnSaved(const std::string& kind, const std::string& id)
{
    Dia::MessageBus::Bus* bus = Resolve();
    if (bus == nullptr) { return; }
    bus->Broadcast(MakeSaved(kind.c_str(), id.c_str()));
}

} // namespace CoW
