#include "DiaEditor/Plugin/LiveConnectionPluginBase.h"
#include <DiaEditor/Plugin/PluginServiceLocator.h>
#include <DiaEditor/LiveConnection/GameConnectionManager.h>
#include <DiaObservation/Log/DiaLog.h>
#include <DiaCore/Json/external/json/json.h>
#include <DiaEditor/EditorActions/EditorActionRegistryService.h>
#include <DiaEditor/EditorActions/EditorActionDescriptor.h>
#include <DiaEditor/EditorActions/EditorActionRegistry.h>
#include <memory>
#include <streambuf>
#include <ostream>

namespace Dia { namespace Editor {

namespace
{
    // Counts bytes written without allocating, so the size cap check costs no string copy.
    class CountingStreamBuf : public std::streambuf
    {
    public:
        size_t count = 0;
    protected:
        std::streamsize xsputn(const char*, std::streamsize n) override { count += static_cast<size_t>(n); return n; }
        int_type overflow(int_type c) override { if (c != traits_type::eof()) ++count; return traits_type::not_eof(c); }
    };

    size_t SerialisedSize(const Json::Value& v)
    {
        CountingStreamBuf buf;
        std::ostream os(&buf);
        Json::StreamWriterBuilder builder;
        builder["indentation"] = "";
        std::unique_ptr<Json::StreamWriter> writer(builder.newStreamWriter());
        writer->write(v, &os);
        return buf.count;
    }
}

LiveConnectionPluginBase::LiveConnectionPluginBase(const EditorPluginMetadata& meta, const char* connectionPrefix)
    : EditorPluginBase(meta)
    , mPrefix(connectionPrefix)
{}

void LiveConnectionPluginBase::OnPluginLoad()
{
    mGameConnection = (GetServices() != nullptr)
        ? GetServices()->GetService<GameConnectionManager>()
        : nullptr;

    if (mGameConnection == nullptr)
    {
        DIA_LOG_WARNING("LiveConnectionPluginBase", "GameConnectionManager service not found");
    }

    char handlerTopic[Dia::Core::StringCRC::kStringLength];
    snprintf(handlerTopic, sizeof(handlerTopic), "%s.get_connection_state", mPrefix);
    RegisterHandler(Dia::Core::StringCRC(handlerTopic),
        [this](const Json::Value& /*data*/) -> Json::Value
        {
            Json::Value result;
            result["connected"] = IsGameConnected();
            return result;
        });

    OnLivePluginLoad();

    // After OnLivePluginLoad so a plug-in's own <prefix>.get_state action wins.
    RegisterGetStateAction();

    if (mGameConnection != nullptr && mGameConnection->IsConnected())
    {
        mWasConnected = true;
        SubscribeAllTopics();

        Json::Value state;
        state["connected"] = true;
        char stateTopic[Dia::Core::StringCRC::kStringLength];
        snprintf(stateTopic, sizeof(stateTopic), "%s.connection_state", mPrefix);
        if (GetBridge() != nullptr)
        {
            GetBridge()->NotifyUIDataChanged(stateTopic, state);
        }
        OnGameConnected();
    }
}

void LiveConnectionPluginBase::OnUpdate(float deltaTime)
{
    if (mGameConnection != nullptr)
    {
        const bool nowConnected = mGameConnection->IsConnected();
        if (nowConnected != mWasConnected)
        {
            HandleConnectionStateChange(nowConnected);
            mWasConnected = nowConnected;
        }
    }

    OnLiveUpdate(deltaTime);
}

void LiveConnectionPluginBase::OnPluginUnload()
{
    if (mWasConnected)
    {
        UnsubscribeAllTopics();
    }

    OnLivePluginUnload();

    DeregisterGetStateAction();
    ClearRetained();

    mGameConnection = nullptr;
    mWasConnected = false;
}

void LiveConnectionPluginBase::HandleConnectionStateChange(bool connected)
{
    char stateTopic[Dia::Core::StringCRC::kStringLength];
    snprintf(stateTopic, sizeof(stateTopic), "%s.connection_state", mPrefix);

    if (connected)
    {
        SubscribeAllTopics();

        Json::Value state;
        state["connected"] = true;
        if (GetBridge() != nullptr)
        {
            GetBridge()->NotifyUIDataChanged(stateTopic, state);
        }

        OnGameConnected();
    }
    else
    {
        UnsubscribeAllTopics();
        ClearRetained();

        Json::Value state;
        state["connected"] = false;
        if (GetBridge() != nullptr)
        {
            GetBridge()->NotifyUIDataChanged(stateTopic, state);
        }

        OnGameDisconnected();
    }
}

void LiveConnectionPluginBase::SubscribeAllTopics()
{
    for (unsigned int i = 0; i < mRegisteredTopics.Size(); ++i)
    {
        mGameConnection->Subscribe(mRegisteredTopics[i].topic, mRegisteredTopics[i].callback);
    }
}

void LiveConnectionPluginBase::UnsubscribeAllTopics()
{
    for (unsigned int i = 0; i < mRegisteredTopics.Size(); ++i)
    {
        mGameConnection->Unsubscribe(mRegisteredTopics[i].topic);
    }
}

void LiveConnectionPluginBase::RegisterGameTopic(const Dia::Core::StringCRC& topic,
                                                  GameConnectionManager::DataCallback callback,
                                                  TopicRetention mode)
{
    if (mRegisteredTopics.Size() >= kMaxTopics)
    {
        DIA_LOG_WARNING("LiveConnectionPluginBase", "RegisterGameTopic: topic table full");
        return;
    }

    const unsigned int index = mRegisteredTopics.Size();

    TopicRegistration reg;
    reg.topic = topic;
    reg.userCallback = callback;
    reg.mode = mode;
    reg.callback = [this, index](const Json::Value& payload)
    {
        OnTopicReceived(index, payload);
    };
    mRegisteredTopics.Add(reg);

    if (mWasConnected && mGameConnection != nullptr)
    {
        mGameConnection->Subscribe(topic, mRegisteredTopics[index].callback);
    }
}

void LiveConnectionPluginBase::OnTopicReceived(unsigned int index, const Json::Value& payload)
{
    TopicRegistration& reg = mRegisteredTopics[index];
    ++reg.count;
    reg.lastReceive = std::chrono::steady_clock::now();

    const size_t size = SerialisedSize(payload);
    if (size > kMaxRetainedBytes)
    {
        if (!reg.truncated)
        {
            DIA_LOG_WARNING("LiveConnectionPluginBase", "%s: topic '%s' payload %u bytes exceeds retention cap %u; not retained",
                mPrefix, reg.topic.AsChar(), static_cast<unsigned int>(size), static_cast<unsigned int>(kMaxRetainedBytes));
        }
        reg.truncated = true;
        reg.truncatedSize = static_cast<unsigned int>(size);
        if (reg.mode == TopicRetention::kLatest)
        {
            reg.latest = Json::Value();
        }
    }
    else if (reg.mode == TopicRetention::kLatest)
    {
        reg.truncated = false;
        reg.truncatedSize = 0;
        reg.latest = payload;
    }
    else
    {
        if (reg.ring.empty())
        {
            reg.ring.resize(kOrderedCapacity);
        }
        if (reg.ringSize == kOrderedCapacity)
        {
            reg.ring[reg.ringHead] = payload;
            reg.ringHead = (reg.ringHead + 1) % kOrderedCapacity;
        }
        else
        {
            reg.ring[(reg.ringHead + reg.ringSize) % kOrderedCapacity] = payload;
            ++reg.ringSize;
        }
    }

    if (reg.userCallback)
    {
        reg.userCallback(payload);
    }
}

void LiveConnectionPluginBase::ClearRetained()
{
    for (unsigned int i = 0; i < mRegisteredTopics.Size(); ++i)
    {
        TopicRegistration& reg = mRegisteredTopics[i];
        reg.count = 0;
        reg.truncated = false;
        reg.truncatedSize = 0;
        reg.latest = Json::Value();
        reg.ring.clear();
        reg.ringHead = 0;
        reg.ringSize = 0;
    }
}

Json::Value LiveConnectionPluginBase::BuildStateReply() const
{
    Json::Value reply;
    reply["connected"] = IsGameConnected();
    Json::Value topics(Json::objectValue);
    const auto now = std::chrono::steady_clock::now();

    for (unsigned int i = 0; i < mRegisteredTopics.Size(); ++i)
    {
        const TopicRegistration& reg = mRegisteredTopics[i];
        Json::Value entry(Json::objectValue);
        entry["count"] = reg.count;
        entry["ageMs"] = (reg.count == 0)
            ? -1
            : static_cast<Json::Int64>(std::chrono::duration_cast<std::chrono::milliseconds>(now - reg.lastReceive).count());
        entry["truncated"] = reg.truncated;
        if (reg.truncated)
        {
            entry["size"] = reg.truncatedSize;
        }

        if (reg.mode == TopicRetention::kLatest)
        {
            entry["payload"] = reg.latest;
        }
        else
        {
            Json::Value events(Json::arrayValue);
            for (unsigned int k = 0; k < reg.ringSize; ++k)
            {
                events.append(reg.ring[(reg.ringHead + k) % kOrderedCapacity]);
            }
            entry["events"] = events;
        }

        topics[reg.topic.AsChar()] = entry;
    }

    reply["topics"] = topics;
    return reply;
}

void LiveConnectionPluginBase::RegisterGetStateAction()
{
    mActionRegistered = false;
    if (GetServices() == nullptr)
    {
        return;
    }
    EditorActionRegistryService* regSvc = GetServices()->GetService<EditorActionRegistryService>();
    if (regSvc == nullptr || regSvc->GetRegistry() == nullptr)
    {
        return;
    }

    char actionName[Dia::Core::StringCRC::kStringLength];
    snprintf(actionName, sizeof(actionName), "%s.get_state", mPrefix);
    const Dia::Core::StringCRC name(actionName);

    if (regSvc->GetRegistry()->GetManifest().FindByName(name) != nullptr)
    {
        DIA_LOG_INFO("LiveConnectionPluginBase", "Plug-in already defines a get_state action; skipping native one");
        return;
    }

    EditorActionDescriptor action;
    action.name             = name;
    action.meta.description = "Returns the retained live topic data this plug-in received from the game. No params. Read-only.";
    action.meta.category    = mPrefix;
    action.meta.owner       = GetName();
    action.meta.effect      = Dia::API::CommandEffect::kObserve;
    action.meta.noArgs      = true;
    action.dispatchThread   = DispatchThread::kMainThread;
    action.handler          = [this](const Json::Value&) { return BuildStateReply(); };
    mActionRegistered = regSvc->GetRegistry()->RegisterAction(action);
}

void LiveConnectionPluginBase::DeregisterGetStateAction()
{
    if (!mActionRegistered || GetServices() == nullptr)
    {
        return;
    }
    EditorActionRegistryService* regSvc = GetServices()->GetService<EditorActionRegistryService>();
    if (regSvc != nullptr && regSvc->GetRegistry() != nullptr)
    {
        regSvc->GetRegistry()->DeregisterActionsForOwner(Dia::Core::StringCRC(GetName()));
    }
    mActionRegistered = false;
}

GameConnectionManager* LiveConnectionPluginBase::GetGameConnection() const
{
    return mGameConnection;
}

bool LiveConnectionPluginBase::IsGameConnected() const
{
    return mGameConnection != nullptr && mGameConnection->IsConnected();
}

}} // namespace Dia::Editor
