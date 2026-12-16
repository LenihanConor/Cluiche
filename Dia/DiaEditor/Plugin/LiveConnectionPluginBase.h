#pragma once
#include <DiaEditor/Plugin/EditorPluginBase.h>
#include <DiaEditor/LiveConnection/GameConnectionManager.h>
#include <DiaCore/CRC/StringCRC.h>
#include <DiaCore/Containers/Arrays/DynamicArrayC.h>
#include <DiaCore/Json/external/json/json.h>
#include <chrono>
#include <vector>

namespace Dia { namespace Editor {

// How RegisterGameTopic retains payloads for the native <prefix>.get_state action.
enum class TopicRetention
{
    kLatest,    // newest payload + receive count + receive time
    kOrdered    // last kOrderedCapacity payloads in arrival order + receive count
};

class LiveConnectionPluginBase : public EditorPluginBase
{
public:
    static const unsigned int kOrderedCapacity = 64;
    static const unsigned int kMaxRetainedBytes = 256 * 1024;   // serialised size cap per payload

    explicit LiveConnectionPluginBase(const EditorPluginMetadata& meta, const char* connectionPrefix);

protected:
    virtual void OnLivePluginLoad() = 0;
    virtual void OnLivePluginUnload() = 0;

    virtual void OnGameConnected() = 0;
    virtual void OnGameDisconnected() = 0;

    virtual void OnLiveUpdate(float deltaTime) { (void)deltaTime; }

    // Declarative topic registration. Callable at any time (including OnLivePluginLoad).
    // Buffered when disconnected; subscribed immediately when connected.
    // All registered topics auto-unsubscribe on disconnect.
    void RegisterGameTopic(const Dia::Core::StringCRC& topic,
                           GameConnectionManager::DataCallback callback,
                           TopicRetention mode = TopicRetention::kLatest);

    GameConnectionManager* GetGameConnection() const;
    bool IsGameConnected() const;

private:
    void OnPluginLoad() override final;
    void OnPluginUnload() override final;
    void OnUpdate(float deltaTime) override final;

    void HandleConnectionStateChange(bool connected);
    void SubscribeAllTopics();
    void UnsubscribeAllTopics();
    void OnTopicReceived(unsigned int index, const Json::Value& payload);
    void ClearRetained();
    Json::Value BuildStateReply() const;
    void RegisterGetStateAction();
    void DeregisterGetStateAction();

    GameConnectionManager* mGameConnection = nullptr;
    bool mWasConnected = false;
    const char* mPrefix;
    bool mActionRegistered = false;

    struct TopicRegistration {
        Dia::Core::StringCRC topic;
        GameConnectionManager::DataCallback callback;   // wrapper that retains, then calls the plug-in's callback
        GameConnectionManager::DataCallback userCallback;
        TopicRetention mode = TopicRetention::kLatest;

        // Retained data (cleared on disconnect / unload)
        unsigned int count = 0;
        bool truncated = false;
        unsigned int truncatedSize = 0;
        std::chrono::steady_clock::time_point lastReceive;
        Json::Value latest;
        std::vector<Json::Value> ring;   // kOrdered: sized to kOrderedCapacity on first use
        unsigned int ringHead = 0;       // index of oldest
        unsigned int ringSize = 0;
    };
    static const unsigned int kMaxTopics = 16;
    Dia::Core::Containers::DynamicArrayC<TopicRegistration, kMaxTopics> mRegisteredTopics;
};

}} // namespace Dia::Editor
