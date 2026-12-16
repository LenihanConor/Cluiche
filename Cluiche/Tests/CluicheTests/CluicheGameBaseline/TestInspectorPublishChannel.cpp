#include <gtest/gtest.h>

#ifdef DIA_DEBUG

#include <Modules/DebugServerHostModule.h>
#include <Modules/InspectorSources/AppStateSource.h>
#include <Types/InspectorPublishEvent.h>
#include <Types/InspectorPublishStreamSink.h>
#include <DiaCellLayers/Testing/LogCapture.h>
#include <DiaDebugServer/InspectorDataSourceBase.h>
#include <DiaEntity/DebugDataTypes.h>

#include <memory>
#include <vector>

// inspector-publish-channel: Sim->Main publish channel, open source table, app.state source.

namespace
{
    using Cluiche::AppFlow::DebugServerHostModule;
    using Cluiche::AppFlow::InspectorPublishEvent;
    using Cluiche::AppFlow::InspectorPublishStreamSink;
    using Dia::ApplicationFlow::SendResult;
    using Dia::Core::StringCRC;
    using Dia::DebugServer::PublishMode;

    struct Recorded { StringCRC topic; PublishMode mode; Json::Value payload; };

    class FakeSink : public Dia::DebugServer::IInspectorPublishSink
    {
    public:
        void Publish(StringCRC topic, const Json::Value& payload, PublishMode mode) override { published.push_back({ topic, mode, payload }); }
        unsigned int GetSubscriberCount(StringCRC) const override { return 0; }
        std::vector<Recorded> published;
    };

    class TestableHost : public DebugServerHostModule
    {
    public:
        TestableHost() : DebugServerHostModule(StringCRC("InspectorPublishTestHost")) {}
    };

    class NullSource : public Dia::DebugServer::ChangeDetectedSourceBase
    {
    public:
        explicit NullSource(const char* topic) : mTopic(topic) {}
        StringCRC GetTopic() const override { return mTopic; }
        Dia::DebugServer::SourcePolicy GetPolicy() const override { return {}; }
    protected:
        unsigned int CollectAndHash(Json::Value&) override { return 0; }
    private:
        StringCRC mTopic;
    };

    class FakeState : public Dia::DebugServer::IDebugStateProvider
    {
    public:
        StringCRC GetCurrentStage() const override { return StringCRC(stage); }
        bool IsTransitioning() const override { return transitioning; }
        bool IsShuttingDown()  const override { return false; }
        void GetProcessingUnitIds(Dia::Core::Containers::DynamicArrayC<StringCRC, 4>&) const override {}
        void GetModulesInPU(const StringCRC&, Dia::Core::Containers::DynamicArrayC<Dia::DebugServer::DebugModuleInfo, 64>&) const override {}
        Dia::DebugServer::IStreamTapTarget* FindStream(const StringCRC&) override { return nullptr; }
        Json::Value SerializeStreamPayload(const StringCRC&, const void*, size_t) override { return Json::Value(); }
        const char* stage = "Boot";
        bool transitioning = false;
    };
}

// ---- Sim-side sink ----

TEST(InspectorPublishChannel, StreamSink_WritesOneEventPerPublishWithTopicModeAndPayload)
{
    std::vector<InspectorPublishEvent> sent;
    InspectorPublishStreamSink sink([&](const InspectorPublishEvent& e) { sent.push_back(e); return SendResult::kDelivered; });

    Json::Value a; a["v"] = 1;
    sink.Publish(StringCRC("t.latest"), a, PublishMode::kLatest);
    sink.Publish(StringCRC("t.ordered"), a, PublishMode::kOrdered);

    ASSERT_EQ(sent.size(), 2u);
    EXPECT_EQ(sent[0].topic, StringCRC("t.latest"));
    EXPECT_EQ(sent[0].mode, PublishMode::kLatest);
    EXPECT_EQ(sent[0].payload["v"].asInt(), 1);
    EXPECT_EQ(sent[1].mode, PublishMode::kOrdered);
    EXPECT_EQ(sink.GetDroppedCount(), 0ull);
}

TEST(InspectorPublishChannel, StreamSink_SubscriberCountIsUnknown)
{
    InspectorPublishStreamSink sink([](const InspectorPublishEvent&) { return SendResult::kDelivered; });
    EXPECT_EQ(sink.GetSubscriberCount(StringCRC("x")), Dia::DebugServer::IInspectorPublishSink::kUnknownSubscribers);
}

// AC7
TEST(InspectorPublishChannel, StreamSink_CountsAndLogsEveryNonDeliveredSend)
{
    Dia::CellLayers::Testing::LogCapture log("DebugServer");
    SendResult next = SendResult::kDroppedOldest;
    InspectorPublishStreamSink sink([&](const InspectorPublishEvent&) { return next; });

    sink.Publish(StringCRC("t"), Json::Value(), PublishMode::kLatest);
    next = SendResult::kDroppedNewest;
    sink.Publish(StringCRC("t"), Json::Value(), PublishMode::kLatest);
    next = SendResult::kFailLoudRejected;                      // also what an unconnected writer returns
    sink.Publish(StringCRC("t"), Json::Value(), PublishMode::kOrdered);
    next = SendResult::kDelivered;
    sink.Publish(StringCRC("t"), Json::Value(), PublishMode::kOrdered);

    EXPECT_EQ(sink.GetDroppedCount(), 3ull);
    EXPECT_EQ(log.Warnings("InspectorPublish"), 3u);
}

// ---- Host drain (AC3) ----

TEST(InspectorPublishChannel, Host_ForwardsEachEventToTheSinkWithItsModePreserved)
{
    std::vector<InspectorPublishEvent> events(3);
    events[0].topic = StringCRC("a"); events[0].mode = PublishMode::kLatest;  events[0].payload["n"] = 0;
    events[1].topic = StringCRC("b"); events[1].mode = PublishMode::kOrdered; events[1].payload["n"] = 1;
    events[2].topic = StringCRC("a"); events[2].mode = PublishMode::kLatest;  events[2].payload["n"] = 2;

    FakeSink sink;
    DebugServerHostModule::ForwardInspectorPublishes(sink, events.data(), static_cast<unsigned int>(events.size()));

    ASSERT_EQ(sink.published.size(), 3u);
    for (unsigned int i = 0; i < 3; ++i)
    {
        EXPECT_EQ(sink.published[i].topic, events[i].topic);
        EXPECT_EQ(sink.published[i].mode, events[i].mode);
        EXPECT_EQ(sink.published[i].payload["n"].asInt(), static_cast<int>(i));
    }
}

TEST(InspectorPublishChannel, Host_ForwardingNothingPublishesNothing)
{
    FakeSink sink;
    DebugServerHostModule::ForwardInspectorPublishes(sink, nullptr, 0);
    EXPECT_TRUE(sink.published.empty());
}

// ---- Open source table (AC4) ----

TEST(InspectorPublishChannel, Host_Registers32SourcesAndRefusesThe33rdWithAnError)
{
    Dia::CellLayers::Testing::LogCapture log("DebugServer");
    TestableHost host;
    for (unsigned int i = 0; i < DebugServerHostModule::kMaxSources; ++i)
        EXPECT_TRUE(host.RegisterSource(std::make_unique<NullSource>(("t." + std::to_string(i)).c_str()))) << i;
    EXPECT_EQ(host.GetSourceCount(), 32u);

    EXPECT_FALSE(host.RegisterSource(std::make_unique<NullSource>("t.extra")));
    EXPECT_EQ(host.GetSourceCount(), 32u);
    EXPECT_EQ(log.Errors("source table full"), 1u);

    // The host keeps working: freeing a slot lets a new source in.
    EXPECT_TRUE(host.UnregisterSource(StringCRC("t.0")));
    EXPECT_EQ(host.GetSourceCount(), 31u);
    EXPECT_TRUE(host.RegisterSource(std::make_unique<NullSource>("t.extra")));
}

TEST(InspectorPublishChannel, Host_UnregisterOfUnknownTopicIsFalseAndNullRegisterIsRefused)
{
    TestableHost host;
    EXPECT_FALSE(host.UnregisterSource(StringCRC("nobody")));
    EXPECT_FALSE(host.RegisterSource(nullptr));
    EXPECT_EQ(host.GetSourceCount(), 0u);
}

// ---- app.state (AC6, unit side) ----

TEST(InspectorPublishChannel, AppStateSource_PublishesStateLatestAndRepublishesOnlyOnChange)
{
    FakeState state;
    FakeSink sink;
    Cluiche::AppFlow::AppStateSource src(&state);
    src.Activate(&sink);

    src.Tick(0.016f, 1, 1);
    ASSERT_EQ(sink.published.size(), 1u);
    EXPECT_EQ(sink.published[0].topic, StringCRC("app.state"));
    EXPECT_EQ(sink.published[0].mode, PublishMode::kLatest);
    EXPECT_STREQ(sink.published[0].payload["stage"].asCString(), "Boot");
    EXPECT_FALSE(sink.published[0].payload["transitioning"].asBool());

    src.Tick(0.016f, 1, 1);
    EXPECT_EQ(sink.published.size(), 1u);

    state.transitioning = true;
    src.Tick(0.016f, 1, 1);
    ASSERT_EQ(sink.published.size(), 2u);
    EXPECT_TRUE(sink.published[1].payload["transitioning"].asBool());

    state.stage = "Game";
    state.transitioning = false;
    src.Tick(0.016f, 1, 1);
    ASSERT_EQ(sink.published.size(), 3u);
    EXPECT_STREQ(sink.published[2].payload["stage"].asCString(), "Game");
}

// migrate-economy-entity-ai AC2: EntityInspectorModule builds its event with the default mode and the host forwards
// the mode untouched, so entity.inspect reaches DebugServer::Publish as kLatest, which retains and replays it to a
// late subscriber (SLOW_DebugServerPublishTopicTest.SubscribeAfterPublish_ReplaysRetainedValue).
TEST(InspectorPublishChannel, EntityInspect_DefaultsToLatestAndHostForwardsItAsLatest)
{
    InspectorPublishEvent evt;
    evt.topic = Dia::Entity::DebugDataType::kEntityInspect;
    evt.payload["frame"] = 7;
    EXPECT_EQ(evt.mode, PublishMode::kLatest);

    FakeSink sink;
    DebugServerHostModule::ForwardInspectorPublishes(sink, &evt, 1u);

    ASSERT_EQ(sink.published.size(), 1u);
    EXPECT_EQ(sink.published[0].topic, StringCRC("entity.inspect"));
    EXPECT_EQ(sink.published[0].mode, PublishMode::kLatest);
    EXPECT_EQ(sink.published[0].payload["frame"].asInt(), 7);
}

#endif // DIA_DEBUG
