#include <gtest/gtest.h>

#include <DiaDebugServer/InspectorDataSourceBase.h>

#include <vector>

// inspector-publish-channel AC1: the source bases publish through IInspectorPublishSink with the mode
// their strategy implies: state strategies kLatest (retained), event-driven kOrdered.
namespace
{
    using namespace Dia::DebugServer;

    struct Recorded { Dia::Core::StringCRC topic; PublishMode mode; Json::Value payload; };

    class FakeSink : public IInspectorPublishSink
    {
    public:
        void Publish(Dia::Core::StringCRC topic, const Json::Value& payload, PublishMode mode) override
        {
            published.push_back({ topic, mode, payload });
        }
        unsigned int GetSubscriberCount(Dia::Core::StringCRC) const override { return 3; }
        std::vector<Recorded> published;
    };

    class ChangeSource : public ChangeDetectedSourceBase
    {
    public:
        Dia::Core::StringCRC GetTopic() const override { return Dia::Core::StringCRC("test.change"); }
        SourcePolicy GetPolicy() const override { return { SourceStrategy::kChangeDetected, 0.0f, 0, 0.0f }; }
        int value = 1;
    protected:
        unsigned int CollectAndHash(Json::Value& payload) override { payload["v"] = value; return HashCombine(0, static_cast<unsigned int>(value)); }
    };

    class TimerSource : public PeriodicSourceBase
    {
    public:
        Dia::Core::StringCRC GetTopic() const override { return Dia::Core::StringCRC("test.periodic"); }
        SourcePolicy GetPolicy() const override { return { SourceStrategy::kPeriodic, 0.5f, 0, 0.0f }; }
    protected:
        void AccumulateSample(float) override { ++samples; }
        Json::Value BuildPayload() override { Json::Value p; p["n"] = samples; return p; }
        void Reset() override { samples = 0; }
    private:
        int samples = 0;
    };

    class EventSource : public EventDrivenSourceBase
    {
    public:
        Dia::Core::StringCRC GetTopic() const override { return Dia::Core::StringCRC("test.event"); }
        SourcePolicy GetPolicy() const override { return { SourceStrategy::kEventDriven, 0.0f, 0, 0.0f }; }
        void Fire(int v) { Json::Value p; p["v"] = v; Push(p); }
    };
}

TEST(InspectorDataSourceBases, ChangeDetected_PublishesLatest)
{
    FakeSink sink; ChangeSource src;
    src.Activate(&sink);
    src.Tick(0.016f, 1, 1);
    ASSERT_EQ(sink.published.size(), 1u);
    EXPECT_EQ(sink.published[0].mode, PublishMode::kLatest);
    EXPECT_EQ(sink.published[0].payload["v"].asInt(), 1);
    src.Tick(0.016f, 1, 1);                    // unchanged: nothing more
    EXPECT_EQ(sink.published.size(), 1u);
    src.value = 2;
    src.Tick(0.016f, 1, 1);
    ASSERT_EQ(sink.published.size(), 2u);
    EXPECT_EQ(sink.published[1].mode, PublishMode::kLatest);
}

TEST(InspectorDataSourceBases, Periodic_PublishesLatest)
{
    FakeSink sink; TimerSource src;
    src.Activate(&sink);
    src.Tick(0.3f, 1, 1);
    EXPECT_TRUE(sink.published.empty());
    src.Tick(0.3f, 1, 1);
    ASSERT_EQ(sink.published.size(), 1u);
    EXPECT_EQ(sink.published[0].mode, PublishMode::kLatest);
    EXPECT_EQ(sink.published[0].topic, Dia::Core::StringCRC("test.periodic"));
}

TEST(InspectorDataSourceBases, EventDriven_PublishesOrdered)
{
    FakeSink sink; EventSource src;
    src.Activate(&sink);
    src.Fire(1); src.Fire(2);
    ASSERT_EQ(sink.published.size(), 2u);
    EXPECT_EQ(sink.published[0].mode, PublishMode::kOrdered);
    EXPECT_EQ(sink.published[1].mode, PublishMode::kOrdered);
    EXPECT_EQ(sink.published[1].payload["v"].asInt(), 2);
}

TEST(InspectorDataSourceBases, Deactivated_PublishesNothing)
{
    FakeSink sink; ChangeSource src; EventSource ev;
    src.Activate(&sink); ev.Activate(&sink);
    src.Deactivate(); ev.Deactivate();
    src.Tick(0.016f, 1, 1);
    ev.Fire(1);
    EXPECT_TRUE(sink.published.empty());
}
