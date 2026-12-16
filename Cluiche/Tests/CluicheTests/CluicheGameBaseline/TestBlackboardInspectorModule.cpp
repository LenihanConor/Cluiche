#include <gtest/gtest.h>

#ifdef DIA_DEBUG

#include <DiaBlackboard/Blackboard.h>
#include <DiaDebugServer/IInspectorDataSource.h>
#include <Modules/BlackboardInspectorModule.h>

#include <algorithm>
#include <string>
#include <vector>

namespace
{
    using Cluiche::AppFlow::BlackboardInspectorModule;
    using Dia::Core::StringCRC;
    using Dia::DebugServer::PublishMode;

    struct Recorded { StringCRC topic; PublishMode mode; Json::Value payload; };

    class FakeSink : public Dia::DebugServer::IInspectorPublishSink
    {
    public:
        void Publish(StringCRC topic, const Json::Value& payload, PublishMode mode) override { published.push_back({ topic, mode, payload }); }
        unsigned int GetSubscriberCount(StringCRC) const override { return kUnknownSubscribers; }
        std::vector<Recorded> published;
    };

    struct Marker { int v = 0; };

    bool HasBoard(const Json::Value& payload, const char* id)
    {
        for (const auto& b : payload["boards"])
            if (std::string(b["id"].asCString()) == id) return true;
        return false;
    }

    const Json::Value* FindBoard(const Json::Value& payload, const char* id)
    {
        for (const auto& b : payload["boards"])
            if (std::string(b["id"].asCString()) == id) return &b;
        return nullptr;
    }
}

// AC1
TEST(BlackboardInspectorModule, RegisteredBoardAppearsInPublishWithItsSlots)
{
    BlackboardInspectorModule mod(StringCRC("BBInspectorTest"));
    FakeSink sink;
    mod.ActivateSource(sink);

    Dia::Blackboard::Blackboard board;
    board.Register<Marker>(StringCRC("alpha_slot"));
    board.Register<Marker>(StringCRC("beta_slot"));
    mod.GetRegistry().Register(StringCRC("sim_board"), "SimBoard", board);

    mod.TickSource(0.016f);

    ASSERT_EQ(sink.published.size(), 1u);
    EXPECT_EQ(sink.published[0].topic, StringCRC("blackboard.state"));
    EXPECT_EQ(sink.published[0].mode, PublishMode::kLatest);
    const Json::Value* entry = FindBoard(sink.published[0].payload, "sim_board");
    ASSERT_NE(entry, nullptr);
    EXPECT_STREQ((*entry)["label"].asCString(), "SimBoard");
    ASSERT_EQ((*entry)["slots"].size(), 2u);
    std::vector<std::string> keys;
    for (const auto& s : (*entry)["slots"]) keys.push_back(s["key"].asCString());
    EXPECT_NE(std::find(keys.begin(), keys.end(), "alpha_slot"), keys.end());
    EXPECT_NE(std::find(keys.begin(), keys.end(), "beta_slot"), keys.end());
}

// AC2
TEST(BlackboardInspectorModule, UnregisteredBoardIsAbsentFromNextPublish)
{
    BlackboardInspectorModule mod(StringCRC("BBInspectorTest"));
    FakeSink sink;
    mod.ActivateSource(sink);

    Dia::Blackboard::Blackboard a, b;
    mod.GetRegistry().Register(StringCRC("board_a"), "A", a);
    mod.GetRegistry().Register(StringCRC("board_b"), "B", b);
    mod.TickSource(0.016f);
    ASSERT_EQ(sink.published.size(), 1u);
    ASSERT_TRUE(HasBoard(sink.published[0].payload, "board_a"));
    ASSERT_TRUE(HasBoard(sink.published[0].payload, "board_b"));

    mod.GetRegistry().Unregister(StringCRC("board_b"));
    mod.TickSource(0.016f);

    ASSERT_EQ(sink.published.size(), 2u);
    EXPECT_TRUE(HasBoard(sink.published[1].payload, "board_a"));
    EXPECT_FALSE(HasBoard(sink.published[1].payload, "board_b"));
}

TEST(BlackboardInspectorModule, UnchangedRegistryDoesNotRepublish)
{
    BlackboardInspectorModule mod(StringCRC("BBInspectorTest"));
    FakeSink sink;
    mod.ActivateSource(sink);

    Dia::Blackboard::Blackboard a;
    mod.GetRegistry().Register(StringCRC("board_a"), "A", a);
    mod.TickSource(0.016f);
    mod.TickSource(0.016f);
    mod.TickSource(0.016f);

    EXPECT_EQ(sink.published.size(), 1u);
}

TEST(BlackboardInspectorModule, EmptyRegistryPublishesEmptyBoardsArray)
{
    BlackboardInspectorModule mod(StringCRC("BBInspectorTest"));
    FakeSink sink;
    mod.ActivateSource(sink);

    mod.TickSource(0.016f);

    ASSERT_EQ(sink.published.size(), 1u);
    ASSERT_TRUE(sink.published[0].payload.isMember("boards"));
    EXPECT_EQ(sink.published[0].payload["boards"].size(), 0u);
}

TEST(BlackboardInspectorModule, TickBeforeActivateOrAfterDeactivatePublishesNothing)
{
    BlackboardInspectorModule mod(StringCRC("BBInspectorTest"));
    FakeSink sink;

    mod.TickSource(0.016f);                 // never activated
    mod.ActivateSource(sink);
    mod.DeactivateSource();
    Dia::Blackboard::Blackboard a;
    mod.GetRegistry().Register(StringCRC("board_a"), "A", a);
    mod.TickSource(0.016f);

    EXPECT_TRUE(sink.published.empty());
}

TEST(BlackboardInspectorModule, ReactivateRepublishesCurrentState)
{
    BlackboardInspectorModule mod(StringCRC("BBInspectorTest"));
    FakeSink sink;
    Dia::Blackboard::Blackboard a;
    mod.GetRegistry().Register(StringCRC("board_a"), "A", a);

    mod.ActivateSource(sink);
    mod.TickSource(0.016f);
    mod.DeactivateSource();
    mod.ActivateSource(sink);
    mod.TickSource(0.016f);

    ASSERT_EQ(sink.published.size(), 2u);
    EXPECT_TRUE(HasBoard(sink.published[1].payload, "board_a"));
}

#endif // DIA_DEBUG
