#include <gtest/gtest.h>

#include <DiaDebugServer/DebugServer.h>
#include <DiaDebugServer/IDebugStateProvider.h>
#include <DiaCore/Containers/Arrays/DynamicArrayC.h>
#include <DiaCore/CRC/StringCRC.h>
#include <DiaCore/Json/external/json/json.h>

#include <string>

namespace
{
    class BookkeepingProvider : public Dia::DebugServer::IDebugStateProvider
    {
    public:
        Dia::Core::StringCRC GetCurrentStage() const override { return Dia::Core::StringCRC("test_stage"); }
        bool IsTransitioning() const override { return false; }
        bool IsShuttingDown()  const override { return false; }
        void GetProcessingUnitIds(Dia::Core::Containers::DynamicArrayC<Dia::Core::StringCRC, 4>&) const override {}
        void GetModulesInPU(const Dia::Core::StringCRC&,
            Dia::Core::Containers::DynamicArrayC<Dia::DebugServer::DebugModuleInfo, 64>&) const override {}
        Dia::DebugServer::IStreamTapTarget* FindStream(const Dia::Core::StringCRC&) override { return nullptr; }
        Json::Value SerializeStreamPayload(const Dia::Core::StringCRC&, const void*, size_t) override { return Json::Value{}; }
    };

    const Json::Value* FindTopic(const Json::Value& result, const char* name)
    {
        const Json::Value& topics = result["topics"];
        for (Json::ArrayIndex i = 0; i < topics.size(); ++i)
        {
            if (topics[i]["name"].asString() == name) return &topics[i];
        }
        return nullptr;
    }
}

class DebugServerTopicBookkeepingTest : public ::testing::Test
{
protected:
    void SetUp() override
    {
        mServer.EnableAutoStart(false);
        mServer.SetStateProvider(&mProvider);
        mServer.Start();
    }
    void TearDown() override { mServer.Stop(); }

    Json::Value Query()
    {
        return mServer.GetQueryRegistry().Execute(Dia::Core::StringCRC("debug.topics"), Json::Value{});
    }

    BookkeepingProvider mProvider;
    Dia::DebugServer::DebugServer mServer;
};

TEST_F(DebugServerTopicBookkeepingTest, EmptyBeforeAnyPublish)
{
    Json::Value r = Query();
    ASSERT_TRUE(r.isMember("topics"));
    ASSERT_TRUE(r["topics"].isArray());
    EXPECT_EQ(r["topics"].size(), 0u);
}

TEST_F(DebugServerTopicBookkeepingTest, ListsTopicsFromAllThreePublishPaths)
{
    Json::Value payload;
    payload["v"] = 1;
    mServer.PublishTopic(Dia::Core::StringCRC("tb.latest"), payload);
    mServer.PublishTopic(Dia::Core::StringCRC("tb.latest"), payload);
    mServer.PublishTopicOrdered(Dia::Core::StringCRC("tb.ordered"), payload);
    mServer.NotifySubscribers(Dia::Core::StringCRC("tb.direct"), payload);

    Json::Value r = Query();
    ASSERT_TRUE(r.isMember("topics"));
    EXPECT_EQ(r["topics"].size(), 3u);

    const Json::Value* latest = FindTopic(r, "tb.latest");
    ASSERT_NE(latest, nullptr);
    EXPECT_EQ((*latest)["mode"].asString(), "latest");
    EXPECT_EQ((*latest)["count"].asUInt(), 2u);
    EXPECT_TRUE((*latest)["lastPublishMs"].isNumeric());

    const Json::Value* ordered = FindTopic(r, "tb.ordered");
    ASSERT_NE(ordered, nullptr);
    EXPECT_EQ((*ordered)["mode"].asString(), "ordered");
    EXPECT_EQ((*ordered)["count"].asUInt(), 1u);

    const Json::Value* direct = FindTopic(r, "tb.direct");
    ASSERT_NE(direct, nullptr);
    EXPECT_EQ((*direct)["mode"].asString(), "direct");
    EXPECT_EQ((*direct)["count"].asUInt(), 1u);
}

TEST_F(DebugServerTopicBookkeepingTest, DrainDoesNotDoubleCount)
{
    Json::Value payload;
    payload["v"] = 1;
    mServer.PublishTopic(Dia::Core::StringCRC("tb.drain"), payload);
    mServer.Tick(0.016f);
    mServer.Tick(0.016f);

    Json::Value r = Query();
    const Json::Value* t = FindTopic(r, "tb.drain");
    ASSERT_NE(t, nullptr);
    EXPECT_EQ((*t)["count"].asUInt(), 1u);
}

TEST_F(DebugServerTopicBookkeepingTest, FullTableDropsNewTopicsWithoutCrash)
{
    Json::Value payload;
    payload["v"] = 1;
    for (int i = 0; i < 200; ++i)
    {
        std::string name = "tb.many." + std::to_string(i);
        mServer.PublishTopicOrdered(Dia::Core::StringCRC(name.c_str()), payload);
        mServer.Tick(0.016f);
    }
    Json::Value r = Query();
    EXPECT_LT(r["topics"].size(), 200u);
    EXPECT_GT(r["topics"].size(), 0u);
}
