// S-1 Terrain Generator: stage scheduling, dirty propagation, layer registry and stage 0.
// Spec: docs/specs/applications/cow/systems/worldgeneration/terrain-generator.md
#pragma fp_contract(off)

#include <DraoiHexWorldTerrain/TerrainGenerator.h>

#include <DraoiHexWorld/BiomeRegistry.h>

#include <DiaObservation/Log/DiaLog.h>
#include <DiaGeometry2D/Grid/HexTopology.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <span>

namespace Draoi {
namespace HexWorld {

namespace {

#define TERRAIN_LAYER_ROW(name, type, stage) { name, type, stage },
#define TERRAIN_LAYER_COUNT(name, type, stage) + 1

// Trailing sentinel row keeps the array non-empty while the table has no rows.
const LayerInfo kLayerInfos[] =
{
    TERRAIN_LAYERS_TABLE(TERRAIN_LAYER_ROW)
    { nullptr, LayerType::Float, TerrainStage::SeedFields }
};
constexpr int kLayerCount = 0 TERRAIN_LAYERS_TABLE(TERRAIN_LAYER_COUNT);

constexpr float kPi    = 3.14159265358979f;
constexpr float kTwoPi = 6.28318530717959f;

constexpr int   kContinentTries = 32;     // fixed rejection-sampling draw budget per candidate
constexpr float kMinSeparation  = 0.45f;
constexpr float kEdgeMargin     = 0.2f;
constexpr float kCentreRadius   = 0.12f;

float Dist(float ax, float ay, float bx, float by)
{
    const float dx = ax - bx;
    const float dy = ay - by;
    return std::sqrt(dx * dx + dy * dy);
}

bool ParamChanged(ShapeParam p, const WorldShapeParams& a, const WorldShapeParams& b)
{
    switch (p)
    {
    case ShapeParam::LandFraction:       return a.landFraction != b.landFraction;
    case ShapeParam::Continents:         return a.continents != b.continents;
    case ShapeParam::Islands:            return a.islands != b.islands;
    case ShapeParam::ContinentIslands:   return a.continentIslands != b.continentIslands;
    case ShapeParam::Peninsulas:         return a.peninsulas != b.peninsulas;
    case ShapeParam::Coastline:          return a.coastline != b.coastline;
    case ShapeParam::Mountainousness:    return a.mountainousness != b.mountainousness;
    case ShapeParam::SpineToRing:        return a.spineToRing != b.spineToRing;
    case ShapeParam::Orientation:        return a.orientationDeg != b.orientationDeg;
    case ShapeParam::Passes:             return a.passes != b.passes;
    case ShapeParam::Barrier:            return a.barrier != b.barrier;
    case ShapeParam::BarrierForm:        return a.barrierForm != b.barrierForm;
    case ShapeParam::Ruggedness:         return a.ruggedness != b.ruggedness;
    case ShapeParam::Rivers:             return a.rivers != b.rivers;
    case ShapeParam::ValleyDepth:        return a.valleyDepth != b.valleyDepth;
    case ShapeParam::Lakes:              return a.lakes != b.lakes;
    case ShapeParam::LatitudeNorth:      return a.latitudeNorthDeg != b.latitudeNorthDeg;
    case ShapeParam::LatitudeSouth:      return a.latitudeSouthDeg != b.latitudeSouthDeg;
    case ShapeParam::TemperatureOffset:  return a.temperatureOffset != b.temperatureOffset;
    case ShapeParam::MoistureOffset:     return a.moistureOffset != b.moistureOffset;
    case ShapeParam::Count:              break;
    }
    return false;
}

} // namespace

// ---------------------------------------------------------------------------
// TerrainLayers
// ---------------------------------------------------------------------------
TerrainLayers::TerrainLayers()
    : mFloat(static_cast<size_t>(kLayerCount))
    , mUInt(static_cast<size_t>(kLayerCount))
{
}

int TerrainLayers::GetLayerCount() { return kLayerCount; }

const LayerInfo& TerrainLayers::GetLayerInfo(int index)
{
    if (index < 0 || index >= kLayerCount)
    {
        return kLayerInfos[kLayerCount];   // sentinel row (name == nullptr)
    }
    return kLayerInfos[index];
}

int TerrainLayers::FindLayer(const char* name) const
{
    if (name == nullptr)
    {
        return -1;
    }
    for (int i = 0; i < kLayerCount; ++i)
    {
        if (std::strcmp(kLayerInfos[i].name, name) == 0)
        {
            return i;
        }
    }
    return -1;
}

const float* TerrainLayers::GetFloat(int index) const
{
    if (index < 0 || index >= kLayerCount || kLayerInfos[index].type != LayerType::Float || mFloat[index].empty())
    {
        return nullptr;
    }
    return mFloat[index].data();
}

const uint32_t* TerrainLayers::GetUInt(int index) const
{
    if (index < 0 || index >= kLayerCount || kLayerInfos[index].type != LayerType::UInt || mUInt[index].empty())
    {
        return nullptr;
    }
    return mUInt[index].data();
}

void TerrainLayers::Resize(int cellCount)
{
    const size_t n = cellCount > 0 ? static_cast<size_t>(cellCount) : 0u;
    for (int i = 0; i < kLayerCount; ++i)
    {
        if (kLayerInfos[i].type == LayerType::Float)
        {
            mFloat[i].assign(n, 0.0f);
        }
        else
        {
            mUInt[i].assign(n, 0u);
        }
    }
}

float* TerrainLayers::FloatLayer(int index)
{
    return (index >= 0 && index < kLayerCount) ? mFloat[index].data() : nullptr;
}

uint32_t* TerrainLayers::UIntLayer(int index)
{
    return (index >= 0 && index < kLayerCount) ? mUInt[index].data() : nullptr;
}

// ---------------------------------------------------------------------------
// Seed fold
// ---------------------------------------------------------------------------
uint32_t FoldSeed(uint64_t seed)
{
    uint64_t z = seed + 0x9E3779B97F4A7C15ull;
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    z = z ^ (z >> 31);
    return static_cast<uint32_t>(z >> 32) ^ static_cast<uint32_t>(z & 0xFFFFFFFFull);
}

// ---------------------------------------------------------------------------
// TerrainGenerator
// ---------------------------------------------------------------------------
TerrainGenerator::TerrainGenerator(const TerrainRules& rules, const Draoi::HexWorld::BiomeRegistry* biomes)
    : mRules(rules)
    , mBiomes(biomes)
{
    for (int s = 0; s < static_cast<int>(TerrainStage::Count); ++s)
    {
        mTimings[s].stage = static_cast<TerrainStage>(s);
    }
}

void TerrainGenerator::Invalidate()
{
    mHasCache = false;
}

void TerrainGenerator::ImportLayers(const WorldStructure& world)
{
    mHasCache = false;
    mDims = world.dimensions;
    mEffective = Effective{};
    mEffective.mainLandmass = world.mainLandmass;
    const int n = world.CellCount();
    mLayers.Resize(n);
    if (n == 0)
    {
        return;
    }

    auto floatLayer = [&](const char* name) { return mLayers.FloatLayer(mLayers.FindLayer(name)); };
    auto uintLayer  = [&](const char* name) { return mLayers.UIntLayer(mLayers.FindLayer(name)); };
    float*    elevation = floatLayer("elevation");
    float*    latitude  = floatLayer("latitude");
    float*    ridge     = floatLayer("ridgeMask");
    float*    barrier   = floatLayer("barrierMask");
    uint32_t* water     = uintLayer("waterSource");
    uint32_t* type      = uintLayer("terrainType");
    uint32_t* zone      = uintLayer("stratum");
    uint32_t* landmass  = uintLayer("landmass");
    uint32_t* flags     = uintLayer("terrainFlags");
    uint32_t* flow      = uintLayer("flowDirection");
    uint32_t* biome     = uintLayer("biomeIndex");
    uint32_t* river     = uintLayer("riverMask");
    uint32_t* pass      = uintLayer("passMask");
    uint32_t* volcanic  = uintLayer("volcanic");

    const Cell* cells = world.Cells();
    for (int i = 0; i < n; ++i)
    {
        const Cell& c = cells[i];
        elevation[i] = c.elevation;
        latitude[i]  = c.latitude;
        ridge[i]     = (c.terrainFlags & TerrainFlag::Ridge) != 0 ? 1.0f : 0.0f;
        barrier[i]   = (c.terrainFlags & TerrainFlag::Barrier) != 0 ? 1.0f : 0.0f;
        water[i]     = static_cast<uint32_t>(c.waterSource);
        type[i]      = static_cast<uint32_t>(c.terrain);
        zone[i]      = static_cast<uint32_t>(c.stratum);
        landmass[i]  = c.landmass;
        flags[i]     = c.terrainFlags;
        flow[i]      = c.downstream < 6 ? c.downstream : 6u;   // 6 = no direction in the layer
        biome[i]     = static_cast<uint32_t>(c.biome);
        river[i]     = c.waterSource == WaterSource::River ? 1u : 0u;
        pass[i]      = (c.terrainFlags & TerrainFlag::Pass) != 0 ? 1u : 0u;
        volcanic[i]  = (c.terrainFlags & TerrainFlag::Volcanic) != 0 ? 1u : 0u;
    }
}

void TerrainGenerator::Update(uint64_t seed, const WorldShapeParams& shape, GridDimensions dims,
                              Dia::Maths::RandomStream& wldStream)
{
    constexpr uint32_t kAllImplemented = (1u << kImplementedStageCount) - 1u;

    const bool dimsChanged = !mHasCache || dims.width != mDims.width || dims.height != mDims.height;

    uint32_t dirty = 0;
    if (mStrataDirty && mHasCache)
    {
        dirty |= 1u << static_cast<int>(TerrainStage::Strata);   // the stratum table changed (live tweak)
    }
    mStrataDirty = false;
    if (!mHasCache || seed != mSeed || dimsChanged)
    {
        dirty = kAllImplemented;
    }
    else
    {
        for (int p = 0; p < static_cast<int>(ShapeParam::Count); ++p)
        {
            const ShapeParam param = static_cast<ShapeParam>(p);
            if (ParamChanged(param, shape, mShape))
            {
                const int first = static_cast<int>(FirstStageAffected(param));
                if (first < kImplementedStageCount)
                {
                    dirty |= 1u << first;
                }
            }
        }
    }

    // Downstream propagation: reads only reference upstream stages, so one ordered pass suffices.
    for (int s = 1; s < kImplementedStageCount; ++s)
    {
        if ((kStageReads[s] & dirty) != 0)
        {
            dirty |= 1u << s;
        }
    }

    if (dimsChanged)
    {
        mLayers.Resize((dims.width > 0 && dims.height > 0) ? dims.width * dims.height : 0);
    }

    mSeed = seed;
    mShape = shape;
    mDims = dims;
    mHasCache = true;

    float total = 0.0f;
    for (int s = 0; s < static_cast<int>(TerrainStage::Count); ++s)
    {
        StageTiming& t = mTimings[s];
        t.ranLastUpdate = false;
        t.milliseconds = 0.0f;
        if (s < kImplementedStageCount && (dirty & (1u << s)) != 0)
        {
            const auto start = std::chrono::steady_clock::now();
            RunStage(static_cast<TerrainStage>(s), wldStream);
            const auto end = std::chrono::steady_clock::now();
            t.milliseconds = std::chrono::duration<float, std::milli>(end - start).count();
            t.ranLastUpdate = true;
            total += t.milliseconds;
        }
    }
    mLastTotalMs = total;
}

void TerrainGenerator::RunStage(TerrainStage stage, Dia::Maths::RandomStream& wldStream)
{
    switch (stage)
    {
    case TerrainStage::SeedFields:  RunSeedFields(wldStream); break;
    case TerrainStage::Landmass:
    {
        Stage1Layers out;
        out.landPotential   = mLayers.FloatLayer(mLayers.FindLayer("landPotential"));
        out.islandPotential = mLayers.FloatLayer(mLayers.FindLayer("islandPotential"));
        out.landmass        = mLayers.UIntLayer(mLayers.FindLayer("landmass"));
        out.coastDistance   = mLayers.UIntLayer(mLayers.FindLayer("coastDistance"));
        out.volcanic        = mLayers.UIntLayer(mLayers.FindLayer("volcanic"));
        ComputeStage1(mRules, mShape, mDims, mSeedFields, out, mStage1, mEffective);
        break;
    }
    case TerrainStage::Mountains:
    {
        const size_t n = (mDims.width > 0 && mDims.height > 0) ? static_cast<size_t>(mDims.width) * mDims.height : 0u;
        const uint32_t* landmass = mLayers.GetUInt(mLayers.FindLayer("landmass"));
        std::vector<uint8_t> mainMask(n, 0);
        for (size_t i = 0; i < n && landmass != nullptr; ++i)
        {
            mainMask[i] = (mEffective.mainLandmass > 0 && landmass[i] == static_cast<uint32_t>(mEffective.mainLandmass)) ? 1 : 0;
        }
        ComputeStage2(mRules, mShape, mDims, mSeedFields, mainMask,
                      mLayers.FloatLayer(mLayers.FindLayer("ridgeMask")),
                      mLayers.UIntLayer(mLayers.FindLayer("passMask")), mStage2, mEffective);
        break;
    }
    case TerrainStage::Barrier:
    {
        Stage3Layers out;
        out.barrierMask = mLayers.FloatLayer(mLayers.FindLayer("barrierMask"));
        out.volcanic    = mLayers.UIntLayer(mLayers.FindLayer("volcanic"));
        ComputeStage3(mRules, mShape, mDims, mSeedFields, mLayers.GetUInt(mLayers.FindLayer("landmass")),
                      mLayers.GetUInt(mLayers.FindLayer("coastDistance")), mEffective.mainLandmass, out, mStage3);
        break;
    }
    case TerrainStage::Elevation:
    {
        Stage4Layers out;
        out.elevationRaw = mLayers.FloatLayer(mLayers.FindLayer("elevationRaw"));
        out.oceanDepth   = mLayers.FloatLayer(mLayers.FindLayer("oceanDepth"));
        ComputeStage4(mRules, mShape, mDims, mSeedFields, mLayers.GetUInt(mLayers.FindLayer("landmass")),
                      mLayers.GetUInt(mLayers.FindLayer("coastDistance")),
                      mLayers.GetFloat(mLayers.FindLayer("ridgeMask")),
                      mLayers.GetFloat(mLayers.FindLayer("barrierMask")),
                      mLayers.GetUInt(mLayers.FindLayer("volcanic")), out);
        break;
    }
    case TerrainStage::Drainage:
    {
        // Ocean is read from elevationRaw (ocean is exactly 0, land >= kCoastElev > 0), so stage 5
        // reads only stage 4 as kStageReads declares.
        const size_t n = (mDims.width > 0 && mDims.height > 0) ? static_cast<size_t>(mDims.width) * mDims.height : 0u;
        const float* elevation = mLayers.GetFloat(mLayers.FindLayer("elevationRaw"));
        std::vector<uint8_t> ocean(n, 0);
        for (size_t i = 0; i < n && elevation != nullptr; ++i)
        {
            ocean[i] = elevation[i] <= 0.0f ? 1 : 0;
        }
        Stage5Layers out;
        out.filledElevation  = mLayers.FloatLayer(mLayers.FindLayer("filledElevation"));
        out.basinDepth       = mLayers.FloatLayer(mLayers.FindLayer("basinDepth"));
        out.basinRank        = mLayers.UIntLayer(mLayers.FindLayer("basinRank"));
        out.flowDirection    = mLayers.UIntLayer(mLayers.FindLayer("flowDirection"));
        out.flowAccumulation = mLayers.FloatLayer(mLayers.FindLayer("flowAccumulation"));
        ComputeStage5(mRules, mDims, elevation, ocean.data(), out, mStage5);
        mEffective.eligibleBasins = mStage5.eligibleBasins;
        break;
    }
    case TerrainStage::Rivers:
    {
        const size_t n = (mDims.width > 0 && mDims.height > 0) ? static_cast<size_t>(mDims.width) * mDims.height : 0u;
        const float* elevation = mLayers.GetFloat(mLayers.FindLayer("elevationRaw"));
        std::vector<uint8_t> ocean(n, 0);
        for (size_t i = 0; i < n && elevation != nullptr; ++i)
        {
            ocean[i] = elevation[i] <= 0.0f ? 1 : 0;
        }
        ComputeStage6(mRules, mDims, mShape.rivers, mLayers.GetFloat(mLayers.FindLayer("filledElevation")),
                      mLayers.GetUInt(mLayers.FindLayer("flowDirection")),
                      mLayers.GetFloat(mLayers.FindLayer("flowAccumulation")), ocean.data(),
                      mLayers.UIntLayer(mLayers.FindLayer("riverMask")), mStage6);
        break;
    }
    case TerrainStage::Lakes:
    {
        const size_t n = (mDims.width > 0 && mDims.height > 0) ? static_cast<size_t>(mDims.width) * mDims.height : 0u;
        const float* elevation = mLayers.GetFloat(mLayers.FindLayer("elevationRaw"));
        std::vector<uint8_t> ocean(n, 0);
        for (size_t i = 0; i < n && elevation != nullptr; ++i)
        {
            ocean[i] = elevation[i] <= 0.0f ? 1 : 0;
        }
        mEffective.lakes = ComputeStage7(mDims, mShape.lakes, mStage5, mLayers.GetUInt(mLayers.FindLayer("flowDirection")),
                                         ocean.data(), mLayers.UIntLayer(mLayers.FindLayer("lakeMask")), mStage7);
        break;
    }
    case TerrainStage::Strata:
    {
        RunStrataStage();
        break;
    }
    case TerrainStage::Valleys:
    {
        std::vector<float> surfaces;
        surfaces.reserve(mStage7.lakes.size());
        for (const Lake& lake : mStage7.lakes)
        {
            surfaces.push_back(lake.surfaceHeight);
        }
        Stage9Layers out;
        out.valleyCarve = mLayers.FloatLayer(mLayers.FindLayer("valleyCarve"));
        out.elevation   = mLayers.FloatLayer(mLayers.FindLayer("elevation"));
        ComputeStage9(mRules, mDims, mShape.valleyDepth, mStage6.threshold,
                      mLayers.GetFloat(mLayers.FindLayer("elevationRaw")),
                      mLayers.GetUInt(mLayers.FindLayer("flowDirection")),
                      mLayers.GetFloat(mLayers.FindLayer("flowAccumulation")),
                      mLayers.GetUInt(mLayers.FindLayer("riverMask")),
                      mLayers.GetUInt(mLayers.FindLayer("lakeMask")), surfaces.data(),
                      static_cast<int>(surfaces.size()), out, mStage9);
        break;
    }
    case TerrainStage::Classify:
    {
        Stage10Layers out;
        out.slope        = mLayers.FloatLayer(mLayers.FindLayer("slope"));
        out.terrainType  = mLayers.UIntLayer(mLayers.FindLayer("terrainType"));
        out.waterSource  = mLayers.UIntLayer(mLayers.FindLayer("waterSource"));
        out.terrainFlags = mLayers.UIntLayer(mLayers.FindLayer("terrainFlags"));
        ComputeStage10(mRules, mDims, mLayers.GetUInt(mLayers.FindLayer("landmass")),
                       mLayers.GetUInt(mLayers.FindLayer("coastDistance")),
                       mLayers.GetUInt(mLayers.FindLayer("volcanic")),
                       mLayers.GetFloat(mLayers.FindLayer("ridgeMask")),
                       mLayers.GetUInt(mLayers.FindLayer("passMask")),
                       mStage3.band.empty() ? nullptr : mStage3.band.data(),
                       mLayers.GetUInt(mLayers.FindLayer("riverMask")),
                       mLayers.GetUInt(mLayers.FindLayer("lakeMask")),
                       mLayers.GetFloat(mLayers.FindLayer("elevation")), out);
        break;
    }
    case TerrainStage::Latitude:
        ComputeStage11(mDims, mShape.latitudeNorthDeg, mShape.latitudeSouthDeg,
                       mLayers.FloatLayer(mLayers.FindLayer("latitude")));
        break;
    case TerrainStage::Temperature:
        ComputeStage12(mRules, mDims, mShape.temperatureOffset, mLayers.GetFloat(mLayers.FindLayer("elevation")),
                       mLayers.GetFloat(mLayers.FindLayer("latitude")),
                       mLayers.FloatLayer(mLayers.FindLayer("temperature")));
        break;
    case TerrainStage::Moisture:
    {
        Stage13Layers out;
        out.waterDistance = mLayers.UIntLayer(mLayers.FindLayer("waterDistance"));
        out.airMoisture   = mLayers.FloatLayer(mLayers.FindLayer("airMoisture"));
        out.rainOut       = mLayers.FloatLayer(mLayers.FindLayer("rainOut"));
        out.moisture      = mLayers.FloatLayer(mLayers.FindLayer("moisture"));
        ComputeStage13(mRules, mDims, mShape.moistureOffset, mLayers.GetFloat(mLayers.FindLayer("elevation")),
                       mLayers.GetFloat(mLayers.FindLayer("latitude")),
                       mLayers.GetUInt(mLayers.FindLayer("waterSource")), out);
        break;
    }
    case TerrainStage::Biomes:
    {
        Stage14Inputs in;
        in.dims         = mDims;
        in.temperature  = mLayers.GetFloat(mLayers.FindLayer("temperature"));
        in.moisture     = mLayers.GetFloat(mLayers.FindLayer("moisture"));
        in.elevation    = mLayers.GetFloat(mLayers.FindLayer("elevation"));
        in.terrainType  = mLayers.GetUInt(mLayers.FindLayer("terrainType"));
        in.stratum    = mLayers.GetUInt(mLayers.FindLayer("stratum"));
        in.terrainFlags = mLayers.GetUInt(mLayers.FindLayer("terrainFlags"));
        in.barrierMask  = mLayers.GetFloat(mLayers.FindLayer("barrierMask"));
        in.waterSource  = mLayers.GetUInt(mLayers.FindLayer("waterSource"));
        in.barrierForm  = mShape.barrierForm;
        in.barrier      = mShape.barrier;
        in.biomes       = mBiomes;
        Stage14Layers out;
        out.biomeScore   = mLayers.FloatLayer(mLayers.FindLayer("biomeScore"));
        out.biomePin     = mLayers.UIntLayer(mLayers.FindLayer("biomePin"));
        out.biomeIndex   = mLayers.UIntLayer(mLayers.FindLayer("biomeIndex"));
        out.fixupChanges = mLayers.UIntLayer(mLayers.FindLayer("fixupChanges"));
        ComputeStage14(mRules, in, out, mStage14);
        mEffective.unresolvedPairs = mStage14.unresolvedPairs;
        break;
    }
    default:                        break;
    }
}

// Stage 0. Draws use RandomUnit/RandomInt only and every loop draws its full budget regardless
// of acceptance, so the draw count depends on neither sliders nor grid dimensions.
//   Peninsula angles: a base angle plus 4 weights; gap_j = 60deg + 120deg * w_j / sum(w), so the
//   4 gaps sum to 360deg and every gap (hence every pair) is >= 60deg by construction.
//   Continents 1/2: kContinentTries (x,y) pairs are always drawn; the first satisfying the
//   separation and edge constraints is used, else the try with the largest margin (exhausted).
void TerrainGenerator::RunSeedFields(Dia::Maths::RandomStream& rng)
{
    SeedFields f{};
    f.foldedSeed = FoldSeed(mSeed);
    rng.Restore(f.foldedSeed, 0);

    // Map space: centres divided by the maximum centre Y, so the map is 1 tall and A wide.
    const int w = std::max(mDims.width, 1);
    const int h = std::max(mDims.height, 1);
    const Dia::Geometry2D::CellCoord corner{ w - 1, h - 1 };
    const Dia::Geometry2D::CellCoord maxYCell{ w > 1 ? 1 : 0, h - 1 };
    float maxY = Dia::Geometry2D::HexTopology::CellCenter(maxYCell, 1.0f).y;
    if (maxY < 1e-6f)
    {
        maxY = 1.0f;
    }
    f.mapWidth = Dia::Geometry2D::HexTopology::CellCenter(corner, 1.0f).x / maxY;
    if (f.mapWidth < 1e-6f)
    {
        f.mapWidth = 1.0f;
    }
    const float A = f.mapWidth;

    // 1. Noise seeds.
    for (int i = 0; i < static_cast<int>(NoiseChannel::Count); ++i)
    {
        f.noiseSeeds[i] = static_cast<uint32_t>(rng.RandomInt());
    }

    // 2. Continent candidates.
    {
        ContinentCandidate& c0 = f.continents[0];
        const float r = kCentreRadius * std::sqrt(rng.RandomUnit());
        const float a = rng.RandomUnit() * kTwoPi;
        c0.x = A * 0.5f + r * std::cos(a);
        c0.y = 0.5f + r * std::sin(a);
        c0.axisRatio = 0.65f + 0.35f * rng.RandomUnit();
        c0.angle = rng.RandomUnit() * kTwoPi;

        for (int k = 1; k < kContinentCandidates; ++k)
        {
            ContinentCandidate& c = f.continents[k];
            float bestX = 0.0f, bestY = 0.0f, bestMargin = -1e30f;
            float accX = 0.0f, accY = 0.0f;
            bool accepted = false;
            for (int t = 0; t < kContinentTries; ++t)
            {
                const float x = rng.RandomUnit() * A;
                const float y = rng.RandomUnit();
                // Margin = smallest slack over all constraints (>= 0 means accepted).
                float margin = std::min(std::min(x, A - x), std::min(y, 1.0f - y)) - kEdgeMargin;
                for (int j = 0; j < k; ++j)
                {
                    margin = std::min(margin, Dist(x, y, f.continents[j].x, f.continents[j].y) - kMinSeparation);
                }
                if (margin >= 0.0f && !accepted)
                {
                    accepted = true;
                    accX = x;
                    accY = y;
                }
                if (margin > bestMargin)
                {
                    bestMargin = margin;
                    bestX = x;
                    bestY = y;
                }
            }
            c.x = accepted ? accX : bestX;
            c.y = accepted ? accY : bestY;
            c.exhausted = !accepted;
            c.axisRatio = 0.65f + 0.35f * rng.RandomUnit();
            c.angle = rng.RandomUnit() * kTwoPi;
        }
    }

    // 3. Peninsula candidates.
    {
        const float base = rng.RandomUnit() * kTwoPi;
        float wgt[kPeninsulaCandidates];
        float sum = 0.0f;
        for (int j = 0; j < kPeninsulaCandidates; ++j)
        {
            wgt[j] = rng.RandomUnit();
            sum += wgt[j];
        }
        const float sixty = kPi / 3.0f;
        float angle = base;
        for (int j = 0; j < kPeninsulaCandidates; ++j)
        {
            f.peninsulaAngles[j] = std::fmod(angle, kTwoPi);
            const float share = sum > 0.0f ? wgt[j] / sum : 1.0f / kPeninsulaCandidates;
            angle += sixty + 2.0f * sixty * share;
        }
    }

    // 4. Island candidates (blob offsets and radii in cells).
    for (int i = 0; i < kIslandCandidates; ++i)
    {
        IslandCandidate& isl = f.islands[i];
        isl.x = rng.RandomUnit() * A;
        isl.y = rng.RandomUnit();
        isl.blobCount = 1 + std::min(3, static_cast<int>(rng.RandomUnit() * 4.0f));
        for (int b = 0; b < kMaxIslandBlobs; ++b)
        {
            const float r = 2.5f * std::sqrt(rng.RandomUnit());
            const float a = rng.RandomUnit() * kTwoPi;
            isl.blobDx[b] = r * std::cos(a);
            isl.blobDy[b] = r * std::sin(a);
            isl.blobRadius[b] = 1.5f + 2.0f * rng.RandomUnit();
        }
    }

    // 5. Spine lateral offset.
    f.spineOffset = -0.15f + 0.30f * rng.RandomUnit();

    // 6. Pass candidates.
    for (int i = 0; i < kPassCandidates; ++i)
    {
        f.passT[i] = 0.12f + 0.76f * rng.RandomUnit();
    }

    f.drawCount = rng.GetDrawCount();
    mSeedFields = f;
}

void TerrainGenerator::RunStrataStage()
{
    const size_t n = (mDims.width > 0 && mDims.height > 0) ? static_cast<size_t>(mDims.width) * mDims.height : 0u;
    float*    zoneCostBase = mLayers.FloatLayer(mLayers.FindLayer("zoneCostBase"));
    float*    zoneCost     = mLayers.FloatLayer(mLayers.FindLayer("zoneCost"));
    uint32_t* stratum      = mLayers.UIntLayer(mLayers.FindLayer("stratum"));
    const uint32_t* landmass       = mLayers.GetUInt(mLayers.FindLayer("landmass"));
    const uint32_t* coastDistance  = mLayers.GetUInt(mLayers.FindLayer("coastDistance"));
    const float*    ridgeMask      = mLayers.GetFloat(mLayers.FindLayer("ridgeMask"));
    const float*    barrierMask    = mLayers.GetFloat(mLayers.FindLayer("barrierMask"));
    const uint32_t* riverMask      = mLayers.GetUInt(mLayers.FindLayer("riverMask"));

    mStage8 = Stage8Debug{};
    mStrataError.clear();
    mExtraStrata.clear();
    ComputeStrataCosts(mRules, mDims, mShape.barrier, landmass, coastDistance, ridgeMask, barrierMask, riverMask, zoneCostBase, zoneCost);
    std::fill(stratum, stratum + n, static_cast<uint32_t>(kNoStratum));
    const Draoi::HexWorld::StratumSetSpec* set = mBiomes != nullptr ? mBiomes->Strata().Depth() : nullptr;
    if (set == nullptr || n == 0 || landmass == nullptr || coastDistance == nullptr)
    {
        return;
    }

    // The partial world the seam hands to assigners (see StrataAssigner.h).
    WorldStructure partial;
    partial.Resize(mDims);
    partial.mainLandmass = static_cast<uint8_t>(std::clamp(mEffective.mainLandmass, 0, 255));
    const float* elevationRaw = mLayers.GetFloat(mLayers.FindLayer("elevationRaw"));
    const uint32_t* lakeMask  = mLayers.GetUInt(mLayers.FindLayer("lakeMask"));
    Cell* cells = partial.Cells();
    for (size_t i = 0; i < n; ++i)
    {
        cells[i].landmass = static_cast<uint8_t>(std::min<uint32_t>(landmass[i], 255u));
        cells[i].elevation = elevationRaw != nullptr ? elevationRaw[i] : 0.0f;
        cells[i].waterSource = (riverMask != nullptr && riverMask[i] != 0u) ? WaterSource::River
                             : (lakeMask != nullptr && lakeMask[i] != 0u)   ? WaterSource::Lake : WaterSource::None;
        cells[i].terrainFlags = static_cast<uint8_t>((ridgeMask != nullptr && ridgeMask[i] >= mRules.kRidgeCellMin ? TerrainFlag::Ridge : 0) |
                                                     (barrierMask != nullptr && barrierMask[i] >= 0.5f ? TerrainFlag::Barrier : 0));
    }

    StrataAssignContext ctx{ partial, mRules };
    ctx.dims = mDims;
    ctx.barrier = mShape.barrier;
    ctx.mainLandmass = mEffective.mainLandmass;
    ctx.landmass = landmass;
    ctx.coastDistance = coastDistance;
    ctx.ridgeMask = ridgeMask;
    ctx.barrierMask = barrierMask;
    ctx.riverMask = riverMask;
    ctx.zoneCostBase = zoneCostBase;
    ctx.zoneCost = zoneCost;
    ctx.debug = &mStage8;
    std::string metricError;
    ctx.registry = mAssigners;
    ctx.error = &metricError;

    CoastCostBandsAssigner builtin;
    const char* type = set->assignerType;
    IStrataAssigner* assigner = mAssigners != nullptr ? mAssigners->Find(type) : (std::strcmp(type, Draoi::HexWorld::kBuiltinAssignerType) == 0 ? &builtin : nullptr);
    std::vector<StratumIndex> out(n, kNoStratum);
    bool ok = false;
    if (assigner == nullptr)
    {
        mStrataError = std::string("strata assigner '") + type + "' is not registered; using " + Draoi::HexWorld::kBuiltinAssignerType;
        DIA_LOG_ERROR("HexWorld", "%s", mStrataError.c_str());
    }
    else
    {
        StrataAssignError err;
        ok = RunStrataAssigner(type, *assigner, ctx, *set, std::span<StratumIndex>(out.data(), out.size()), err);
        if (!ok)
        {
            mStrataError = err.reason + "; using " + Draoi::HexWorld::kBuiltinAssignerType;
        }
    }
    if (!ok)
    {
        // Loud fallback: the error is recorded above; the world still gets a valid banding.
        // The fallback bands on coast_cost whatever the set asked for: the failed metric may be the reason we are here.
        mStage8 = Stage8Debug{};
        Draoi::HexWorld::StratumSetSpec fallback = *set;
        std::strcpy(fallback.metric, Draoi::HexWorld::kMetricCoastCost);
        metricError.clear();
        builtin.Assign(ctx, fallback, std::span<StratumIndex>(out.data(), out.size()));
    }
    for (size_t i = 0; i < n; ++i)
    {
        stratum[i] = static_cast<uint32_t>(out[i]);
    }

    // Extra sets (every set but depth), after depth so depth is untouched by them. An extra set has no fallback: a
    // missing assigner or a contract violation leaves its layer all 0 and is reported in the strata error.
    ctx.debug = nullptr;   // the stage-8 debug belongs to the depth set
    const Draoi::HexWorld::StratumTable& table = mBiomes->Strata();
    for (uint32_t si = 0; si < table.SetCount(); ++si)
    {
        const Draoi::HexWorld::StratumSetSpec& extra = table.Set(si);
        if (&extra == set)
        {
            continue;
        }
        ExtraStratumLayer layer;
        std::memcpy(layer.setId, extra.id, std::strlen(extra.id));   // ids are at most 31 chars; setId is zero-initialised
        layer.cells.assign(n, 0u);

        const char* extraType = extra.assignerType;
        IStrataAssigner* extraAssigner = mAssigners != nullptr ? mAssigners->Find(extraType) : (std::strcmp(extraType, Draoi::HexWorld::kBuiltinAssignerType) == 0 ? &builtin : nullptr);
        std::string problem;
        if (extraAssigner == nullptr)
        {
            problem = std::string("stratum set '") + extra.id + "': assigner '" + extraType + "' is not registered";
        }
        else
        {
            std::vector<StratumIndex> extraOut(n, kNoStratum);
            StrataAssignError err;
            if (RunStrataAssigner(extraType, *extraAssigner, ctx, extra, std::span<StratumIndex>(extraOut.data(), extraOut.size()), err))
            {
                for (size_t i = 0; i < n; ++i)
                {
                    layer.cells[i] = static_cast<uint8_t>(extraOut[i]);
                }
            }
            else
            {
                problem = std::string("stratum set '") + extra.id + "': " + err.reason;
            }
        }
        if (!problem.empty())
        {
            DIA_LOG_ERROR("HexWorld", "%s; the set's layer is left empty", problem.c_str());
            mStrataError += (mStrataError.empty() ? "" : "; ") + problem;
        }
        mExtraStrata.push_back(std::move(layer));
    }
}

void TerrainGenerator::WriteTerrain(WorldStructure& world) const
{
    if (!mHasCache)
    {
        return;   // never updated (or invalidated): leave the world untouched
    }

    world.Resize(mDims);
    world.mainLandmass = static_cast<uint8_t>(std::clamp(mEffective.mainLandmass, 0, 255));
    world.provenance = WorldProvenance{};   // value-init: zeroes padding and presetId
    world.provenance.seed = mSeed;
    world.provenance.shape = mShape;
    world.provenance.generatorVersion = kTerrainGeneratorVersion;
    world.provenance.rulesVersion = mRules.rulesVersion;

    world.extraStrata = mExtraStrata;

    world.basins.clear();
    world.basins.reserve(mStage5.basins.size());
    for (const Basin& b : mStage5.basins)
    {
        world.basins.push_back(WorldBasin{ b.cells, b.spillHeight, b.spillCell });
    }
    world.basinsFromLakesOnly = false;

    const int n = world.CellCount();
    if (n == 0)
    {
        return;
    }

    const float*    elevation = mLayers.GetFloat(mLayers.FindLayer("elevation"));
    const float*    latitude  = mLayers.GetFloat(mLayers.FindLayer("latitude"));
    const uint32_t* water     = mLayers.GetUInt(mLayers.FindLayer("waterSource"));
    const uint32_t* type      = mLayers.GetUInt(mLayers.FindLayer("terrainType"));
    const uint32_t* zone      = mLayers.GetUInt(mLayers.FindLayer("stratum"));
    const uint32_t* landmass  = mLayers.GetUInt(mLayers.FindLayer("landmass"));
    const uint32_t* flags     = mLayers.GetUInt(mLayers.FindLayer("terrainFlags"));
    const uint32_t* flow      = mLayers.GetUInt(mLayers.FindLayer("flowDirection"));
    const uint32_t* biome     = mLayers.GetUInt(mLayers.FindLayer("biomeIndex"));

    // Biome rows the generator may emit; anything else (and an unclassified layer) is written as the registry's ocean row.
    const Draoi::HexWorld::BiomeRegistry* biomes = mBiomes;
    const uint32_t              oceanRow = (biomes != nullptr && biomes->Count() > 0) ? static_cast<uint32_t>(biomes->Role(Draoi::HexWorld::BiomeRole::Ocean)) : 0u;
    const float* bed = mLayers.GetFloat(mLayers.FindLayer("elevationRaw"));
    world.bedElevation.resize(static_cast<size_t>(n));
    Cell* cells = world.Cells();
    for (int i = 0; i < n; ++i)
    {
        Cell c;
        std::memset(&c, 0, sizeof(Cell));   // deterministic padding bytes (AC1 compares Cell arrays bytewise)
        c.elevation    = elevation[i];
        c.latitude     = latitude[i];
        c.waterSource  = static_cast<WaterSource>(water[i]);
        c.terrain      = static_cast<TerrainType>(type[i]);
        c.stratum    = static_cast<StratumIndex>(zone[i]);
        const bool emitted = biomes != nullptr && biome[i] < biomes->Count() && biomes->IsGenerated(static_cast<Draoi::HexWorld::BiomeIndex>(biome[i]));
        c.biome        = static_cast<Draoi::HexWorld::BiomeIndex>(emitted ? biome[i] : oceanRow);
        c.landmass     = static_cast<uint8_t>(std::min<uint32_t>(landmass[i], 255u));   // ids saturate at 255
        c.terrainFlags = static_cast<uint8_t>(flags[i]);
        c.downstream   = (c.waterSource == WaterSource::River && flow[i] < 6u) ? static_cast<uint8_t>(flow[i]) : kNoDirection;
        std::memcpy(&cells[i], &c, sizeof(Cell));
        // Bed: the raw ground under a lake; everywhere else the surface (Hydrology contract: bed == elevation off-lake).
        world.bedElevation[static_cast<size_t>(i)] = (c.waterSource == WaterSource::Lake) ? bed[i] : c.elevation;
    }
}

} // namespace HexWorld
} // namespace Draoi
