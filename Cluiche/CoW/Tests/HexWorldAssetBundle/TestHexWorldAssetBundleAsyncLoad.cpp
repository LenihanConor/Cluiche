// HexWorldAssetBundleAsyncLoad: a baked bundle load never does its heavy work inline on the sim thread.
//  - BundleLoader: the Prepare step (read + parse + check every bundle file, hash the baked terrain) goes to a job seam; the
//    loader reports "prepare" until the job has run, then behaves exactly as the inline one (events, errors, hash).
//  - WorldGenerationModule: BeginImportWorldFromDocument returns at once with the parse, validation and content hash on a job;
//    DoUpdate adopts the result; a failure carries the synchronous path's text; the hash equals the synchronous one.
//  - WorldGenTerrainSignal: Pending until the import is adopted, Failed (with the text) when it is refused.
#include <World/WorldGen/WorldGenerationModule.h>   // first: RandomStream.h must precede windows.h (min/max macros)
#include <World/WorldGen/WorldGenTerrainSignal.h>
#include <World/WorldGen/CoWTesting/CoWTerrainRulesTestHelpers.h>
#include <World/AssetBundle/Testing/BundleLoaderFixture.h>
#include <DraoiHexWorld/Testing/BiomeTestRegistry.h>
#include <DraoiHexWorldAssetBundle/WorldContentHash.h>
#include <TestPaths.h>
#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <functional>
#include <sstream>
#include <string>
#include <vector>

using namespace CoW;
using namespace CoW::Testing;
using Dia::Core::StringCRC;
namespace fs = std::filesystem;

namespace
{
    // Stands in for the job pool: jobs queue up and run when the test says so (on the test thread).
    struct JobQueue
    {
        std::vector<std::function<void()>> jobs;
        bool refuse = false;
        bool Submit(std::function<void()> job)
        {
            if (refuse) return false;
            jobs.push_back(std::move(job));
            return true;
        }
        void RunAll()
        {
            std::vector<std::function<void()>> now;
            now.swap(jobs);
            for (auto& j : now) j();
        }
    };

    // ---- loader ---------------------------------------------------------------------------------------------------

    TEST(HexWorldAssetBundleAsyncLoad, LoaderPrepareStaysPendingUntilTheJobRunsThenLoadsLikeTheInlineOne)
    {
        BundleLoaderFixture f;
        JobQueue q;
        f.seams.submit = [&q](std::function<void()> j) { return q.Submit(std::move(j)); };
        BundleLoader loader(f.seams);
        std::string err;
        ASSERT_TRUE(loader.RequestLoad("isle", err));
        for (int i = 0; i < 5; ++i) loader.Update();
        EXPECT_EQ(loader.State(), BundleLoadState::Prepare);   // nothing was read inline: the check waits for the job
        EXPECT_EQ(q.jobs.size(), 1u);
        EXPECT_EQ(f.Applies(), 0u);

        q.RunAll();
        RunToEnd(loader, f);
        EXPECT_EQ(loader.State(), BundleLoadState::Done) << loader.LastError();
        EXPECT_EQ(loader.LoadedBundleId(), "isle");
        EXPECT_EQ(f.events.loaded.size(), 1u);
        EXPECT_TRUE(f.events.failed.empty());
        EXPECT_EQ(loader.LoadedTerrainHash(), BundleLoaderFixture::HashOfTerrain());   // hashed with the check
    }

    TEST(HexWorldAssetBundleAsyncLoad, LoaderPrepareFailureReportsTheSameErrorAsTheInlineCheck)
    {
        std::string inlineError;
        {
            BundleLoaderFixture f;
            BundleLoader loader(f.seams);
            std::string err;
            ASSERT_TRUE(loader.RequestLoad("nope", err));
            RunToEnd(loader, f);
            ASSERT_EQ(loader.State(), BundleLoadState::Failed);
            inlineError = loader.LastError();
        }
        BundleLoaderFixture f;
        JobQueue q;
        f.seams.submit = [&q](std::function<void()> j) { return q.Submit(std::move(j)); };
        BundleLoader loader(f.seams);
        std::string err;
        ASSERT_TRUE(loader.RequestLoad("nope", err));
        loader.Update();
        EXPECT_EQ(loader.State(), BundleLoadState::Prepare);
        q.RunAll();
        RunToEnd(loader, f);
        EXPECT_EQ(loader.State(), BundleLoadState::Failed);
        EXPECT_EQ(loader.LastError(), inlineError);
        ASSERT_EQ(f.events.failed.size(), 1u);
        EXPECT_EQ(f.events.failed[0].step, 1u);
        EXPECT_EQ(f.events.failed[0].message, inlineError);
    }

    TEST(HexWorldAssetBundleAsyncLoad, LoaderRefusedSubmitRunsTheCheckInline)
    {
        BundleLoaderFixture f;
        JobQueue q;
        q.refuse = true;
        f.seams.submit = [&q](std::function<void()> j) { return q.Submit(std::move(j)); };
        BundleLoader loader(f.seams);
        std::string err;
        ASSERT_TRUE(loader.RequestLoad("isle", err));
        RunToEnd(loader, f);
        EXPECT_EQ(loader.State(), BundleLoadState::Done) << loader.LastError();
        EXPECT_EQ(f.CountLogs(BundleLogLevel::Warning), 1);   // one warning that the pool refused
    }

    TEST(HexWorldAssetBundleAsyncLoad, LoaderCancelledWhilePreparingCanLoadAgainAfterTheJobFinished)
    {
        BundleLoaderFixture f;
        JobQueue q;
        f.seams.submit = [&q](std::function<void()> j) { return q.Submit(std::move(j)); };
        BundleLoader loader(f.seams);
        std::string err;
        ASSERT_TRUE(loader.RequestLoad("isle", err));
        loader.Update();
        loader.Cancel("stage change");
        EXPECT_EQ(loader.State(), BundleLoadState::Failed);
        q.RunAll();   // the abandoned job finishes into a result nobody reads
        ASSERT_TRUE(loader.RequestLoad("isle", err));
        loader.Update();
        q.RunAll();
        RunToEnd(loader, f);
        EXPECT_EQ(loader.State(), BundleLoadState::Done) << loader.LastError();
        EXPECT_EQ(f.events.loaded.size(), 1u);
    }

    TEST(HexWorldAssetBundleAsyncLoad, LoaderLateTerrainRefusalReadsLikeTheSynchronousOne)
    {
        struct RefusingSignal : ITerrainLoadSignal
        {
            Result Poll() override { return Result::Failed; }
            uint32_t WorldRevision() const override { return 1; }
            std::string FailureText() const override { return "terrain world document import failed: boom"; }
            void Settle() override { ++settles; }
            int settles = 0;
        } signal;
        BundleLoaderFixture f;
        f.seams.terrain = &signal;
        BundleLoader loader(f.seams);
        std::string err;
        ASSERT_TRUE(loader.RequestLoad("isle", err));
        RunToEnd(loader, f);
        EXPECT_EQ(loader.State(), BundleLoadState::Failed);
        EXPECT_NE(loader.LastError().find("refused: terrain world document import failed: boom"), std::string::npos) << loader.LastError();
        EXPECT_GE(signal.settles, 1);   // the participant's job must be done with the document before the load is over
    }

    // ---- world generation module ----------------------------------------------------------------------------------

    class Probe : public WorldGenerationModule
    {
    public:
        explicit Probe(const StringCRC& id) : WorldGenerationModule(id) {}
        void CallUpdate()
        {
            Dia::SimTime::SimTimeContext ctx{ Dia::Core::TimeAbsolute::Zero(), Dia::Core::TimeRelative::Zero(), 0, 1.0f, false };
            DoUpdate(ctx);
        }
    };

    struct Side
    {
        Probe module{ StringCRC("WorldGenerationModule") };
        bool rulesReady = [this]
        {
            module.SetRulesSidecarText(CoW::WorldGeneration::TestSidecarText());
            module.LoadRulesSidecar();
            module.GetSession().SetBiomeRegistry(&::Draoi::HexWorld::Testing::ShippedBiomeRegistry());
            return true;
        }();
        Dia::Maths::RandomStream rng{ 1 };
        void Settle() { for (int i = 0; i < 200 && (module.GetSession().IsDirty() || module.GetSession().IsGenerating()); ++i) module.GetSession().Tick(rng); }
    };

    // The `.wld.json` document a settled Small world exports.
    Json::Value ExportedDocument(std::string& hashOut)
    {
        Side side;
        side.Settle();
        const fs::path file = Dia::Testing::TempDir() / "cow_async_import" / "doc.wld.json";
        std::error_code ec;
        fs::create_directories(file.parent_path(), ec);
        EXPECT_TRUE(side.module.ExportWorldFileToPath(file.string())["success"].asBool());
        hashOut = side.module.GetWorldContentHash();
        std::ifstream in(file, std::ios::binary);
        std::stringstream ss;
        ss << in.rdbuf();
        Json::Value doc;
        Json::CharReaderBuilder b;
        std::string errs;
        std::istringstream is(ss.str());
        EXPECT_TRUE(Json::parseFromStream(b, is, &doc, &errs)) << errs;
        return doc;
    }

    TEST(HexWorldAssetBundleAsyncLoad, ModuleImportReturnsPendingAndAdoptsOnTheNextUpdate)
    {
        std::string exportedHash;
        const Json::Value doc = ExportedDocument(exportedHash);
        Side s;
        JobQueue q;
        s.module.SetImportJobSubmitter([&q](std::function<void()> j) { return q.Submit(std::move(j)); });
        ASSERT_TRUE(s.module.CanImportAsync());

        const Json::Value r = s.module.BeginImportWorldFromDocument(doc);
        ASSERT_TRUE(r["success"].asBool()) << r["error"].asString();
        EXPECT_TRUE(r["pending"].asBool());
        EXPECT_TRUE(s.module.IsImportPending());
        EXPECT_EQ(s.module.GetWorldRevision(), 0u);   // the request did not import anything inline
        ASSERT_EQ(q.jobs.size(), 1u);

        s.module.CallUpdate();                        // job not run yet: still waiting, still no world
        EXPECT_TRUE(s.module.IsImportPending());
        EXPECT_EQ(s.module.GetWorldRevision(), 0u);

        q.RunAll();
        EXPECT_EQ(s.module.GetWorldRevision(), 0u);   // the worker never touches the session
        s.module.CallUpdate();                        // adopted here, on the sim thread
        EXPECT_FALSE(s.module.IsImportPending());
        EXPECT_EQ(s.module.GetWorldRevision(), 1u);
        EXPECT_TRUE(s.module.GetSession().IsLocked());
        EXPECT_TRUE(s.module.ImportFailureText().empty());
        EXPECT_EQ(s.module.GetWorldContentHash(), exportedHash);
    }

    TEST(HexWorldAssetBundleAsyncLoad, ModuleAsyncHashEqualsTheSynchronousImportHash)
    {
        std::string exportedHash;
        const Json::Value doc = ExportedDocument(exportedHash);
        Side sync;
        ASSERT_TRUE(sync.module.ImportWorldFileFromDocument(doc)["success"].asBool());
        const std::string syncHash = sync.module.GetWorldContentHash();   // computed lazily on the sim thread

        Side async;
        JobQueue q;
        async.module.SetImportJobSubmitter([&q](std::function<void()> j) { return q.Submit(std::move(j)); });
        ASSERT_TRUE(async.module.BeginImportWorldFromDocument(doc)["pending"].asBool());
        q.RunAll();
        async.module.CallUpdate();
        ASSERT_EQ(async.module.GetWorldRevision(), 1u);
        EXPECT_EQ(async.module.GetWorldContentHash(), syncHash);
        EXPECT_EQ(syncHash.size(), 16u);
    }

    TEST(HexWorldAssetBundleAsyncLoad, ModuleAsyncFailureCarriesTheSynchronousText)
    {
        Json::Value bad(Json::objectValue);
        bad["not"] = "a world";
        Side sync;
        const Json::Value syncReply = sync.module.ImportWorldFileFromDocument(bad);
        ASSERT_FALSE(syncReply["success"].asBool());

        Side s;
        JobQueue q;
        s.module.SetImportJobSubmitter([&q](std::function<void()> j) { return q.Submit(std::move(j)); });
        ASSERT_TRUE(s.module.BeginImportWorldFromDocument(bad)["pending"].asBool());
        q.RunAll();
        s.module.CallUpdate();
        EXPECT_FALSE(s.module.IsImportPending());
        EXPECT_EQ(s.module.GetWorldRevision(), 0u);   // all-or-nothing
        EXPECT_EQ(s.module.ImportFailureText(), WorldGenerationModule::DocumentImportFailureText(syncReply["error"].asString()));
        EXPECT_NE(s.module.ImportFailureText().find("terrain world document import failed: cannot import world document"), std::string::npos);
    }

    TEST(HexWorldAssetBundleAsyncLoad, ModuleWithoutAPoolImportsInline)
    {
        std::string exportedHash;
        const Json::Value doc = ExportedDocument(exportedHash);
        Side s;
        EXPECT_FALSE(s.module.CanImportAsync());
        const Json::Value r = s.module.BeginImportWorldFromDocument(doc);
        ASSERT_TRUE(r["success"].asBool()) << r["error"].asString();
        EXPECT_FALSE(r["pending"].asBool());
        EXPECT_EQ(s.module.GetWorldRevision(), 1u);
    }

    TEST(HexWorldAssetBundleAsyncLoad, ModuleRefusedJobFallsBackToAnInlineImport)
    {
        std::string exportedHash;
        const Json::Value doc = ExportedDocument(exportedHash);
        Side s;
        JobQueue q;
        q.refuse = true;
        s.module.SetImportJobSubmitter([&q](std::function<void()> j) { return q.Submit(std::move(j)); });
        const Json::Value r = s.module.BeginImportWorldFromDocument(doc);
        ASSERT_TRUE(r["success"].asBool()) << r["error"].asString();
        EXPECT_FALSE(r["pending"].asBool());
        EXPECT_EQ(s.module.GetWorldRevision(), 1u);
        EXPECT_FALSE(s.module.IsImportPending());
    }

    TEST(HexWorldAssetBundleAsyncLoad, ModuleRefusesASecondImportWhileOneRuns)
    {
        std::string exportedHash;
        const Json::Value doc = ExportedDocument(exportedHash);
        Side s;
        JobQueue q;
        s.module.SetImportJobSubmitter([&q](std::function<void()> j) { return q.Submit(std::move(j)); });
        ASSERT_TRUE(s.module.BeginImportWorldFromDocument(doc)["pending"].asBool());
        const Json::Value second = s.module.BeginImportWorldFromDocument(doc);
        EXPECT_FALSE(second["success"].asBool());
        EXPECT_EQ(q.jobs.size(), 1u);
        q.RunAll();
        s.module.SettleImport();   // returns at once: the job already finished
        EXPECT_FALSE(s.module.IsImportPending());
    }

    TEST(HexWorldAssetBundleAsyncLoad, TerrainSignalIsPendingUntilAdoptedThenComplete)
    {
        std::string exportedHash;
        const Json::Value doc = ExportedDocument(exportedHash);
        Side s;
        JobQueue q;
        s.module.SetImportJobSubmitter([&q](std::function<void()> j) { return q.Submit(std::move(j)); });
        WorldGenTerrainSignal signal;
        signal.SetModule(&s.module);
        signal.Arm();
        ASSERT_TRUE(s.module.BeginImportWorldFromDocument(doc)["pending"].asBool());
        EXPECT_EQ(signal.Poll(), ITerrainLoadSignal::Result::Pending);
        q.RunAll();
        EXPECT_EQ(signal.Poll(), ITerrainLoadSignal::Result::Pending);   // delivered but not adopted yet
        s.module.CallUpdate();
        EXPECT_EQ(signal.Poll(), ITerrainLoadSignal::Result::Complete);
        EXPECT_EQ(signal.WorldRevision(), 1u);
        EXPECT_TRUE(signal.FailureText().empty());
    }

    TEST(HexWorldAssetBundleAsyncLoad, TerrainSignalReportsARefusedImportAsFailedWithItsText)
    {
        Json::Value bad(Json::objectValue);
        bad["not"] = "a world";
        Side s;
        JobQueue q;
        s.module.SetImportJobSubmitter([&q](std::function<void()> j) { return q.Submit(std::move(j)); });
        WorldGenTerrainSignal signal;
        signal.SetModule(&s.module);
        signal.Arm();
        ASSERT_TRUE(s.module.BeginImportWorldFromDocument(bad)["pending"].asBool());
        q.RunAll();
        s.module.CallUpdate();
        EXPECT_EQ(signal.Poll(), ITerrainLoadSignal::Result::Failed);
        EXPECT_NE(signal.FailureText().find("terrain world document import failed: "), std::string::npos);
        signal.Arm();   // the next load starts clean
        EXPECT_TRUE(signal.FailureText().empty());
    }
}
