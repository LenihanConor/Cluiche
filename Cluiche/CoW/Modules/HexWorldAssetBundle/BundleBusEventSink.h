#pragma once
#include <Modules/HexWorldAssetBundle/BundleLoader.h>
#include <Modules/HexWorldAssetBundle/WorldBundleCommands.h>

#include <functional>

namespace Dia { namespace MessageBus { class Bus; } }

namespace CoW {

// Publishes WorldBundleLoaded / WorldBundleFailed on the DiaMessageBus bus. The bus is resolved on every event (it may
// start after this module); no bus means the event is dropped. Message types are registered on first use.
class BundleBusEventSink : public IBundleEventSink, public ISaveEventSink
{
public:
    using BusResolver = std::function<Dia::MessageBus::Bus*()>;
    explicit BundleBusEventSink(BusResolver resolver) : mResolver(std::move(resolver)) {}
    void OnLoaded(uint32_t bundleId) override;
    void OnFailed(uint32_t bundleId, uint32_t step, const std::string& message) override;
    void OnSaved(const std::string& kind, const std::string& id) override;

private:
    Dia::MessageBus::Bus* Resolve();
    BusResolver mResolver;
    Dia::MessageBus::Bus* mRegisteredOn = nullptr;
};

} // namespace CoW
