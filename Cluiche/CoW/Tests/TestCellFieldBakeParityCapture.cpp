// DiaCellFieldBake AC 14 capture: regenerates the World Generation continental seed 1 Small world with the real
// generator, bakes primary class / margin / secondary class with Dia::CellFieldBake, and writes one JS data file
// (world layers + the C++ bake as base64 byte planes) under Cluiche/out/cfb-parity/. The page
// docs/research/tile_renderin_art_pipeline/lookdev/tools/cfb_parity.html runs the prototype's own buildFields on the
// same layers and shows C++ | prototype | difference. See tools/cfb_parity.sh.
// Signed off by the user 2026-12-11 (primary class side-by-side). The hash below is the golden for x64 MSVC and the current
// World Generation output; if the generator changes on purpose, regenerate the capture, re-review it, and re-pin.
#include <gtest/gtest.h>
#include <DiaMaths/Core/RandomStream.h>   // before module headers: windows.h defines min/max macros
#include <DiaCellFieldBake/CellFieldBake.h>
#include <DiaCellFieldBake/TexelOwner.h>
#include <DiaCellFieldBake/Testing/HexTestGrid.h>
#include <DraoiHexWorldTerrain/WorldGenSession.h>
#include <DraoiHexWorldTerrain/WorldLayerSource.h>
#include <DraoiHexWorldTerrain/Testing/SessionDrive.h>
#include <World/WorldGen/CoWTesting/CoWTerrainRulesTestHelpers.h>

#include <DiaCore/Json/external/json/json.h>

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

using namespace Draoi::HexWorld;
using namespace Draoi::HexWorld::Testing;
namespace Bake = Dia::CellFieldBake;

namespace
{
    namespace fs = std::filesystem;

    fs::path FindRepoRoot()
    {
        std::error_code ec;
        fs::path dir = fs::absolute(fs::path(__FILE__), ec).parent_path();
        while (!dir.empty())
        {
            if (fs::exists(dir / "Cluiche/Assets/CoW/Global/WorldGen/Presets", ec)) { return dir; }
            if (dir == dir.parent_path()) { break; }
            dir = dir.parent_path();
        }
        return {};
    }

    std::string Base64(const uint8_t* d, size_t n)
    {
        static const char* kA = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
        std::string s;
        s.reserve((n + 2) / 3 * 4);
        for (size_t i = 0; i < n; i += 3)
        {
            const uint32_t v = (static_cast<uint32_t>(d[i]) << 16) | (i + 1 < n ? static_cast<uint32_t>(d[i + 1]) << 8 : 0) | (i + 2 < n ? d[i + 2] : 0);
            s += kA[(v >> 18) & 63]; s += kA[(v >> 12) & 63];
            s += (i + 1 < n) ? kA[(v >> 6) & 63] : '='; s += (i + 2 < n) ? kA[v & 63] : '=';
        }
        return s;
    }

    void WriteArray(std::ofstream& f, const char* name, const std::vector<float>& v)
    {
        f << "\"" << name << "\":[";
        char buf[32];
        for (size_t i = 0; i < v.size(); ++i)
        {
            std::snprintf(buf, sizeof(buf), i ? ",%.9g" : "%.9g", static_cast<double>(v[i]));
            f << buf;
        }
        f << "]";
    }
}

TEST(CellFieldBakeParityCapture, ContinentalSeed1SmallWritesCaptureData)
{
    const fs::path root = FindRepoRoot();
    ASSERT_FALSE(root.empty());

    TestSession s;
    Dia::Maths::RandomStream rng{ 1 };
    s.SetPresetDirectories((root / "Cluiche/Assets/CoW/Global/WorldGen/Presets").string(), "");
    Json::Value sz(Json::objectValue); sz["size"] = "Small";
    ASSERT_TRUE(s.SetSize(sz)["success"].asBool());
    Json::Value p(Json::objectValue); p["id"] = "continental";
    ASSERT_TRUE(s.PresetLoad(p)["success"].asBool());
    Json::Value a(Json::objectValue); a["seed"] = static_cast<Json::UInt64>(1);
    ASSERT_TRUE(s.Regenerate(a)["success"].asBool());
    TickUntilIdle(s, rng);
    ASSERT_EQ(s.State(), WorldGenState::Complete);

    const GridDimensions d = s.Dimensions();
    const uint32_t w = static_cast<uint32_t>(d.width), h = static_cast<uint32_t>(d.height), count = w * h;
    ASSERT_EQ(w, 66u);
    ASSERT_EQ(h, 42u);

    // Prototype layer name -> WorldLayerSource id (the names convert_golden.py uses).
    struct Map { const char* proto; const char* id; };
    const Map maps[] = {
        { "elevation", "worldgen.elevation" }, { "oceanDepth", "worldgen.ocean_depth" }, { "biome", "worldgen.biome_index" },
        { "terrain", "worldgen.terrain_type" }, { "river", "worldgen.river_mask" }, { "flowDir", "worldgen.flow_direction" },
        { "flowAcc", "worldgen.flow_accumulation" }, { "lake", "worldgen.lake_mask" }, { "temperature", "worldgen.temperature" } };
    std::vector<std::vector<float>> layers(sizeof(maps) / sizeof(maps[0]), std::vector<float>(count, 0.0f));
    for (size_t m = 0; m < layers.size(); ++m)
    {
        bool found = false;
        for (uint32_t i = 0; i < WorldLayerSource::Count(); ++i)
        {
            const WorldLayerDesc& desc = WorldLayerSource::At(i);
            if (std::string(desc.id) == maps[m].id) { desc.read(s, layers[m].data(), count); found = true; break; }
        }
        ASSERT_TRUE(found) << maps[m].id;
    }
    const std::vector<float>& biome = layers[2];
    const std::vector<float>& lake = layers[7];

    // Primary class exactly as the prototype derives it: Ocean biome = 1, Lake biome or lake mask = 2, else land 0.
    std::vector<uint8_t> prim(count), sec(count);
    for (uint32_t c = 0; c < count; ++c)
    {
        const int b = static_cast<int>(biome[c]);
        prim[c] = b == 0 ? 1 : ((b == 1 || lake[c] > 0.0f) ? 2 : 0);
        sec[c] = static_cast<uint8_t>(b);
    }

    Bake::Testing::HexTestGrid grid(w, h);
    Bake::HexFlatTopOddQOwner owner(w, h);
    Bake::BakeInputs in;
    in.grid = &grid.desc;
    in.primaryClass = prim.data();
    in.secondaryClass = sec.data();
    Bake::BakeParams params;   // defaults: T=14, sigma2 0.7, warp 0.5, seed 0
    Bake::BakedFields out;
    ASSERT_TRUE(Bake::Bake(in, owner, params, out));
    const size_t texels = static_cast<size_t>(out.rect.w) * out.rect.h;
    ASSERT_GT(texels, 0u);

    const fs::path dir = root / "Cluiche/out/cfb-parity";
    std::error_code ec;
    fs::create_directories(dir, ec);
    std::ofstream f(dir / "continental_small_seed1.js", std::ios::binary);
    ASSERT_TRUE(f.good());
    f << "window.WORLDS = window.WORLDS || {};\nwindow.WORLDS[\"continental_seed1\"] = {\"name\":\"continental_seed1\",\"width\":" << w
      << ",\"height\":" << h << ",\"topology\":\"hex_flat_odd_q\",\"layers\":{";
    for (size_t m = 0; m < layers.size(); ++m) { if (m) f << ","; WriteArray(f, maps[m].proto, layers[m]); }
    f << "}};\nwindow.CPP_BAKE = {\"TW\":" << out.rect.w << ",\"TH\":" << out.rect.h << ",\"T\":" << params.texelsPerUnit
      << ",\"hash\":\"" << std::hex << out.Hash() << std::dec << "\""
      << ",\"primary\":\"" << Base64(out.primary, texels) << "\",\"margin\":\"" << Base64(out.margin, texels)
      << "\",\"secondary\":\"" << Base64(out.secondary, texels) << "\"};\n";
    f.close();
    ASSERT_TRUE(fs::exists(dir / "continental_small_seed1.js"));

    // Golden: signed off 2026-12-11. Valid for x64 MSVC and the current generator output only.
    EXPECT_EQ(out.Hash(), 0x8d09b8cc03bf17a6ull);
    std::printf("CFB_PARITY texels=%ux%u Hash=0x%016llx\n", out.rect.w, out.rect.h, static_cast<unsigned long long>(out.Hash()));
}
