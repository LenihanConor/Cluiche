#include <World/Hydrology/SinkTable.h>
#include <gtest/gtest.h>
#include <cmath>
#include <cstring>
#include <limits>
#include <vector>

using namespace CoW::Hydrology;
using Dia::Core::StringCRC;

namespace {

// Order-sensitive (non-associative) float ops so call order changes the bits.
class OrderSensitiveProvider : public IWaterSinkProvider
{
public:
    OrderSensitiveProvider(float et, float draw) : mEt(et), mDraw(draw) {}
    void AddSinks(uint64_t, const WaterSinkBuffers& b) override
    {
        for (uint32_t i = 0; i < b.cellCount; ++i)
        {
            b.etMultiplier[i] = b.etMultiplier[i] * mEt + 0.1f;
            b.draw[i] = b.draw[i] * 1.7f + mDraw + 1e-7f * static_cast<float>(i);
        }
    }
    float mEt, mDraw;
};

class ProductSumProvider : public IWaterSinkProvider
{
public:
    ProductSumProvider(float et, float draw) : mEt(et), mDraw(draw) {}
    void AddSinks(uint64_t stepDay, const WaterSinkBuffers& b) override
    {
        ++mCalls; mLastDay = stepDay; mLastCount = b.cellCount;
        for (uint32_t i = 0; i < b.cellCount; ++i) { b.etMultiplier[i] *= mEt; b.draw[i] += mDraw; }
    }
    float mEt, mDraw; int mCalls = 0; uint64_t mLastDay = 0; uint32_t mLastCount = 0;
};

class RecordingProvider : public IWaterSinkProvider
{
public:
    RecordingProvider(std::vector<int>* log, int tag) : mLog(log), mTag(tag) {}
    void AddSinks(uint64_t, const WaterSinkBuffers&) override { mLog->push_back(mTag); }
    std::vector<int>* mLog; int mTag;
};

class BadProvider : public IWaterSinkProvider
{
public:
    explicit BadProvider(float badEt, float badDraw) : mEt(badEt), mDraw(badDraw) {}
    void AddSinks(uint64_t, const WaterSinkBuffers& b) override
    {
        b.etMultiplier[1] *= mEt;
        b.draw[2] += mDraw;
    }
    float mEt, mDraw;
};

} // namespace

TEST(HydrologySinks, NoProviderGivesNeutralNullArrays)
{
    SinkTable t;
    t.Fill(5, 10);
    const auto in = t.Inputs();
    EXPECT_EQ(in.etMultiplier, nullptr);
    EXPECT_EQ(in.draw, nullptr);
    EXPECT_EQ(in.EtMultiplierAt(3), 1.0f);
    EXPECT_EQ(in.DrawAt(3), 0.0f);
    EXPECT_FALSE(t.BadProviderOutput());
}

TEST(HydrologySinks, ProvidersCalledInAscendingIdOrderWhateverRegistrationOrder)
{
    const StringCRC a("sink.alpha"), b("sink.beta");
    const StringCRC lo = a.Value() < b.Value() ? a : b;
    const StringCRC hi = a.Value() < b.Value() ? b : a;
    std::vector<int> log1, log2;
    RecordingProvider pLo1(&log1, 0), pHi1(&log1, 1), pLo2(&log2, 0), pHi2(&log2, 1);
    SinkTable t1, t2;
    ASSERT_TRUE(t1.Register(lo, &pLo1)); ASSERT_TRUE(t1.Register(hi, &pHi1));
    ASSERT_TRUE(t2.Register(hi, &pHi2)); ASSERT_TRUE(t2.Register(lo, &pLo2));
    t1.Fill(1, 4); t2.Fill(1, 4);
    ASSERT_EQ(log1.size(), 2u);
    EXPECT_EQ(log1[0], 0); EXPECT_EQ(log1[1], 1);
    EXPECT_EQ(log1, log2);
}

TEST(HydrologySinks, ResultBitIdenticalRegardlessOfRegistrationOrder)
{
    const StringCRC a("sink.alpha"), b("sink.beta");
    OrderSensitiveProvider pa1(0.9f, 0.3f), pb1(1.3f, 0.7f), pa2(0.9f, 0.3f), pb2(1.3f, 0.7f);
    SinkTable t1, t2;
    ASSERT_TRUE(t1.Register(a, &pa1)); ASSERT_TRUE(t1.Register(b, &pb1));
    ASSERT_TRUE(t2.Register(b, &pb2)); ASSERT_TRUE(t2.Register(a, &pa2));
    t1.Fill(3, 16); t2.Fill(3, 16);
    const auto i1 = t1.Inputs(), i2 = t2.Inputs();
    ASSERT_NE(i1.etMultiplier, nullptr);
    EXPECT_EQ(0, std::memcmp(i1.etMultiplier, i2.etMultiplier, 16 * sizeof(float)));
    EXPECT_EQ(0, std::memcmp(i1.draw, i2.draw, 16 * sizeof(float)));
    EXPECT_FALSE(t1.BadProviderOutput());
}

TEST(HydrologySinks, EtIsProductAndDrawIsSum)
{
    ProductSumProvider p1(0.5f, 0.25f), p2(0.8f, 0.5f);
    SinkTable t;
    ASSERT_TRUE(t.Register(StringCRC("p1"), &p1));
    ASSERT_TRUE(t.Register(StringCRC("p2"), &p2));
    t.Fill(1, 6);
    const auto in = t.Inputs();
    for (uint32_t i = 0; i < 6; ++i)
    {
        EXPECT_FLOAT_EQ(in.etMultiplier[i], 0.4f);
        EXPECT_FLOAT_EQ(in.draw[i], 0.75f);
    }
}

TEST(HydrologySinks, ProviderToldStepDayAndCellCount)
{
    ProductSumProvider p(1.0f, 0.0f);
    SinkTable t;
    ASSERT_TRUE(t.Register(StringCRC("p"), &p));
    t.Fill(12345, 7);
    EXPECT_EQ(p.mCalls, 1);
    EXPECT_EQ(p.mLastDay, 12345u);
    EXPECT_EQ(p.mLastCount, 7u);
}

TEST(HydrologySinks, NonFiniteOrNegativeReplacedByNeutralAndFlagged)
{
    const float nan = std::numeric_limits<float>::quiet_NaN();
    const float inf = std::numeric_limits<float>::infinity();
    for (int variant = 0; variant < 3; ++variant)
    {
        BadProvider bad(variant == 0 ? nan : (variant == 1 ? inf : -2.0f),
                        variant == 0 ? inf : (variant == 1 ? nan : -1.0f));
        ProductSumProvider good(0.5f, 0.25f);
        SinkTable t;
        ASSERT_TRUE(t.Register(StringCRC("bad"), &bad));
        ASSERT_TRUE(t.Register(StringCRC("good"), &good));
        t.Fill(1, 5);
        EXPECT_TRUE(t.BadProviderOutput());
        const auto in = t.Inputs();
        for (uint32_t i = 0; i < 5; ++i)
        {
            EXPECT_TRUE(std::isfinite(in.etMultiplier[i]) && in.etMultiplier[i] >= 0.0f);
            EXPECT_TRUE(std::isfinite(in.draw[i]) && in.draw[i] >= 0.0f);
            // Offending provider contributes neutral; the good provider still applies everywhere.
            EXPECT_FLOAT_EQ(in.etMultiplier[i], 0.5f);
            EXPECT_FLOAT_EQ(in.draw[i], 0.25f);
        }
        t.ClearBadProviderOutput();
        EXPECT_FALSE(t.BadProviderOutput());
        t.Fill(2, 5);                       // second Fill: flag set again, still safe
        EXPECT_TRUE(t.BadProviderOutput());
    }
}

TEST(HydrologySinks, GoodProviderUnaffectedByBadOne)
{
    BadProvider bad(std::numeric_limits<float>::quiet_NaN(), 0.0f);
    ProductSumProvider good(0.5f, 0.0f);
    SinkTable t;
    ASSERT_TRUE(t.Register(StringCRC("bad"), &bad));
    ASSERT_TRUE(t.Register(StringCRC("good"), &good));
    t.Fill(1, 4);
    EXPECT_FALSE(t.Inputs().etMultiplier == nullptr);
    EXPECT_FLOAT_EQ(t.Inputs().etMultiplier[0], 0.5f);
    EXPECT_FLOAT_EQ(t.Inputs().etMultiplier[1], 0.5f);
    EXPECT_FALSE(good.mCalls == 0);
}

TEST(HydrologySinks, RegisterRejectsNullDuplicateAndNinth)
{
    SinkTable t;
    ProductSumProvider p(1.0f, 0.0f);
    EXPECT_FALSE(t.Register(StringCRC("x"), nullptr));
    ASSERT_TRUE(t.Register(StringCRC("x"), &p));
    EXPECT_FALSE(t.Register(StringCRC("x"), &p));
    const char* names[] = {"a1", "a2", "a3", "a4", "a5", "a6", "a7"};
    for (const char* n : names) ASSERT_TRUE(t.Register(StringCRC(n), &p));
    EXPECT_EQ(t.ProviderCount(), 8u);
    EXPECT_FALSE(t.Register(StringCRC("ninth"), &p));
    EXPECT_EQ(t.ProviderCount(), 8u);
}

TEST(HydrologySinks, UnregisterRemovesAtOnce)
{
    SinkTable t;
    ProductSumProvider p1(1.0f, 0.0f), p2(1.0f, 0.0f);
    ASSERT_TRUE(t.Register(StringCRC("one"), &p1));
    ASSERT_TRUE(t.Register(StringCRC("two"), &p2));
    EXPECT_TRUE(t.Unregister(StringCRC("one")));
    EXPECT_FALSE(t.Unregister(StringCRC("one")));
    t.Fill(1, 3);
    EXPECT_EQ(p1.mCalls, 0);
    EXPECT_EQ(p2.mCalls, 1);
    EXPECT_TRUE(t.Unregister(StringCRC("two")));
    t.Fill(2, 3);
    EXPECT_EQ(t.Inputs().etMultiplier, nullptr);
}
