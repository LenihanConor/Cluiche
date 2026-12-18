// TestCellFieldBakeRegistry.cpp - AC 12: GatherFromRegistry adapter

#include <gtest/gtest.h>
#include <DiaCellFieldBake/CellFieldBake.h>
#include <DiaCellFieldBake/CellFieldBakeRegistry.h>
#include <DiaCellFieldBake/TexelOwner.h>
#include <DiaCellFieldBake/Testing/HexTestGrid.h>
#include <DiaCellLayers/Testing/LayerReaderTestSupport.h>

#include <thread>
#include <vector>

using namespace Dia::CellFieldBake;
using namespace Dia::CellLayers;
using namespace Dia::CellLayers::Testing;
using Dia::CellFieldBake::Testing::HexTestGrid;
using Dia::Core::StringCRC;

namespace
{
    constexpr uint32_t kW = 6;
    constexpr uint32_t kH = 5;
    constexpr uint32_t kN = kW * kH;

    struct CellFieldBakeRegistry : ::testing::Test
    {
        HexTestGrid grid{ kW, kH };
        HexTestGrid otherGrid{ kW, kH };
        CellLayerRegistry registry{ nullptr, &FakePuIdFn };
        CountingLayerProvider prim, sec, s0, s1;
        StringCRC scalarIds[2] = { StringCRC("s0"), StringCRC("s1") };
        RegistryLayerIds ids;
        InputScratch scratch;
        BakeInputs out;
        StringCRC failed;

        void SetUp() override
        {
            FakePuId() = 1;
            prim.values.resize(kN); sec.values.resize(kN); s0.values.resize(kN); s1.values.resize(kN);
            for (uint32_t i = 0; i < kN; ++i)
            {
                prim.values[i] = static_cast<float>(i % 3);
                sec.values[i] = static_cast<float>(i % 7);
                s0.values[i] = 0.5f * static_cast<float>(i);
                s1.values[i] = 2.0f - 0.1f * static_cast<float>(i);
            }
            ids.primaryClass = StringCRC("prim");
            ids.secondaryClass = StringCRC("sec");
            ids.scalars = scalarIds;
            ids.scalarCount = 2;
        }
        void RegisterAll(const Dia::Graphics::CellGridDesc* g = nullptr)
        {
            const Dia::Graphics::CellGridDesc* d = g ? g : &grid.desc;
            registry.Register(MakeCountingLayer("prim", d, prim, CellValueKind::Category));
            registry.Register(MakeCountingLayer("sec", d, sec, CellValueKind::Category));
            registry.Register(MakeCountingLayer("s0", d, s0));
            registry.Register(MakeCountingLayer("s1", d, s1));
        }
    };
}

TEST_F(CellFieldBakeRegistry, ReadsEveryNamedLayerIntoScratch)
{
    RegisterAll();
    ASSERT_EQ(InputResult::Ok, GatherFromRegistry(registry, ids, scratch, out, &failed));
    EXPECT_EQ(&grid.desc, out.grid);
    EXPECT_EQ(2u, out.scalarCount);
    EXPECT_EQ(nullptr, out.outsideScalars);
    ASSERT_NE(nullptr, out.primaryClass);
    ASSERT_NE(nullptr, out.secondaryClass);
    ASSERT_NE(nullptr, out.scalarLayers);
    for (uint32_t i = 0; i < kN; ++i)
    {
        EXPECT_EQ(static_cast<uint8_t>(i % 3), out.primaryClass[i]);
        EXPECT_EQ(static_cast<uint8_t>(i % 7), out.secondaryClass[i]);
        EXPECT_EQ(s0.values[i], out.scalarLayers[0][i]);
        EXPECT_EQ(s1.values[i], out.scalarLayers[1][i]);
    }
}

TEST_F(CellFieldBakeRegistry, ZeroScalarsIsAllowedWithNullScalars)
{
    RegisterAll();
    ids.scalars = nullptr;
    ids.scalarCount = 0;
    ASSERT_EQ(InputResult::Ok, GatherFromRegistry(registry, ids, scratch, out, &failed));
    EXPECT_EQ(0u, out.scalarCount);
}

TEST_F(CellFieldBakeRegistry, MissingPrimaryReportsId)
{
    registry.Register(MakeCountingLayer("sec", &grid.desc, sec));
    registry.Register(MakeCountingLayer("s0", &grid.desc, s0));
    registry.Register(MakeCountingLayer("s1", &grid.desc, s1));
    EXPECT_EQ(InputResult::MissingLayer, GatherFromRegistry(registry, ids, scratch, out, &failed));
    EXPECT_EQ(StringCRC("prim"), failed);
}

TEST_F(CellFieldBakeRegistry, MissingSecondaryReportsId)
{
    registry.Register(MakeCountingLayer("prim", &grid.desc, prim));
    registry.Register(MakeCountingLayer("s0", &grid.desc, s0));
    registry.Register(MakeCountingLayer("s1", &grid.desc, s1));
    EXPECT_EQ(InputResult::MissingLayer, GatherFromRegistry(registry, ids, scratch, out, &failed));
    EXPECT_EQ(StringCRC("sec"), failed);
}

TEST_F(CellFieldBakeRegistry, MissingScalarReportsId)
{
    registry.Register(MakeCountingLayer("prim", &grid.desc, prim));
    registry.Register(MakeCountingLayer("sec", &grid.desc, sec));
    registry.Register(MakeCountingLayer("s0", &grid.desc, s0));
    EXPECT_EQ(InputResult::MissingLayer, GatherFromRegistry(registry, ids, scratch, out, &failed));
    EXPECT_EQ(StringCRC("s1"), failed);
}

TEST_F(CellFieldBakeRegistry, GridMismatchReportsOffendingLayer)
{
    registry.Register(MakeCountingLayer("prim", &grid.desc, prim));
    registry.Register(MakeCountingLayer("sec", &grid.desc, sec));
    registry.Register(MakeCountingLayer("s0", &grid.desc, s0));
    registry.Register(MakeCountingLayer("s1", &otherGrid.desc, s1));
    EXPECT_EQ(InputResult::GridMismatch, GatherFromRegistry(registry, ids, scratch, out, &failed));
    EXPECT_EQ(StringCRC("s1"), failed);
}

TEST_F(CellFieldBakeRegistry, PrimaryClassAtCapIsTooManyClasses)
{
    RegisterAll();
    prim.values[7] = static_cast<float>(kMaxPrimary);   // 4
    EXPECT_EQ(InputResult::TooManyClasses, GatherFromRegistry(registry, ids, scratch, out, &failed));
    EXPECT_EQ(StringCRC("prim"), failed);
}

TEST_F(CellFieldBakeRegistry, PrimaryClassBelowCapIsOk)
{
    RegisterAll();
    prim.values[7] = static_cast<float>(kMaxPrimary - 1);
    EXPECT_EQ(InputResult::Ok, GatherFromRegistry(registry, ids, scratch, out, &failed));
}

TEST_F(CellFieldBakeRegistry, SecondaryClassAtCapIsTooManyClasses)
{
    RegisterAll();
    sec.values[3] = static_cast<float>(kMaxSecondary);  // 32
    EXPECT_EQ(InputResult::TooManyClasses, GatherFromRegistry(registry, ids, scratch, out, &failed));
    EXPECT_EQ(StringCRC("sec"), failed);
}

TEST_F(CellFieldBakeRegistry, NegativeOrFractionalClassIsTooManyClasses)
{
    RegisterAll();
    prim.values[2] = -1.0f;
    EXPECT_EQ(InputResult::TooManyClasses, GatherFromRegistry(registry, ids, scratch, out, &failed));
    prim.values[2] = 1.5f;
    EXPECT_EQ(InputResult::TooManyClasses, GatherFromRegistry(registry, ids, scratch, out, &failed));
}

TEST_F(CellFieldBakeRegistry, NullScalarsWithCountIsNullArg)
{
    RegisterAll();
    ids.scalars = nullptr;
    EXPECT_EQ(InputResult::NullArg, GatherFromRegistry(registry, ids, scratch, out, &failed));
}

TEST_F(CellFieldBakeRegistry, NullFailedLayerIsAllowed)
{
    registry.Register(MakeCountingLayer("sec", &grid.desc, sec));
    EXPECT_EQ(InputResult::MissingLayer, GatherFromRegistry(registry, ids, scratch, out, nullptr));
    RegisterAll();
}

TEST_F(CellFieldBakeRegistry, FailureLeavesOutZeroed)
{
    registry.Register(MakeCountingLayer("sec", &grid.desc, sec));
    out.scalarCount = 9;
    out.primaryClass = reinterpret_cast<const uint8_t*>(&out);
    EXPECT_EQ(InputResult::MissingLayer, GatherFromRegistry(registry, ids, scratch, out, &failed));
    EXPECT_EQ(nullptr, out.grid);
    EXPECT_EQ(nullptr, out.primaryClass);
    EXPECT_EQ(nullptr, out.secondaryClass);
    EXPECT_EQ(nullptr, out.scalarLayers);
    EXPECT_EQ(0u, out.scalarCount);
}

TEST_F(CellFieldBakeRegistry, FailureIsRepeatableAndScratchReusable)
{
    RegisterAll();
    ASSERT_EQ(InputResult::Ok, GatherFromRegistry(registry, ids, scratch, out, &failed));
    ASSERT_EQ(InputResult::Ok, GatherFromRegistry(registry, ids, scratch, out, &failed));
    EXPECT_EQ(static_cast<uint8_t>(1), out.primaryClass[1]);
}

namespace
{
    struct ThreadRecorder
    {
        std::vector<float> values;
        std::vector<std::thread::id> ids;
        void Read(float* o, uint32_t n)
        {
            ids.push_back(std::this_thread::get_id());
            for (uint32_t i = 0; i < n; ++i) o[i] = values[i];
        }
        uint64_t Version() { return 1; }
    };
}

TEST_F(CellFieldBakeRegistry, AllReadsHappenOnCallingThread)
{
    ThreadRecorder rec;
    rec.values.assign(kN, 1.0f);
    const char* names[4] = { "prim", "sec", "s0", "s1" };
    for (const char* n : names)
    {
        CellLayerDesc d = MakeLayer(n, &grid.desc);
        d.read = fastdelegate::MakeDelegate(&rec, &ThreadRecorder::Read);
        d.version = fastdelegate::MakeDelegate(&rec, &ThreadRecorder::Version);
        registry.Register(d);
    }
    InputResult r = InputResult::NullArg;
    std::thread::id callerId;
    std::thread t([&] { callerId = std::this_thread::get_id(); r = GatherFromRegistry(registry, ids, scratch, out, &failed); });
    t.join();
    ASSERT_EQ(InputResult::Ok, r);
    ASSERT_EQ(4u, rec.ids.size());
    for (const auto& id : rec.ids) EXPECT_EQ(callerId, id);
    EXPECT_NE(std::this_thread::get_id(), callerId);
}

TEST_F(CellFieldBakeRegistry, GatheredInputsBakeIdenticallyToHandBuiltArrays)
{
    RegisterAll();
    ASSERT_EQ(InputResult::Ok, GatherFromRegistry(registry, ids, scratch, out, &failed));

    std::vector<uint8_t> p(kN), s(kN);
    for (uint32_t i = 0; i < kN; ++i) { p[i] = static_cast<uint8_t>(i % 3); s[i] = static_cast<uint8_t>(i % 7); }
    const float* layers[2] = { s0.values.data(), s1.values.data() };
    BakeInputs hand;
    hand.grid = &grid.desc;
    hand.primaryClass = p.data();
    hand.secondaryClass = s.data();
    hand.scalarLayers = layers;
    hand.scalarCount = 2;

    HexFlatTopOddQOwner owner(kW, kH);
    BakeParams params;
    params.texelsPerUnit = 4.0f;
    BakedFields a, b;
    ASSERT_TRUE(Bake(out, owner, params, a));
    ASSERT_TRUE(Bake(hand, owner, params, b));
    EXPECT_EQ(b.Hash(), a.Hash());
    EXPECT_GT(a.rect.w, 0u);
}
