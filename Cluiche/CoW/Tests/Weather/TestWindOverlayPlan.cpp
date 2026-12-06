// A4 Weather-Debug task 8: wind overlay sampling plan and config validation (AC 4-9).
#include <gtest/gtest.h>

#include <Shared/Weather/Debug/WindOverlayPlan.h>

#include <cstring>
#include <sstream>
#include <string>
#include <vector>

namespace
{
using CoW::Weather::ConfigError;
using CoW::Weather::ValidateWindOverlayConfig;
using CoW::Weather::WindArrow;
using CoW::Weather::WindOverlayConfig;
using CoW::Weather::WindOverlayPlan;

constexpr float kPi = 3.14159265f;

struct Field
{
    uint32_t w, h;
    std::vector<float> dir, speed, pressure;
    Field(uint32_t width, uint32_t height, float s = 0.5f, float p = 0.8f)
        : w(width), h(height), dir(width * height, 0.0f), speed(width * height, s), pressure(width * height, p) {}
    uint32_t At(uint32_t col, uint32_t row) const { return row * w + col; }
    bool Update(WindOverlayPlan& plan, uint64_t version)
    {
        return plan.Update(version, dir.data(), speed.data(), pressure.data());
    }
};

// Number of arrows whose cell lies in the block rectangle.
uint32_t CountIn(const WindOverlayPlan& plan, uint32_t w, uint32_t c0, uint32_t r0, uint32_t c1, uint32_t r1)
{
    uint32_t n = 0;
    for (uint32_t i = 0; i < plan.ArrowCount(); ++i)
    {
        const uint32_t col = plan.Plan()[i].cell % w, row = plan.Plan()[i].cell / w;
        if (col >= c0 && col < c1 && row >= r0 && row < r1) { ++n; }
    }
    return n;
}

bool Has(const WindOverlayPlan& plan, uint32_t cell)
{
    for (uint32_t i = 0; i < plan.ArrowCount(); ++i) { if (plan.Plan()[i].cell == cell) { return true; } }
    return false;
}

// Variation 0.533 (opposite directions, speeds 0.4/0.8 alternating): stride 1 in the block at (c0, r0), 4x4.
void MakeHighVariation(Field& f, uint32_t c0, uint32_t r0)
{
    for (uint32_t r = r0; r < r0 + 4; ++r)
    {
        for (uint32_t c = c0; c < c0 + 4; ++c)
        {
            const bool odd = ((r + c) & 1u) != 0;
            f.dir[f.At(c, r)] = odd ? kPi : 0.0f;
            f.speed[f.At(c, r)] = odd ? 0.4f : 0.8f;
        }
    }
}
}  // namespace

TEST(WindOverlayPlanTest, ConstantsMatchPrimitiveBudget)
{
    EXPECT_EQ(WindOverlayPlan::kPrimitivesPerArrow, 3u);
    WindOverlayConfig cfg;
    EXPECT_LE(cfg.maxArrows * WindOverlayPlan::kPrimitivesPerArrow, 8192u);
    EXPECT_LE(WindOverlayConfig::kMaxArrowsCeiling * WindOverlayPlan::kPrimitivesPerArrow, 8192u);
}

TEST(WindOverlayPlanTest, CalmUniformWindIsOneArrowPerBlock)
{
    Field f(104, 64);
    WindOverlayPlan plan(104, 64, WindOverlayConfig());
    EXPECT_TRUE(f.Update(plan, 1));
    EXPECT_EQ(plan.BlockCount(), 416u);
    EXPECT_EQ(plan.ArrowCount(), 416u);
    EXPECT_FALSE(plan.Truncated());
    // First block's base cell is (2, 2); last block's is (102, 62).
    EXPECT_EQ(plan.Plan()[0].cell, f.At(2, 2));
    EXPECT_EQ(plan.Plan()[415].cell, f.At(102, 62));
    EXPECT_FLOAT_EQ(plan.Plan()[0].speed, 0.5f);
}

TEST(WindOverlayPlanTest, StormBlockRefinesToStrideOne)
{
    Field f(8, 8);
    f.pressure[f.At(1, 1)] = 0.1f;
    WindOverlayPlan plan(8, 8, WindOverlayConfig());
    f.Update(plan, 1);
    EXPECT_EQ(CountIn(plan, 8, 0, 0, 4, 4), 16u);
    EXPECT_EQ(plan.ArrowCount(), 19u);
}

TEST(WindOverlayPlanTest, HighVariationRefinesToStrideOne)
{
    Field f(8, 8);
    MakeHighVariation(f, 0, 0);
    WindOverlayPlan plan(8, 8, WindOverlayConfig());
    f.Update(plan, 1);
    EXPECT_EQ(CountIn(plan, 8, 0, 0, 4, 4), 16u);
    EXPECT_EQ(plan.ArrowCount(), 19u);
}

TEST(WindOverlayPlanTest, MidVariationRefinesToStrideTwo)
{
    Field f(8, 8);
    // Reverse 5 of 16 equal-speed cells: R = 6/16, spread 0.625, range 0, variation 0.3125.
    const uint32_t cols[5] = {0, 1, 2, 3, 0};
    const uint32_t rows[5] = {0, 0, 0, 0, 1};
    for (int i = 0; i < 5; ++i) { f.dir[f.At(cols[i], rows[i])] = kPi; }
    WindOverlayPlan plan(8, 8, WindOverlayConfig());
    f.Update(plan, 1);
    EXPECT_EQ(CountIn(plan, 8, 0, 0, 4, 4), 4u);
    EXPECT_TRUE(Has(plan, f.At(0, 0)));
    EXPECT_TRUE(Has(plan, f.At(2, 2)));
    EXPECT_EQ(plan.ArrowCount(), 7u);
}

TEST(WindOverlayPlanTest, LowVariationStaysBaseOnly)
{
    Field f(8, 8);
    // Reverse 3 of 16: variation 0.1875 < refine_low.
    for (uint32_t c = 0; c < 3; ++c) { f.dir[f.At(c, 0)] = kPi; }
    WindOverlayPlan plan(8, 8, WindOverlayConfig());
    f.Update(plan, 1);
    EXPECT_EQ(plan.ArrowCount(), 4u);
}

TEST(WindOverlayPlanTest, CapDropsLowestScoreFirst)
{
    Field f(8, 8);
    f.pressure[f.At(1, 1)] = 0.1f;   // block 0: storm
    MakeHighVariation(f, 4, 0);      // block 1: variation, no storm
    WindOverlayConfig cfg;
    cfg.maxArrows = 20;              // 16 + 16 + 1 + 1 = 34 -> drop block 1's refinement (lower score)
    WindOverlayPlan plan(8, 8, cfg);
    f.Update(plan, 1);
    EXPECT_EQ(CountIn(plan, 8, 0, 0, 4, 4), 16u);
    EXPECT_EQ(CountIn(plan, 8, 4, 0, 8, 4), 1u);
    EXPECT_EQ(plan.ArrowCount(), 19u);
    EXPECT_TRUE(plan.Truncated());
    EXPECT_EQ(plan.DroppedRefinements(), 15u);
}

TEST(WindOverlayPlanTest, WorldWideStormStaysWithinCapKeepsBaseAndTiesDropHighIndexFirst)
{
    Field f(104, 64, 0.5f, 0.1f);
    WindOverlayPlan plan(104, 64, WindOverlayConfig());
    f.Update(plan, 1);
    EXPECT_LE(plan.ArrowCount(), 2000u);
    EXPECT_TRUE(plan.Truncated());
    for (uint32_t by = 0; by < 16; ++by)
    {
        for (uint32_t bx = 0; bx < 26; ++bx) { EXPECT_TRUE(Has(plan, f.At(bx * 4 + 2, by * 4 + 2))); }
    }
    // 6656 - 2000 = 4656 -> 311 blocks dropped (15 each); blocks 0..104 keep their refinements.
    EXPECT_EQ(plan.ArrowCount(), 1991u);
    EXPECT_EQ(CountIn(plan, 104, 0, 0, 4, 4), 16u);
    EXPECT_EQ(CountIn(plan, 104, 100, 60, 104, 64), 1u);
}

TEST(WindOverlayPlanTest, MaxArrowsBelowBaseCountKeepsAllBaseArrows)
{
    Field f(8, 8, 0.5f, 0.1f);
    WindOverlayConfig cfg;
    cfg.maxArrows = 2;
    WindOverlayPlan plan(8, 8, cfg);
    f.Update(plan, 1);
    EXPECT_EQ(plan.ArrowCount(), 4u);
    EXPECT_TRUE(plan.Truncated());
}

TEST(WindOverlayPlanTest, DeterministicAndVersionGated)
{
    Field f(32, 16);
    MakeHighVariation(f, 4, 4);
    f.pressure[f.At(20, 9)] = 0.05f;
    WindOverlayPlan a(32, 16, WindOverlayConfig()), b(32, 16, WindOverlayConfig());
    EXPECT_TRUE(f.Update(a, 7));
    EXPECT_TRUE(f.Update(b, 7));
    ASSERT_EQ(a.ArrowCount(), b.ArrowCount());
    for (uint32_t i = 0; i < a.ArrowCount(); ++i)
    {
        EXPECT_EQ(a.Plan()[i].cell, b.Plan()[i].cell);
        EXPECT_EQ(a.Plan()[i].speed, b.Plan()[i].speed);
        EXPECT_EQ(a.Plan()[i].direction, b.Plan()[i].direction);
    }
    // Same version: no recompute, even if the inputs changed underneath.
    const uint32_t before = a.ArrowCount();
    f.pressure.assign(f.pressure.size(), 0.1f);
    EXPECT_FALSE(f.Update(a, 7));
    EXPECT_EQ(a.ArrowCount(), before);
    EXPECT_TRUE(f.Update(a, 8));
    EXPECT_GT(a.ArrowCount(), before);
}

TEST(WindOverlayPlanTest, VersionZeroStillComputesFirstTime)
{
    Field f(8, 8);
    WindOverlayPlan plan(8, 8, WindOverlayConfig());
    EXPECT_TRUE(f.Update(plan, 0));
    EXPECT_FALSE(f.Update(plan, 0));
}

TEST(WindOverlayPlanTest, CalmCellsDrawNoArrow)
{
    Field f(8, 8);
    f.speed[f.At(2, 2)] = 0.019f;  // block 0's base cell is calm
    WindOverlayPlan plan(8, 8, WindOverlayConfig());
    f.Update(plan, 1);
    EXPECT_FALSE(Has(plan, f.At(2, 2)));
    EXPECT_EQ(CountIn(plan, 8, 0, 0, 4, 4), 0u);
    f.speed[f.At(2, 2)] = 0.02f;
    f.Update(plan, 2);
    EXPECT_TRUE(Has(plan, f.At(2, 2)));
}

TEST(WindOverlayPlanTest, AllCalmWorldHasNoArrows)
{
    Field f(104, 64, 0.0f);
    WindOverlayPlan plan(104, 64, WindOverlayConfig());
    f.Update(plan, 1);
    EXPECT_EQ(plan.ArrowCount(), 0u);
}

TEST(WindOverlayPlanTest, OneByOneGrid)
{
    Field f(1, 1);
    WindOverlayPlan plan(1, 1, WindOverlayConfig());
    f.Update(plan, 1);
    ASSERT_EQ(plan.ArrowCount(), 1u);
    EXPECT_EQ(plan.Plan()[0].cell, 0u);
}

TEST(WindOverlayPlanTest, GridNotDivisibleByStrideClampsBaseCell)
{
    Field f(10, 6);
    WindOverlayPlan plan(10, 6, WindOverlayConfig());
    f.Update(plan, 1);
    EXPECT_EQ(plan.BlockCount(), 6u);
    ASSERT_EQ(plan.ArrowCount(), 6u);
    EXPECT_EQ(plan.Plan()[0].cell, f.At(2, 2));
    EXPECT_EQ(plan.Plan()[2].cell, f.At(9, 2));   // edge block: column 10 clamps to 9
    EXPECT_EQ(plan.Plan()[3].cell, f.At(2, 5));   // bottom blocks: row 6 clamps to 5
    EXPECT_EQ(plan.Plan()[5].cell, f.At(9, 5));
}

TEST(WindOverlayPlanTest, AllStormSmallWorldRefinesEveryCell)
{
    Field f(10, 6, 0.5f, 0.0f);
    WindOverlayPlan plan(10, 6, WindOverlayConfig());
    f.Update(plan, 1);
    EXPECT_EQ(plan.ArrowCount(), 60u);
    EXPECT_FALSE(plan.Truncated());
}

TEST(WindOverlayPlanTest, ArrowRecordCarriesCellWind)
{
    Field f(8, 8);
    f.dir[f.At(2, 2)] = 1.25f;
    f.speed[f.At(2, 2)] = 0.7f;
    WindOverlayPlan plan(8, 8, WindOverlayConfig());
    f.Update(plan, 1);
    EXPECT_EQ(plan.Plan()[0].cell, f.At(2, 2));
    EXPECT_FLOAT_EQ(plan.Plan()[0].direction, 1.25f);
    EXPECT_FLOAT_EQ(plan.Plan()[0].speed, 0.7f);
}

// ---------------------------------------------------------------- config

namespace
{
bool Validate(const char* json, WindOverlayConfig& out, ConfigError& err)
{
    Json::Value v;
    if (json != nullptr)
    {
        Json::CharReaderBuilder b;
        std::string errs;
        std::istringstream in(json);
        EXPECT_TRUE(Json::parseFromStream(b, in, &v, &errs)) << errs;
    }
    return ValidateWindOverlayConfig(v, out, err);
}

void ExpectDefaults(const WindOverlayConfig& c)
{
    EXPECT_EQ(c.baseStride, 4u);
    EXPECT_FLOAT_EQ(c.refineLow, 0.25f);
    EXPECT_FLOAT_EQ(c.refineHigh, 0.5f);
    EXPECT_FLOAT_EQ(c.stormPressure, 0.3f);
    EXPECT_EQ(c.maxArrows, 2000u);
}
}  // namespace

TEST(WindOverlayPlanConfigTest, NullBlockIsDefaults)
{
    WindOverlayConfig c;
    ConfigError e;
    EXPECT_TRUE(Validate(nullptr, c, e));
    EXPECT_FALSE(e.IsSet());
    ExpectDefaults(c);
}

TEST(WindOverlayPlanConfigTest, ValidOverridesAreApplied)
{
    WindOverlayConfig c;
    ConfigError e;
    ASSERT_TRUE(Validate("{\"base_stride\":2,\"refine_low\":0.1,\"refine_high\":0.9,\"storm_pressure\":0.2,"
                         "\"max_arrows\":2700}", c, e));
    EXPECT_EQ(c.baseStride, 2u);
    EXPECT_FLOAT_EQ(c.refineLow, 0.1f);
    EXPECT_FLOAT_EQ(c.refineHigh, 0.9f);
    EXPECT_FLOAT_EQ(c.stormPressure, 0.2f);
    EXPECT_EQ(c.maxArrows, 2700u);
}

TEST(WindOverlayPlanConfigTest, MissingKeysKeepDefaultsAndEqualThresholdsAreValid)
{
    WindOverlayConfig c;
    ConfigError e;
    ASSERT_TRUE(Validate("{\"refine_low\":0.4,\"refine_high\":0.4}", c, e));
    EXPECT_EQ(c.baseStride, 4u);
    EXPECT_EQ(c.maxArrows, 2000u);
}

TEST(WindOverlayPlanConfigTest, InvalidKeysAreRejectedNamedAndDefaultsUsed)
{
    struct Case { const char* json; const char* key; };
    const Case cases[] = {
        {"{\"base_stride\":0}", "base_stride"},
        {"{\"base_stride\":-1}", "base_stride"},
        {"{\"base_stride\":2.5}", "base_stride"},
        {"{\"refine_low\":0.8,\"refine_high\":0.3}", "refine_low"},
        {"{\"max_arrows\":2701}", "max_arrows"},
        {"{\"max_arrows\":0}", "max_arrows"},
        {"{\"refine_high\":1.5}", "refine_high"},
        {"{\"refine_low\":-0.1}", "refine_low"},
        {"{\"storm_pressure\":2}", "storm_pressure"},
        {"{\"storm_pressure\":\"low\"}", "storm_pressure"},
        {"{\"max_arrows\":\"many\"}", "max_arrows"},
    };
    for (const Case& k : cases)
    {
        WindOverlayConfig c;
        c.baseStride = 9;  // poison: must be reset to the defaults on failure
        c.maxArrows = 5;
        ConfigError e;
        EXPECT_FALSE(Validate(k.json, c, e)) << k.json;
        EXPECT_STREQ(e.key.AsCStr(), k.key) << k.json;
        EXPECT_FALSE(e.message.IsEmpty()) << k.json;
        ExpectDefaults(c);
    }
}
