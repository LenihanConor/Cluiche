// Hydrology save, task 4: every saved hydrology field resolves a range from the draoi.hydro_state sidecar.
// The shipped sidecar (Global/Hydrology/hydro_state.schema.json) is the range source; the field list is the Draoi one.
#include <gtest/gtest.h>

#include <cfloat>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <limits>
#include <random>
#include <sstream>
#include <string>
#include <vector>

#include <DiaDeferredStep/Testing/LogCapture.h>
#include <DiaParallelExecutor/SerialExecutor.h>
#include <DiaValueSchema/ValueSchemaLoader.h>
#include <DiaValueSchema/ValueSchemaRegistry.h>
#include <DiaValueSchema/ValueSchemaService.h>
#include <DraoiHexWorld/Testing/BiomeTestRegistry.h>
#include <DraoiHexWorldHydrology/HydrologySimulation.h>
#include <DraoiHexWorldHydrology/HydrologyTypes.h>
#include <DraoiHexWorldHydrology/Testing/HydrologyTestGrids.h>
#include <DraoiHexWorldHydrology/Testing/HydrologyTestParams.h>
#include <Shared/CoWCalendar.h>
#include <Shared/WorldSimNames.h>
#include <World/Hydrology/HydrologySaveFields.h>
#include <World/WorldStep/WorldSimSaveCodec.h>

namespace
{
using CoW::WorldStep::FieldDecl;
using Draoi::HexWorld::SavedField;
using Draoi::HexWorld::SaveError;
namespace HY = Draoi::HexWorld::Hydrology;

const char* kStateSidecarPath = "Cluiche/Assets/CoW/Global/Hydrology/hydro_state.schema.json";
constexpr uint32_t kFieldCount = HY::kSavedCellFieldCount + HY::kSavedBasinFieldCount;

std::string ReadShippedSidecar()
{
    std::error_code ec;
    std::filesystem::path dir = std::filesystem::absolute(std::filesystem::path(__FILE__), ec).parent_path();
    while (!dir.empty())
    {
        const std::filesystem::path candidate = dir / kStateSidecarPath;
        if (std::filesystem::is_regular_file(candidate, ec))
        {
            std::ifstream in(candidate, std::ios::binary);
            std::stringstream ss;
            ss << in.rdbuf();
            return ss.str();
        }
        const std::filesystem::path parent = dir.parent_path();
        if (parent == dir) break;
        dir = parent;
    }
    ADD_FAILURE() << "sidecar not found: " << kStateSidecarPath;
    return std::string();
}

bool Publish(Dia::ValueSchema::ValueSchemaRegistry& reg, const std::string& text)
{
    Dia::ValueSchema::LoadResult r = Dia::ValueSchema::ValueSchemaLoader::LoadFromText(text.c_str(), "fixture.json");
    if (!r.mOk) { return false; }
    for (unsigned i = 0; i < r.mEntries.Size(); ++i)
    {
        if (reg.Register(r.mEntries[i]) != Dia::ValueSchema::RegisterResult::Ok) { return false; }
    }
    reg.Publish();
    return true;
}

// A dia.value_schema document for the hydro state format with one float field per name, all with [mn, mx].
std::string StateSchemaText(const std::vector<std::string>& names, double mn, double mx)
{
    Json::Value doc(Json::objectValue);
    doc["format"] = "dia.value_schema";
    doc["version"] = 1;
    doc["for"] = CoW::World::StateFormat(CoW::World::kHydro).c_str();
    doc["entries"] = Json::Value(Json::arrayValue);
    for (const std::string& n : names)
    {
        Json::Value e(Json::objectValue);
        e["key"] = n;
        e["kind"] = "field";
        e["label"] = "Label";
        e["description"] = "Desc";
        e["type"] = "float";
        e["min"] = mn;
        e["max"] = mx;
        doc["entries"].append(e);
    }
    Json::FastWriter w;
    return w.write(doc);
}

// The production decl table (built from the Draoi lists, so a field added there is covered here).
std::vector<FieldDecl> Decls()
{
    const FieldDecl* d = CoW::Hydrology::HydrologySaveFieldDecls();
    return std::vector<FieldDecl>(d, d + CoW::Hydrology::kHydrologySaveFieldCount);
}

std::vector<std::string> Names()
{
    std::vector<std::string> n;
    for (const FieldDecl& d : Decls()) { n.push_back(d.name); }
    return n;
}

template <class TSchema>
bool Resolve(const TSchema& schema, std::vector<SavedField>& out, SaveError& err)
{
    const std::vector<FieldDecl> decls = Decls();
    out.assign(decls.size(), SavedField());
    return CoW::WorldStep::ResolveSavedFields(schema, CoW::World::kHydro, decls.data(),
                                              static_cast<uint32_t>(decls.size()), out.data(), err);
}
} // namespace

TEST(HydrologySaveFields, ShippedSidecarResolvesARangeForEverySavedField)
{
    Dia::ValueSchema::ValueSchemaRegistry reg;
    ASSERT_TRUE(Publish(reg, ReadShippedSidecar()));
    std::vector<SavedField> fields;
    SaveError err;
    ASSERT_TRUE(Resolve(reg, fields, err)) << err.field.AsCStr() << ": " << err.reason.AsCStr();
    ASSERT_EQ(kFieldCount, fields.size());
    const std::vector<FieldDecl> decls = Decls();
    for (uint32_t i = 0; i < kFieldCount; ++i)
    {
        SCOPED_TRACE(decls[i].name);
        EXPECT_STREQ(decls[i].name, fields[i].name);
        EXPECT_LT(fields[i].min, fields[i].max);
        EXPECT_GE(fields[i].min, 0.0);
    }
}

TEST(HydrologySaveFields, ShippedSidecarResolvesThroughTheServiceToo)
{
    Dia::ValueSchema::ValueSchemaRegistry reg;
    ASSERT_TRUE(Publish(reg, ReadShippedSidecar()));
    Dia::ValueSchema::ValueSchemaService svc(reg);
    std::vector<SavedField> direct, viaService;
    SaveError err;
    ASSERT_TRUE(Resolve(reg, direct, err));
    ASSERT_TRUE(Resolve(svc, viaService, err)) << err.field.AsCStr();
    for (uint32_t i = 0; i < kFieldCount; ++i)
    {
        EXPECT_EQ(direct[i].min, viaService[i].min);
        EXPECT_EQ(direct[i].max, viaService[i].max);
    }
}

TEST(HydrologySaveFields, ShippedRangesAreGuardsOfTheRightShape)
{
    Dia::ValueSchema::ValueSchemaRegistry reg;
    ASSERT_TRUE(Publish(reg, ReadShippedSidecar()));
    std::vector<SavedField> fields;
    SaveError err;
    ASSERT_TRUE(Resolve(reg, fields, err));
    const std::vector<FieldDecl> decls = Decls();
    for (uint32_t i = 0; i < kFieldCount; ++i)
    {
        SCOPED_TRACE(decls[i].name);
        EXPECT_EQ(0.0, fields[i].min);
        const std::string n = decls[i].name;
        if (decls[i].kind == Draoi::HexWorld::SavedKind::U16) { EXPECT_EQ(65535.0, fields[i].max); }
        else if (decls[i].kind == Draoi::HexWorld::SavedKind::U8 || n == "ice_fraction") { EXPECT_EQ(1.0, fields[i].max); }
        else { EXPECT_GT(fields[i].max, 100.0); }   // generous float guard, not a capacity clamp
    }
}

TEST(HydrologySaveFields, ShippedSidecarIsTheHydroStateFormatWithOneEntryPerSavedField)
{
    Json::Value doc;
    Json::Reader reader;
    ASSERT_TRUE(reader.parse(ReadShippedSidecar(), doc));
    EXPECT_EQ("draoi.hydro_state", doc["for"].asString());
    EXPECT_EQ(std::string(CoW::World::StateFormat(CoW::World::kHydro).c_str()), doc["for"].asString());
    EXPECT_EQ(kFieldCount, doc["entries"].size());
}

TEST(HydrologySaveFields, AFieldWithNoSidecarEntryFailsNamingTheField)
{
    const std::vector<std::string> all = Names();
    for (size_t skip = 0; skip < all.size(); ++skip)
    {
        SCOPED_TRACE(all[skip]);
        std::vector<std::string> names;
        for (size_t i = 0; i < all.size(); ++i) { if (i != skip) { names.push_back(all[i]); } }
        Dia::ValueSchema::ValueSchemaRegistry reg;
        ASSERT_TRUE(Publish(reg, StateSchemaText(names, 0.0, 1.0)));
        std::vector<SavedField> fields;
        SaveError err;
        EXPECT_FALSE(Resolve(reg, fields, err));
        EXPECT_STREQ(all[skip].c_str(), err.field.AsCStr());
    }
}

TEST(HydrologySaveFields, AnEntryWithoutMinAndMaxFailsNamingTheField)
{
    const std::vector<std::string> all = Names();
    Json::Value doc;
    Json::Reader reader;
    ASSERT_TRUE(reader.parse(StateSchemaText(all, 0.0, 1.0), doc));
    doc["entries"][0u].removeMember("max");
    Json::FastWriter w;
    Dia::ValueSchema::ValueSchemaRegistry reg;
    ASSERT_TRUE(Publish(reg, w.write(doc)));
    std::vector<SavedField> fields;
    SaveError err;
    EXPECT_FALSE(Resolve(reg, fields, err));
    EXPECT_STREQ(all[0].c_str(), err.field.AsCStr());
}

TEST(HydrologySaveFields, SidecarMaxDrivesTheResolvedRange)
{
    const std::vector<std::string> names = Names();
    Dia::ValueSchema::ValueSchemaRegistry narrowReg, wideReg;
    ASSERT_TRUE(Publish(narrowReg, StateSchemaText(names, 0.0, 1.0)));
    ASSERT_TRUE(Publish(wideReg, StateSchemaText(names, 0.0, 3.0)));
    std::vector<SavedField> narrow, wide;
    SaveError err;
    ASSERT_TRUE(Resolve(narrowReg, narrow, err));
    ASSERT_TRUE(Resolve(wideReg, wide, err));
    for (uint32_t i = 0; i < kFieldCount; ++i)
    {
        EXPECT_EQ(1.0, narrow[i].max) << names[i];
        EXPECT_EQ(3.0, wide[i].max) << names[i];
    }
}

// ---- Hydrology save, task 5: the decl table and the record codec ----
namespace
{
namespace T = Draoi::HexWorld::Testing;
using Draoi::HexWorld::BiomeIndex;
using Draoi::HexWorld::BiomeRegistry;
using Draoi::HexWorld::SavedKind;
using Draoi::HexWorld::SavedScope;
using HY::BasinState;
using HY::HydrologyFields;
using HY::HydrologySimulation;
using Biomes = Dia::Core::Containers::DynamicArray<BiomeIndex>;
typedef Dia::DeferredStep::Testing::LogCapture LogCapture;

uint32_t Bits(float f) { uint32_t u; std::memcpy(&u, &f, sizeof(u)); return u; }

std::string Text(const Json::Value& root) { return Draoi::HexWorld::Serialize(root); }

Json::Value ThroughText(const Json::Value& root)
{
    Json::Value parsed;
    Json::Reader reader;
    EXPECT_TRUE(reader.parse(Text(root), parsed));
    return parsed;
}

// Name-keyed access to a saved array, independent of the production index table (so the table is pinned by name).
template <class F>
bool VisitArray(HydrologyFields& f, BasinState& b, const std::string& n, F&& fn)
{
    if (n == "surface_water") { fn(f.surfaceWater); return true; }
    if (n == "soil_moisture") { fn(f.soilMoisture); return true; }
    if (n == "ground_water") { fn(f.groundWater); return true; }
    if (n == "river_store") { fn(f.riverStore); return true; }
    if (n == "river_flow") { fn(f.riverFlow); return true; }
    if (n == "mean_flow") { fn(f.meanFlow); return true; }
    if (n == "ice") { fn(f.ice); return true; }
    if (n == "glacier") { fn(f.glacier); return true; }
    if (n == "inundated_weeks") { fn(f.inundatedWeeks); return true; }
    if (n == "exposed_weeks") { fn(f.exposedWeeks); return true; }
    if (n == "snow_years") { fn(f.snowYears); return true; }
    if (n == "low_flow_weeks") { fn(f.lowFlowWeeks); return true; }
    if (n == "glacier_weeks") { fn(f.glacierWeeks); return true; }
    if (n == "glacier_free_weeks") { fn(f.glacierFreeWeeks); return true; }
    if (n == "glacier_eligible") { fn(f.glacierEligible); return true; }
    if (n == "flooded") { fn(f.flooded); return true; }
    if (n == "volume") { fn(b.volume); return true; }
    if (n == "ice_fraction") { fn(b.iceFraction); return true; }
    return false;
}

void SetValue(HydrologyFields& f, BasinState& b, const std::string& name, uint32_t i, double v)
{
    ASSERT_TRUE(VisitArray(f, b, name, [&](auto& a) { ASSERT_LT(i, a.Size()); a[i] = static_cast<typename std::remove_reference<decltype(a[0])>::type>(v); })) << name;
}

double GetValue(HydrologyFields& f, BasinState& b, const std::string& name, uint32_t i)
{
    double out = -1.0;
    EXPECT_TRUE(VisitArray(f, b, name, [&](auto& a) { out = static_cast<double>(a[i]); })) << name;
    return out;
}

// True when every saved array (cell and basin) of a equals b's, bit for bit.
bool SameSaved(HydrologyFields& a, BasinState& ab, HydrologyFields& b, BasinState& bb)
{
    bool same = true;
    for (const FieldDecl& d : Decls())
    {
        VisitArray(a, ab, d.name, [&](auto& x) {
            VisitArray(b, bb, d.name, [&](auto& y) {
                if (x.Size() != y.Size()) { same = false; return; }
                if (x.Size() != 0 && std::memcmp(&x[0], &y[0], x.Size() * sizeof(x[0])) != 0) { same = false; }
            });
        });
    }
    return same;
}

struct Rig
{
    HydrologySimulation sim;
    Dia::Core::Containers::String256 err;
    Dia::ParallelExecutor::SerialExecutor ex;
    HY::HydrologyParameters params;
    std::vector<float> water, temp;
    HY::WaterInput in;
    uint32_t n = 0;

    explicit Rig(const BiomeRegistry& reg, bool init = true) : params(HY::MakeTestParameters(T::ShippedBiomeRegistry()))
    {
        const HY::HydrologyTerrain t = HY::MakeTwoLakesDryBasinRiver();
        n = static_cast<uint32_t>(t.width) * t.height;
        if (init) { EXPECT_TRUE(sim.Initialise(t, params, reg, err)) << err.AsCStr(); }
        water.assign(n, 0.7f);
        temp.assign(n, 0.6f);
        in.waterToGround = water.data();
        in.temperature = temp.data();
    }
    void StepWeek(uint32_t w) { in.week = static_cast<uint8_t>(w % 52); sim.Step(params, in, ex); }

    Biomes CopyBiomes() const
    {
        Biomes b;
        const Biomes& src = sim.Terrain().biome;
        b.Reserve(src.Size() + 8);
        for (uint32_t i = 0; i < src.Size(); ++i) { b.Add(src[i]); }
        return b;
    }

    // Overwrites the committed state with the given arrays/biomes at `week`.
    void Restore(uint64_t week, const HydrologyFields& f, const BasinState& b, const Biomes& biomes)
    {
        ASSERT_TRUE(sim.RestoreCommitted(week, f, b, biomes));
    }
};

class HydrologySaveRecordTest : public ::testing::Test
{
protected:
    void SetUp() override
    {
        ASSERT_TRUE(Publish(layers, ReadShippedSidecar()));
        SaveError err;
        ASSERT_TRUE(CoW::Hydrology::ResolveHydrologySaveFields(layers, fields, err)) << err.field.AsCStr();
        spec = CoW::Hydrology::HydrologySaveRecordSpec(fields);
        // A second spec whose every range is the whole finite float span (the kind clamps u8/u16 to their own).
        ASSERT_TRUE(Publish(wideLayers, StateSchemaText(Names(), -static_cast<double>(FLT_MAX), static_cast<double>(FLT_MAX))));
        ASSERT_TRUE(CoW::Hydrology::ResolveHydrologySaveFields(wideLayers, wideFields, err)) << err.field.AsCStr();
        wideSpec = CoW::Hydrology::HydrologySaveRecordSpec(wideFields);
    }

    Json::Value Encode(const HydrologySimulation& sim, const BiomeRegistry& reg, uint64_t params = 0xABCDEF0123456789ull,
                       uint64_t world = 0x1122334455667788ull)
    {
        Json::Value out(Json::objectValue);
        EXPECT_TRUE(CoW::Hydrology::EncodeRecord(sim, params, world, reg, out));
        return ThroughText(out);
    }

    bool Decode(const Json::Value& root, const BiomeRegistry& reg, CoW::Hydrology::HydrologyRecord& rec, SaveError& err,
                bool wide = false)
    {
        return CoW::Hydrology::DecodeRecord(root, wide ? wideSpec : spec, reg, rec, err);
    }

    Dia::ValueSchema::ValueSchemaRegistry layers, wideLayers;
    SavedField fields[CoW::Hydrology::kHydrologySaveFieldCount];
    SavedField wideFields[CoW::Hydrology::kHydrologySaveFieldCount];
    CoW::WorldStep::RecordSpec spec, wideSpec;
};

float FloatAtOrBelow(double v)
{
    float f = static_cast<float>(v);
    if (static_cast<double>(f) > v) { f = std::nextafterf(f, -FLT_MAX); }
    return f;
}
} // namespace

// AC 29 (list half): the decls are the Draoi lists, in order, cells first.
TEST(HydrologySaveFields, DeclsAreTheDraoiCellAndBasinListsInOrder)
{
    ASSERT_EQ(HY::kSavedCellFieldCount + HY::kSavedBasinFieldCount, CoW::Hydrology::kHydrologySaveFieldCount);
    const FieldDecl* d = CoW::Hydrology::HydrologySaveFieldDecls();
    for (uint32_t i = 0; i < HY::kSavedCellFieldCount; ++i)
    {
        SCOPED_TRACE(HY::kSavedCellFields[i].name);
        EXPECT_STREQ(HY::kSavedCellFields[i].name, d[i].name);
        EXPECT_EQ(HY::kSavedCellFields[i].kind, d[i].kind);
        EXPECT_EQ(HY::kSavedCellFields[i].scope, d[i].scope);
    }
    for (uint32_t i = 0; i < HY::kSavedBasinFieldCount; ++i)
    {
        const FieldDecl& b = d[HY::kSavedCellFieldCount + i];
        SCOPED_TRACE(HY::kSavedBasinFields[i].name);
        EXPECT_STREQ(HY::kSavedBasinFields[i].name, b.name);
        EXPECT_EQ(HY::kSavedBasinFields[i].kind, b.kind);
        EXPECT_EQ(SavedScope::PerBasin, b.scope);
    }
}

TEST_F(HydrologySaveRecordTest, SpecCarriesEveryFieldAndBiome)
{
    EXPECT_EQ(fields, spec.fields);
    EXPECT_EQ(CoW::Hydrology::kHydrologySaveFieldCount, spec.fieldCount);
    EXPECT_TRUE(spec.hasBiome);
    EXPECT_GE(spec.caps.maxBasins, 1u);
}

// Each array is written under its own key and read back into its own member (name-keyed, not index-keyed).
TEST_F(HydrologySaveRecordTest, EveryArrayLandsUnderItsOwnKeyAndReadsBackIntoItsOwnMember)
{
    const BiomeRegistry& reg = T::ShippedBiomeRegistry();
    for (const FieldDecl& d : Decls())
    {
        SCOPED_TRACE(d.name);
        Rig rig(reg);
        HydrologyFields f = rig.sim.Fields();
        BasinState b = rig.sim.Basins();
        ASSERT_GT(b.volume.Size(), 0u);
        for (const FieldDecl& o : Decls()) { for (uint32_t c = 0; c < (o.scope == SavedScope::PerBasin ? b.volume.Size() : f.CellCount()); ++c) { SetValue(f, b, o.name, c, 0.0); } }
        SetValue(f, b, d.name, 0, 1.0);
        rig.Restore(3, f, b, rig.CopyBiomes());
        const Json::Value parsed = Encode(rig.sim, reg);
        for (const FieldDecl& o : Decls())
        {
            EXPECT_EQ(std::string(o.name) == d.name ? 1.0 : 0.0, parsed[o.name][0u].asDouble()) << o.name;
        }
        EXPECT_EQ(b.volume.Size(), parsed["volume"].size());
        EXPECT_EQ(b.volume.Size(), parsed["ice_fraction"].size());
        EXPECT_EQ(f.CellCount(), parsed["ice"].size());

        CoW::Hydrology::HydrologyRecord rec;
        SaveError err;
        ASSERT_TRUE(Decode(parsed, reg, rec, err)) << err.field.AsCStr() << ": " << err.reason.AsCStr();
        for (const FieldDecl& o : Decls())
        {
            EXPECT_EQ(std::string(o.name) == d.name ? 1.0 : 0.0, GetValue(rec.fields, rec.basins, o.name, 0)) << o.name;
        }
    }
}

TEST_F(HydrologySaveRecordTest, WholeRecordFromAStepSimRoundTripsBitIdenticalThroughRealJsonText)
{
    const BiomeRegistry& reg = T::ShippedBiomeRegistry();
    Rig a(reg), b(reg);
    for (uint32_t w = 0; w < 6; ++w) { a.StepWeek(w); }
    a.sim.SetCommittedWeek(6);
    const Json::Value parsed = Encode(a.sim, reg);

    CoW::Hydrology::HydrologyRecord rec;
    SaveError err;
    ASSERT_TRUE(Decode(parsed, reg, rec, err)) << err.field.AsCStr() << ": " << err.reason.AsCStr();
    EXPECT_TRUE(rec.ready);
    EXPECT_EQ(6u, rec.week);
    EXPECT_EQ(0xABCDEF0123456789ull, rec.paramsHash);
    EXPECT_EQ(0x1122334455667788ull, rec.worldHash);
    EXPECT_EQ(a.sim.Terrain().width, rec.width);
    EXPECT_EQ(a.sim.Terrain().height, rec.height);
    EXPECT_EQ(a.sim.Basins().volume.Size(), parsed["basin_count"].asUInt());
    HydrologyFields f = a.sim.Fields();
    BasinState bs = a.sim.Basins();
    EXPECT_TRUE(SameSaved(f, bs, rec.fields, rec.basins));
    ASSERT_EQ(a.n, rec.biomes.Size());
    for (uint32_t i = 0; i < a.n; ++i) { EXPECT_EQ(a.sim.Terrain().biome[i], rec.biomes[i]) << "cell " << i; }

    // Decoded record -> sim: the restored sim's saved arrays equal the original's.
    ASSERT_TRUE(b.sim.RestoreCommitted(rec.week, rec.fields, rec.basins, rec.biomes));
    HydrologyFields bf = b.sim.Fields();
    BasinState bbs = b.sim.Basins();
    EXPECT_TRUE(SameSaved(f, bs, bf, bbs));
    EXPECT_EQ(6u, b.sim.CommittedWeek());
}

// AC 30: random finite floats, zero, denormals, each sidecar bound, uint arrays at their limits, both basin arrays.
TEST_F(HydrologySaveRecordTest, EveryArrayRoundTripsBitIdenticalAtTheShippedBoundsAndOnRandomValues)
{
    const BiomeRegistry& reg = T::ShippedBiomeRegistry();
    std::mt19937 rng(0xA5C0FFEEu);
    for (uint32_t i = 0; i < CoW::Hydrology::kHydrologySaveFieldCount; ++i)
    {
        const std::string name = fields[i].name;
        SCOPED_TRACE(name);
        const SavedKind kind = CoW::Hydrology::HydrologySaveFieldDecls()[i].kind;
        const double mn = fields[i].min;
        const double mx = (kind == SavedKind::F32) ? std::min(fields[i].max, static_cast<double>(FLT_MAX)) : fields[i].max;
        for (int round = 0; round < 4; ++round)
        {
            Rig rig(reg);
            HydrologyFields f = rig.sim.Fields();
            BasinState b = rig.sim.Basins();
            const uint32_t n = (CoW::Hydrology::HydrologySaveFieldDecls()[i].scope == SavedScope::PerBasin) ? b.volume.Size() : f.CellCount();
            std::vector<double> vals;
            if (round == 0)
            {
                vals = { mn, mx, 0.0, 1.0e-45, 1.17549421e-38, 1.17549435e-38 };
                if (kind == SavedKind::F32) { vals[1] = FloatAtOrBelow(mx); }
            }
            std::uniform_real_distribution<double> dist(mn, kind == SavedKind::F32 ? std::min(mx, 1.0e6) : mx);
            while (vals.size() < n)
            {
                double v = dist(rng);
                if (kind != SavedKind::F32) { v = std::floor(v); }
                else { v = static_cast<double>(static_cast<float>(v)); if (v > mx) { v = FloatAtOrBelow(mx); } if (v < mn) { v = mn; } }
                vals.push_back(v);
            }
            for (uint32_t c = 0; c < n; ++c) { SetValue(f, b, name, c, vals[c % vals.size()]); }
            rig.Restore(2, f, b, rig.CopyBiomes());
            const Json::Value parsed = Encode(rig.sim, reg);
            CoW::Hydrology::HydrologyRecord rec;
            SaveError err;
            ASSERT_TRUE(Decode(parsed, reg, rec, err)) << err.field.AsCStr() << ": " << err.reason.AsCStr();
            HydrologyFields sf = rig.sim.Fields();
            BasinState sb = rig.sim.Basins();
            EXPECT_TRUE(SameSaved(sf, sb, rec.fields, rec.basins)) << "round " << round;
        }
    }
}

// float::max-scale values: no shipped range allows them, so a wide sidecar generated from the same decl table carries them.
TEST_F(HydrologySaveRecordTest, FullFloatRangeAndUintLimitsRoundTripThroughAWideSidecar)
{
    const BiomeRegistry& reg = T::ShippedBiomeRegistry();
    std::mt19937 rng(11u);
    std::uniform_int_distribution<uint32_t> bitsDist(0u, 0xFFFFFFFFu);
    for (uint32_t i = 0; i < CoW::Hydrology::kHydrologySaveFieldCount; ++i)
    {
        const FieldDecl& d = CoW::Hydrology::HydrologySaveFieldDecls()[i];
        SCOPED_TRACE(d.name);
        Rig rig(reg);
        HydrologyFields f = rig.sim.Fields();
        BasinState b = rig.sim.Basins();
        const uint32_t n = d.scope == SavedScope::PerBasin ? b.volume.Size() : f.CellCount();
        std::vector<double> vals;
        if (d.kind == SavedKind::F32)
        {
            vals = { FLT_MAX, -FLT_MAX, FLT_MIN, -FLT_MIN, 1.0e-45, -1.0e-45, 0.0, 1.0 / 3.0, 16777217.0 };
            while (vals.size() < n)
            {
                const uint32_t u = bitsDist(rng);
                float v;
                std::memcpy(&v, &u, sizeof(v));
                if (std::isfinite(v)) { vals.push_back(v); }
            }
        }
        else
        {
            const double top = (d.kind == SavedKind::U8) ? 255.0 : 65535.0;
            vals = { 0.0, top, 1.0, top - 1.0, top / 2.0 };
            for (uint32_t k = 0; k < 40; ++k) { vals.push_back(static_cast<double>(bitsDist(rng) % static_cast<uint32_t>(top + 1.0))); }
        }
        for (uint32_t c = 0; c < n; ++c) { SetValue(f, b, d.name, c, vals[c % vals.size()]); }
        rig.Restore(2, f, b, rig.CopyBiomes());
        const Json::Value parsed = Encode(rig.sim, reg);
        CoW::Hydrology::HydrologyRecord rec;
        SaveError err;
        ASSERT_TRUE(Decode(parsed, reg, rec, err, true)) << err.field.AsCStr() << ": " << err.reason.AsCStr();
        HydrologyFields sf = rig.sim.Fields();
        BasinState sb = rig.sim.Basins();
        EXPECT_TRUE(SameSaved(sf, sb, rec.fields, rec.basins));
    }
}

TEST_F(HydrologySaveRecordTest, NegativeZeroIsWrittenAsPositiveZero)
{
    const BiomeRegistry& reg = T::ShippedBiomeRegistry();
    for (const FieldDecl& d : Decls())
    {
        if (d.kind != SavedKind::F32) { continue; }
        SCOPED_TRACE(d.name);
        Rig rig(reg);
        HydrologyFields f = rig.sim.Fields();
        BasinState b = rig.sim.Basins();
        SetValue(f, b, d.name, 0, -0.0);
        ASSERT_EQ(0x80000000u, Bits(static_cast<float>(GetValue(f, b, d.name, 0))) & 0x80000000u);
        rig.Restore(1, f, b, rig.CopyBiomes());
        const Json::Value parsed = Encode(rig.sim, reg);
        EXPECT_EQ(std::string::npos, Text(parsed).find("-0")) << d.name;
        CoW::Hydrology::HydrologyRecord rec;
        SaveError err;
        ASSERT_TRUE(Decode(parsed, reg, rec, err));
        const double back = GetValue(rec.fields, rec.basins, d.name, 0);
        EXPECT_EQ(0u, Bits(static_cast<float>(back))) << "reads back as +0.0";
    }
}

TEST_F(HydrologySaveRecordTest, ACellSavedWetlandLoadsWetland)
{
    const BiomeRegistry& reg = T::ShippedBiomeRegistry();
    const BiomeIndex wetland = T::B(reg, "Biome.Wetland");
    Rig rig(reg);
    Biomes biomes = rig.CopyBiomes();
    biomes[3] = wetland;
    biomes[10] = T::B(reg, "Biome.Alpine");
    biomes[11] = wetland;
    rig.Restore(2, rig.sim.Fields(), rig.sim.Basins(), biomes);
    const Json::Value parsed = Encode(rig.sim, reg);
    CoW::Hydrology::HydrologyRecord rec;
    SaveError err;
    ASSERT_TRUE(Decode(parsed, reg, rec, err)) << err.field.AsCStr() << ": " << err.reason.AsCStr();
    ASSERT_EQ(rig.n, rec.biomes.Size());
    EXPECT_EQ(wetland, rec.biomes[3]);
    EXPECT_EQ(wetland, rec.biomes[11]);
    EXPECT_EQ(T::B(reg, "Biome.Alpine"), rec.biomes[10]);
    for (uint32_t i = 0; i < rig.n; ++i) { EXPECT_EQ(biomes[i], rec.biomes[i]) << "cell " << i; }
}

// A palette stored in a different order than the registry (rows reordered since the save) remaps through ids.
TEST_F(HydrologySaveRecordTest, AReorderedPaletteRemapsThroughIds)
{
    const BiomeRegistry& reg = T::ShippedBiomeRegistry();
    Rig rig(reg);
    Biomes biomes = rig.CopyBiomes();
    for (uint32_t i = 0; i < rig.n; ++i) { biomes[i] = static_cast<BiomeIndex>(i % reg.Count()); }
    rig.Restore(2, rig.sim.Fields(), rig.sim.Basins(), biomes);
    Json::Value parsed = Encode(rig.sim, reg);

    // Reverse the palette and renumber every cell to match.
    const Json::UInt count = parsed["biome_palette"].size();
    Json::Value reversed(Json::arrayValue);
    for (Json::UInt k = 0; k < count; ++k) { reversed.append(parsed["biome_palette"][count - 1 - k]); }
    parsed["biome_palette"] = reversed;
    for (Json::UInt c = 0; c < parsed["biome"].size(); ++c) { parsed["biome"][c] = count - 1 - parsed["biome"][c].asUInt(); }

    CoW::Hydrology::HydrologyRecord rec;
    SaveError err;
    ASSERT_TRUE(Decode(parsed, reg, rec, err)) << err.field.AsCStr() << ": " << err.reason.AsCStr();
    ASSERT_EQ(rig.n, rec.biomes.Size());
    for (uint32_t i = 0; i < rig.n; ++i) { EXPECT_EQ(biomes[i], rec.biomes[i]) << "cell " << i; }
}

// A registry with an appended row: a record saved under the shorter one loads unchanged, and the appended biome saves
// and loads with no code change.
TEST_F(HydrologySaveRecordTest, AnAppendedRegistryRowRemapsThroughIds)
{
    const BiomeRegistry& plain = T::ShippedBiomeRegistry();
    const BiomeRegistry& extra = T::ExtraBiomeRegistry();
    Rig oldRig(plain);
    Biomes oldBiomes = oldRig.CopyBiomes();
    for (uint32_t i = 0; i < oldRig.n; ++i) { oldBiomes[i] = static_cast<BiomeIndex>(i % plain.Count()); }
    oldRig.Restore(2, oldRig.sim.Fields(), oldRig.sim.Basins(), oldBiomes);
    const Json::Value oldRecord = Encode(oldRig.sim, plain);
    CoW::Hydrology::HydrologyRecord rec;
    SaveError err;
    ASSERT_TRUE(Decode(oldRecord, extra, rec, err)) << err.field.AsCStr() << ": " << err.reason.AsCStr();
    for (uint32_t i = 0; i < oldRig.n; ++i) { EXPECT_EQ(extra.Find(plain.Id(oldBiomes[i])), rec.biomes[i]) << "cell " << i; }

    const BiomeIndex savanna = T::B(extra, "Biome.Savanna");
    Rig newRig(extra);
    Biomes newBiomes = newRig.CopyBiomes();
    newBiomes[5] = savanna;
    newBiomes[9] = savanna;
    newRig.Restore(2, newRig.sim.Fields(), newRig.sim.Basins(), newBiomes);
    const Json::Value newRecord = Encode(newRig.sim, extra);
    CoW::Hydrology::HydrologyRecord rec2;
    ASSERT_TRUE(Decode(newRecord, extra, rec2, err)) << err.field.AsCStr();
    EXPECT_EQ(savanna, rec2.biomes[5]);
    EXPECT_EQ(savanna, rec2.biomes[9]);
}

TEST_F(HydrologySaveRecordTest, UnknownPaletteIdBecomesTheFallbackBiomeWithOneWarningPerId)
{
    const BiomeRegistry reg = T::LoadShippedVariant({});   // fresh: its warned-id set starts empty
    Rig rig(reg);
    Biomes biomes = rig.CopyBiomes();
    for (uint32_t i = 0; i < rig.n; ++i) { biomes[i] = static_cast<BiomeIndex>(i % reg.Count()); }
    rig.Restore(2, rig.sim.Fields(), rig.sim.Basins(), biomes);
    Json::Value parsed = Encode(rig.sim, reg);
    parsed["biome_palette"][1u] = "Biome.NoSuchOne";
    parsed["biome_palette"][2u] = "Biome.NoSuchTwo";

    LogCapture log("HexWorld");
    CoW::Hydrology::HydrologyRecord rec;
    SaveError err;
    ASSERT_TRUE(Decode(parsed, reg, rec, err)) << err.field.AsCStr() << ": " << err.reason.AsCStr();
    EXPECT_EQ(1u, log.Warnings("NoSuchOne"));
    EXPECT_EQ(1u, log.Warnings("NoSuchTwo"));
    EXPECT_EQ(2u, log.Warnings());
    const BiomeIndex fallback = reg.ResolveOrFallback(Dia::Core::StringCRC("Biome.NoSuchOne"));
    ASSERT_EQ(rig.n, rec.biomes.Size());
    for (uint32_t i = 0; i < rig.n; ++i)
    {
        const BiomeIndex expected = (biomes[i] == 1 || biomes[i] == 2) ? fallback : biomes[i];
        EXPECT_EQ(expected, rec.biomes[i]) << "cell " << i;
    }
}

TEST_F(HydrologySaveRecordTest, StepDayIsWeekTimesSevenAndRestoresTheWeekExactly)
{
    const BiomeRegistry& reg = T::ShippedBiomeRegistry();
    const uint64_t weeks[] = { 0, 1, 52, 123456, 306783377 };   // last: 306783377 * 7 = 2147483639 <= INT32_MAX
    for (uint64_t week : weeks)
    {
        SCOPED_TRACE(week);
        Rig rig(reg);
        rig.sim.SetCommittedWeek(week);
        const Json::Value parsed = Encode(rig.sim, reg);
        EXPECT_EQ(static_cast<Json::UInt64>(week * CoW::kDaysPerWeek), parsed["step_day"].asUInt64());
        CoW::Hydrology::HydrologyRecord rec;
        SaveError err;
        ASSERT_TRUE(Decode(parsed, reg, rec, err)) << err.field.AsCStr() << ": " << err.reason.AsCStr();
        EXPECT_EQ(week, rec.week);
    }
}

TEST_F(HydrologySaveRecordTest, AWeekWhoseStepDayOverflowsInt32IsRefusedAndOutIsUntouched)
{
    const BiomeRegistry& reg = T::ShippedBiomeRegistry();
    Rig rig(reg);
    rig.sim.SetCommittedWeek(306783379ull);   // * 7 = 2147483653 > INT32_MAX
    Json::Value out(Json::objectValue);
    out["keep"] = 1;
    EXPECT_FALSE(CoW::Hydrology::EncodeRecord(rig.sim, 1, 0, reg, out));
    EXPECT_EQ(1u, out.size());
}

TEST_F(HydrologySaveRecordTest, AnUninitialisedSimWritesReadyFalseOnlyAndDecodesAsNotReady)
{
    const BiomeRegistry& reg = T::ShippedBiomeRegistry();
    Rig rig(reg, false);
    Json::Value out(Json::objectValue);
    EXPECT_TRUE(CoW::Hydrology::EncodeRecord(rig.sim, 7, 0, reg, out));
    const Json::Value parsed = ThroughText(out);
    ASSERT_EQ(1u, parsed.size());
    EXPECT_FALSE(parsed["ready"].asBool());
    CoW::Hydrology::HydrologyRecord rec;
    SaveError err;
    ASSERT_TRUE(Decode(parsed, reg, rec, err));
    EXPECT_FALSE(rec.ready);
    EXPECT_EQ(0u, rec.fields.CellCount());
    EXPECT_EQ(0u, rec.biomes.Size());
}

TEST_F(HydrologySaveRecordTest, AnAbsentWorldHashIsZero)
{
    const BiomeRegistry& reg = T::ShippedBiomeRegistry();
    Rig rig(reg);
    const Json::Value parsed = Encode(rig.sim, reg, 5, 0);
    CoW::Hydrology::HydrologyRecord rec;
    SaveError err;
    ASSERT_TRUE(Decode(parsed, reg, rec, err));
    EXPECT_EQ(0u, rec.worldHash);
    EXPECT_EQ(5u, rec.paramsHash);
}

TEST_F(HydrologySaveRecordTest, ADefectiveRecordFailsNamingTheFieldAndLeavesTheResultEmpty)
{
    const BiomeRegistry& reg = T::ShippedBiomeRegistry();
    Rig rig(reg);
    const Json::Value good = Encode(rig.sim, reg);
    CoW::Hydrology::HydrologyRecord rec;
    SaveError err;

    Json::Value badBasin = good;
    badBasin["volume"][0u] = -1.0;
    EXPECT_FALSE(Decode(badBasin, reg, rec, err));
    EXPECT_STREQ("volume", err.field.AsCStr());
    EXPECT_EQ(0u, rec.fields.CellCount());

    Json::Value shortBasin = good;
    Json::Value trimmed(Json::arrayValue);
    shortBasin["ice_fraction"] = trimmed;
    EXPECT_FALSE(Decode(shortBasin, reg, rec, err));
    EXPECT_STREQ("ice_fraction", err.field.AsCStr());

    Json::Value noBiome = good;
    noBiome.removeMember("biome");
    EXPECT_FALSE(Decode(noBiome, reg, rec, err));
    EXPECT_STREQ("biome", err.field.AsCStr());
    EXPECT_EQ(0u, rec.biomes.Size());
}

// ---- Hydrology save, task 6: Validate rows through the RecordSpec (AC 31) ----
namespace
{
// A header-only-consistent synthetic record: every saved array zero-filled at its scope's length.
Json::Value SynthRecord(uint32_t w, uint32_t h, uint32_t basins)
{
    Json::Value root(Json::objectValue);
    Draoi::HexWorld::SaveHeader hd;
    hd.width = w; hd.height = h; hd.cellCount = w * h; hd.stepDay = 0; hd.paramsHash = 1; hd.basinCount = basins; hd.worldHash = 0;
    Draoi::HexWorld::WriteHeader(root, hd);
    for (const FieldDecl& d : Decls())
    {
        const uint32_t n = d.scope == SavedScope::PerBasin ? basins : w * h;
        std::vector<float> zeros(n, 0.0f);
        Draoi::HexWorld::WriteArray(root, d.name, zeros.data(), n);
    }
    return root;
}
} // namespace

class HydrologySaveValidate : public HydrologySaveRecordTest
{
protected:
    bool V(const Json::Value& root, SaveError& err) const
    {
        return Draoi::HexWorld::Validate(root, spec.fields, spec.fieldCount, spec.caps, err);
    }
    // One mutation must fail and name `field`.
    void ExpectRejected(const Json::Value& root, const char* field, const char* what)
    {
        SaveError err;
        EXPECT_FALSE(V(root, err)) << what << " on " << field;
        EXPECT_STREQ(field, err.field.AsCStr()) << what;
    }
    static bool IsBasin(const FieldDecl& d) { return d.scope == SavedScope::PerBasin; }
};

TEST_F(HydrologySaveValidate, ControlGoodRecordsPass)
{
    SaveError err;
    EXPECT_TRUE(V(SynthRecord(4, 4, 3), err)) << err.field.AsCStr() << ": " << err.reason.AsCStr();
    EXPECT_TRUE(V(SynthRecord(4, 4, 0), err)) << "zero basins is legal: " << err.field.AsCStr();
    const BiomeRegistry& reg = T::ShippedBiomeRegistry();
    Rig rig(reg);
    EXPECT_TRUE(V(Encode(rig.sim, reg), err)) << err.field.AsCStr() << ": " << err.reason.AsCStr();
}

TEST_F(HydrologySaveValidate, SpecCapsAreTheDeclaredHydrologyCaps)
{
    EXPECT_EQ(4096u, spec.caps.maxBasins);
    EXPECT_EQ(65536u, Draoi::HexWorld::kMaxSaveCells);
}

TEST_F(HydrologySaveValidate, EveryArrayRejectsWrongLengthMissingAndNonNumberElementsNamingTheField)
{
    const BiomeRegistry& reg = T::ShippedBiomeRegistry();
    Rig rig(reg);
    const Json::Value good = Encode(rig.sim, reg);
    for (const FieldDecl& d : Decls())
    {
        SCOPED_TRACE(d.name);
        Json::Value shortArr = good;
        Json::Value tr(Json::arrayValue);
        for (Json::UInt i = 0; i + 1 < good[d.name].size(); ++i) { tr.append(good[d.name][i]); }
        shortArr[d.name] = tr;
        ExpectRejected(shortArr, d.name, "short array");

        Json::Value longArr = good;
        longArr[d.name].append(0.0);
        ExpectRejected(longArr, d.name, "long array");

        Json::Value empty = good;
        empty[d.name] = Json::Value(Json::arrayValue);
        ExpectRejected(empty, d.name, "empty array");

        Json::Value missing = good;
        missing.removeMember(d.name);
        ExpectRejected(missing, d.name, "missing array");

        Json::Value notArray = good;
        notArray[d.name] = 1.0;
        ExpectRejected(notArray, d.name, "scalar instead of array");

        const Json::Value bad[] = { Json::Value("1.0"), Json::Value(Json::nullValue), Json::Value(true),
                                    Json::Value(Json::objectValue), Json::Value(Json::arrayValue) };
        for (const Json::Value& b : bad)
        {
            Json::Value m = good;
            m[d.name][0u] = b;
            ExpectRejected(m, d.name, "non-number element");
            m = good;
            m[d.name][good[d.name].size() - 1] = b;
            ExpectRejected(m, d.name, "non-number last element");
        }
    }
}

TEST_F(HydrologySaveValidate, EveryArrayRejectsNaNAndInfinityNamingTheField)
{
    const BiomeRegistry& reg = T::ShippedBiomeRegistry();
    Rig rig(reg);
    const Json::Value good = Encode(rig.sim, reg);
    const double bad[] = { std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<double>::infinity(),
                           -std::numeric_limits<double>::infinity() };
    for (const FieldDecl& d : Decls())
    {
        SCOPED_TRACE(d.name);
        for (double v : bad)
        {
            Json::Value m = good;
            m[d.name][0u] = v;
            ExpectRejected(m, d.name, "non-finite");
        }
    }
    // Text spellings a hand-edited file might carry.
    for (const FieldDecl& d : Decls())
    {
        for (const char* lit : { "NaN", "Infinity", "-Infinity", "nan", "inf" })
        {
            Json::Value m = good;
            m[d.name][0u] = lit;   // a string, never a number
            ExpectRejected(m, d.name, lit);
        }
    }
}

TEST_F(HydrologySaveValidate, EveryArrayRejectsValuesOutsideItsSidecarRangeAndAcceptsTheBounds)
{
    const BiomeRegistry& reg = T::ShippedBiomeRegistry();
    Rig rig(reg);
    const Json::Value good = Encode(rig.sim, reg);
    for (uint32_t i = 0; i < kFieldCount; ++i)
    {
        const FieldDecl& d = CoW::Hydrology::HydrologySaveFieldDecls()[i];
        SCOPED_TRACE(d.name);
        const double mn = fields[i].min, mx = fields[i].max;
        SaveError err;
        for (double inRange : { mn, mx })
        {
            if (d.kind == SavedKind::F32 && inRange > static_cast<double>(FLT_MAX)) { continue; }
            Json::Value m = good;
            m[d.name][0u] = inRange;
            EXPECT_TRUE(V(m, err)) << "bound " << inRange << " " << err.field.AsCStr() << ": " << err.reason.AsCStr();
        }
        std::vector<double> outside = { -1.0, -0.5, -1.0e-30, mn - 1.0 };
        outside.push_back(d.kind == SavedKind::F32 ? std::nextafter(mx, 1.0e300) : mx + 1.0);
        outside.push_back(mx + 0.5);
        if (d.kind == SavedKind::F32) { outside.push_back(1.0e300); }
        for (double v : outside)
        {
            if (v >= mn && v <= mx) { continue; }   // a sidecar max so large the step is lost
            Json::Value m = good;
            m[d.name][0u] = v;
            ExpectRejected(m, d.name, "out of range");
        }
    }
}

TEST_F(HydrologySaveValidate, IceFractionIsAFractionAndFlagsAreZeroOrOne)
{
    const BiomeRegistry& reg = T::ShippedBiomeRegistry();
    Rig rig(reg);
    const Json::Value good = Encode(rig.sim, reg);
    ASSERT_GT(good["ice_fraction"].size(), 0u);
    SaveError err;
    for (double ok : { 0.0, 0.25, 1.0 })
    {
        Json::Value m = good;
        m["ice_fraction"][0u] = ok;
        EXPECT_TRUE(V(m, err)) << ok;
    }
    for (double bad : { -0.001, 1.001, 2.0, -1.0, 100.0 })
    {
        Json::Value m = good;
        m["ice_fraction"][0u] = bad;
        ExpectRejected(m, "ice_fraction", "ice_fraction outside [0,1]");
    }
    for (const char* flag : { "glacier_eligible", "flooded" })
    {
        for (double ok : { 0.0, 1.0 })
        {
            Json::Value m = good;
            m[flag][0u] = ok;
            EXPECT_TRUE(V(m, err)) << flag << " " << ok;
        }
        for (double bad : { 2.0, 255.0, -1.0, 0.5, 1.5 })
        {
            Json::Value m = good;
            m[flag][0u] = bad;
            ExpectRejected(m, flag, "flag not 0/1");
        }
    }
}

TEST_F(HydrologySaveValidate, CountersAreWholeNumbersIn0To65535)
{
    const BiomeRegistry& reg = T::ShippedBiomeRegistry();
    Rig rig(reg);
    const Json::Value good = Encode(rig.sim, reg);
    SaveError err;
    for (const FieldDecl& d : Decls())
    {
        if (d.kind != SavedKind::U16) { continue; }
        SCOPED_TRACE(d.name);
        for (double ok : { 0.0, 1.0, 65535.0 })
        {
            Json::Value m = good;
            m[d.name][0u] = ok;
            EXPECT_TRUE(V(m, err)) << ok << " " << err.field.AsCStr();
        }
        for (double bad : { -1.0, 65536.0, 70000.0, 0.5, 65535.5, 1.0e9 })
        {
            Json::Value m = good;
            m[d.name][0u] = bad;
            ExpectRejected(m, d.name, "counter out of 0..65535");
        }
    }
}

TEST_F(HydrologySaveValidate, ACellCountOffWidthTimesHeightIsRejectedNamingCellCount)
{
    for (uint32_t delta : { 1u, 2u, 15u })
    {
        Json::Value up = SynthRecord(4, 4, 2);
        up["cell_count"] = 16u + delta;
        ExpectRejected(up, "cell_count", "cell_count > w*h");
        Json::Value down = SynthRecord(4, 4, 2);
        down["cell_count"] = 16u - delta;
        ExpectRejected(down, "cell_count", "cell_count < w*h");
    }
    Json::Value zero = SynthRecord(4, 4, 2);
    zero["cell_count"] = 0u;
    ExpectRejected(zero, "cell_count", "zero cell_count");
    Json::Value wide = SynthRecord(4, 4, 2);
    wide["width"] = 5u;
    ExpectRejected(wide, "cell_count", "width changed");
}

TEST_F(HydrologySaveValidate, CellCount65536IsAcceptedAnd65537Rejected)
{
    SaveError err;
    EXPECT_TRUE(V(SynthRecord(256, 256, 4), err)) << err.field.AsCStr() << ": " << err.reason.AsCStr();
    EXPECT_TRUE(V(SynthRecord(65536, 1, 4), err)) << err.field.AsCStr() << ": " << err.reason.AsCStr();
    ExpectRejected(SynthRecord(65537, 1, 4), "cell_count", "65,537 cells");
    ExpectRejected(SynthRecord(1, 65537, 4), "cell_count", "65,537 cells (tall)");
}

TEST_F(HydrologySaveValidate, BasinCount4096IsAcceptedAnd4097Rejected)
{
    SaveError err;
    EXPECT_TRUE(V(SynthRecord(8, 8, 4096), err)) << err.field.AsCStr() << ": " << err.reason.AsCStr();
    ExpectRejected(SynthRecord(8, 8, 4097), "basin_count", "4,097 basins");
    ExpectRejected(SynthRecord(8, 8, 65536), "basin_count", "65,536 basins");
}

TEST_F(HydrologySaveValidate, EveryBasinArrayMustMatchBasinCountAndCellArraysMustNot)
{
    for (const FieldDecl& d : Decls())
    {
        SCOPED_TRACE(d.name);
        Json::Value grow = SynthRecord(4, 4, 3);
        grow["basin_count"] = 4u;                 // header says 4, basin arrays still hold 3
        Json::Value shrink = SynthRecord(4, 4, 3);
        shrink["basin_count"] = 2u;               // header says 2, basin arrays hold 3
        SaveError err;
        if (IsBasin(d))
        {
            EXPECT_FALSE(V(grow, err));
            EXPECT_TRUE(std::string(err.field.AsCStr()) == "volume" || std::string(err.field.AsCStr()) == "ice_fraction");
            EXPECT_FALSE(V(shrink, err));
            EXPECT_TRUE(std::string(err.field.AsCStr()) == "volume" || std::string(err.field.AsCStr()) == "ice_fraction");
            // Single array off by one while the other matches: names this array.
            Json::Value one = SynthRecord(4, 4, 3);
            one[d.name].append(0.0);
            ExpectRejected(one, d.name, "basin array longer than basin_count");
            Json::Value two = SynthRecord(4, 4, 3);
            two[d.name] = Json::Value(Json::arrayValue);
            ExpectRejected(two, d.name, "basin array empty");
        }
        else
        {
            Json::Value cellMismatch = SynthRecord(4, 4, 3);
            cellMismatch[d.name].append(0.0);   // a cell array must be cell_count long, not basin_count
            ExpectRejected(cellMismatch, d.name, "cell array one long");
            Json::Value atBasinLength = SynthRecord(4, 4, 3);
            Json::Value three(Json::arrayValue);
            for (int i = 0; i < 3; ++i) { three.append(0.0); }
            atBasinLength[d.name] = three;
            ExpectRejected(atBasinLength, d.name, "cell array at basin length");
        }
    }
}

TEST_F(HydrologySaveValidate, StepDayMustBeAWholeNonNegativeInt32)
{
    SaveError err;
    for (Json::Int64 ok : { 0ll, 7ll, 2147483647ll })
    {
        Json::Value m = SynthRecord(4, 4, 1);
        m["step_day"] = ok;
        EXPECT_TRUE(V(m, err)) << ok << " " << err.field.AsCStr();
    }
    for (Json::Int64 bad : { -1ll, -7ll, 2147483648ll })
    {
        Json::Value m = SynthRecord(4, 4, 1);
        m["step_day"] = bad;
        ExpectRejected(m, "step_day", "step_day out of range");
    }
    Json::Value frac = SynthRecord(4, 4, 1);
    frac["step_day"] = 1.5;
    ExpectRejected(frac, "step_day", "fractional step_day");
    Json::Value str = SynthRecord(4, 4, 1);
    str["step_day"] = "7";
    ExpectRejected(str, "step_day", "string step_day");
    Json::Value missing = SynthRecord(4, 4, 1);
    missing.removeMember("step_day");
    ExpectRejected(missing, "step_day", "missing step_day");
}

TEST_F(HydrologySaveValidate, ReadyFalseIsValidWithNothingElsePresent)
{
    SaveError err;
    Json::Value nr(Json::objectValue);
    Draoi::HexWorld::WriteNotReady(nr);
    EXPECT_TRUE(V(nr, err));
    EXPECT_EQ(1u, nr.size());
    CoW::Hydrology::HydrologyRecord rec;
    EXPECT_TRUE(Decode(nr, T::ShippedBiomeRegistry(), rec, err));
    EXPECT_FALSE(rec.ready);

    Json::Value noReady(Json::objectValue);
    ExpectRejected(noReady, "ready", "missing ready");
    Json::Value badReady(Json::objectValue);
    badReady["ready"] = 1;
    ExpectRejected(badReady, "ready", "non-bool ready");
}

TEST_F(HydrologySaveValidate, ABiomeIndexPastThePaletteIsRejectedNamingBiomeAndLeavesTheResultEmpty)
{
    const BiomeRegistry& reg = T::ShippedBiomeRegistry();
    Rig rig(reg);
    const Json::Value good = Encode(rig.sim, reg);
    const Json::UInt paletteSize = good["biome_palette"].size();
    CoW::Hydrology::HydrologyRecord rec;
    SaveError err;
    ASSERT_TRUE(Decode(good, reg, rec, err)) << "control";
    for (Json::UInt bad : { paletteSize, paletteSize + 1, 1000000u })
    {
        Json::Value m = good;
        m["biome"][0u] = bad;
        EXPECT_FALSE(Decode(m, reg, rec, err)) << bad;
        EXPECT_STREQ("biome", err.field.AsCStr());
        EXPECT_EQ(0u, rec.biomes.Size());
        EXPECT_EQ(0u, rec.fields.CellCount());
    }
    Json::Value neg = good;
    neg["biome"][0u] = -1;
    EXPECT_FALSE(Decode(neg, reg, rec, err));
    EXPECT_STREQ("biome", err.field.AsCStr());
}

// A failed Validate writes nothing: DecodeRecord of every one-field mutation leaves `out` default and names the field.
TEST_F(HydrologySaveValidate, ADecodeOfAnyRejectedRecordLeavesTheResultEmpty)
{
    const BiomeRegistry& reg = T::ShippedBiomeRegistry();
    Rig rig(reg);
    const Json::Value good = Encode(rig.sim, reg);
    for (const FieldDecl& d : Decls())
    {
        SCOPED_TRACE(d.name);
        Json::Value m = good;
        m[d.name][0u] = -1.0;
        CoW::Hydrology::HydrologyRecord rec;
        rec.ready = true;
        rec.week = 99;
        SaveError err;
        EXPECT_FALSE(Decode(m, reg, rec, err));
        EXPECT_STREQ(d.name, err.field.AsCStr());
        EXPECT_FALSE(rec.ready);
        EXPECT_EQ(0u, rec.week);
        EXPECT_EQ(0u, rec.fields.CellCount());
        EXPECT_EQ(0u, rec.basins.volume.Size());
        EXPECT_EQ(0u, rec.biomes.Size());
    }
}

// ---- Hydrology save, task 7: the pending field codec ----
namespace
{
uint64_t Bits(double d) { uint64_t u; std::memcpy(&u, &d, sizeof(u)); return u; }

class HydrologyPendingSaveTest : public HydrologySaveRecordTest
{
protected:
    // A sim with a committed week and a step run but not committed, so the working set differs from the committed one.
    void InFlight(Rig& rig)
    {
        for (uint32_t w = 0; w < 4; ++w) { rig.StepWeek(w); }
        rig.sim.SetCommittedWeek(4);
        rig.sim.Capture(HY::HydrologyLatch());
        rig.in.week = 4;
        rig.sim.Run(rig.in, rig.ex);
    }

    Json::Value Pending(const HydrologySimulation& sim, uint32_t stepDay = 31)
    {
        Json::Value blob(Json::objectValue);
        CoW::WorldStep::WritePendingHeader(blob, stepDay, sim.WorkingFields().CellCount());
        CoW::Hydrology::WritePendingFields(blob, sim);
        return ThroughText(blob);
    }

    bool DecodeP(const Json::Value& blob, const Json::Value* committed, CoW::Hydrology::HydrologyPending& out, SaveError& err)
    {
        return CoW::Hydrology::DecodePending(blob, committed, spec, out, err);
    }
};

void ExpectSameTotals(const HY::WaterTotals& a, const HY::WaterTotals& b)
{
    EXPECT_EQ(Bits(a.in), Bits(b.in));
    EXPECT_EQ(Bits(a.seaOut), Bits(b.seaOut));
    EXPECT_EQ(Bits(a.etOut), Bits(b.etOut));
    EXPECT_EQ(Bits(a.drawOut), Bits(b.drawOut));
    EXPECT_EQ(Bits(a.drawUnmet), Bits(b.drawUnmet));
    EXPECT_EQ(Bits(a.basinEvapOut), Bits(b.basinEvapOut));
    EXPECT_EQ(Bits(a.fixedLakeMakeup), Bits(b.fixedLakeMakeup));
    EXPECT_EQ(Bits(a.storage), Bits(b.storage));
    EXPECT_EQ(Bits(a.error), Bits(b.error));
    EXPECT_EQ(Bits(a.soilStore), Bits(b.soilStore));
    EXPECT_EQ(Bits(a.groundStore), Bits(b.groundStore));
    EXPECT_EQ(Bits(a.surfaceStore), Bits(b.surfaceStore));
    EXPECT_EQ(Bits(a.riverStore), Bits(b.riverStore));
    EXPECT_EQ(Bits(a.basinStore), Bits(b.basinStore));
    EXPECT_EQ(Bits(a.iceStore), Bits(b.iceStore));
    EXPECT_EQ(Bits(a.glacierStore), Bits(b.glacierStore));
    EXPECT_EQ(a.floodedCells, b.floodedCells);
    EXPECT_EQ(a.deepCells, b.deepCells);
    EXPECT_EQ(a.glacierCells, b.glacierCells);
    EXPECT_EQ(a.largestTreeNodes, b.largestTreeNodes);
}
} // namespace

// AC 33: the working set, step_day and WaterTotals round-trip through real text.
TEST_F(HydrologyPendingSaveTest, WorkingSetTotalsAndStepDayRoundTripThroughRealText)
{
    const BiomeRegistry& reg = T::ShippedBiomeRegistry();
    Rig rig(reg);
    InFlight(rig);
    ASSERT_TRUE(rig.sim.IsStepInFlight());
    const Json::Value blob = Pending(rig.sim, 31);
    EXPECT_EQ(1u, blob["pending_version"].asUInt());
    EXPECT_TRUE(blob["valid"].asBool());
    EXPECT_EQ(31u, blob["step_day"].asUInt());
    EXPECT_FALSE(blob.isMember("biome"));
    EXPECT_FALSE(blob.isMember("biome_palette"));

    const Json::Value committed = Encode(rig.sim, reg);
    CoW::Hydrology::HydrologyPending p;
    SaveError err;
    ASSERT_TRUE(DecodeP(blob, &committed, p, err)) << err.field.AsCStr() << ": " << err.reason.AsCStr();
    EXPECT_TRUE(p.valid);
    EXPECT_EQ(31u, p.stepDay);
    HydrologyFields wf = rig.sim.WorkingFields();
    BasinState wb = rig.sim.GetWorkingBasinState();
    EXPECT_TRUE(SameSaved(wf, wb, p.fields, p.basins));
    ExpectSameTotals(rig.sim.GetWorkingTotals(), p.totals);
}

TEST_F(HydrologyPendingSaveTest, AwkwardDoublesAreBitExactAndCountersAreIntegers)
{
    const BiomeRegistry& reg = T::ShippedBiomeRegistry();
    Rig rig(reg);
    HydrologyFields f = rig.sim.Fields();
    BasinState b = rig.sim.Basins();
    HY::WaterTotals t;
    t.in = 0.1;               t.seaOut = 1.0 / 3.0;      t.etOut = 1.0e-300;   t.drawOut = 123456789.123456789;
    t.drawUnmet = 2.2250738585072014e-308; t.basinEvapOut = 1.7976931348623157e308; t.fixedLakeMakeup = 0.0;
    t.storage = 9007199254740993.0; t.error = -1.0e-17;  t.soilStore = 0.30000000000000004;
    t.groundStore = 5.0e-324; t.surfaceStore = 4.35; t.riverStore = 1.0 + 2.220446049250313e-16;
    t.basinStore = 3.141592653589793; t.iceStore = 0.7; t.glacierStore = 2.718281828459045;
    t.floodedCells = 7; t.deepCells = 4294967295u; t.glacierCells = 0; t.largestTreeNodes = 123456;
    ASSERT_TRUE(rig.sim.RestoreCompleted(f, b, t));
    const Json::Value blob = Pending(rig.sim);
    ASSERT_TRUE(blob["totals"].isObject());
    EXPECT_TRUE(blob["totals"]["deep_cells"].isUInt());
    EXPECT_TRUE(blob["totals"]["flooded_cells"].isUInt());
    EXPECT_EQ(4294967295u, blob["totals"]["deep_cells"].asUInt());

    const Json::Value committed = Encode(rig.sim, reg);
    CoW::Hydrology::HydrologyPending p;
    SaveError err;
    ASSERT_TRUE(DecodeP(blob, &committed, p, err)) << err.field.AsCStr() << ": " << err.reason.AsCStr();
    ExpectSameTotals(t, p.totals);
}

TEST_F(HydrologyPendingSaveTest, AValidFalseBlobDecodesWithNoCommittedRecordAndNothingElse)
{
    Json::Value blob(Json::objectValue);
    CoW::WorldStep::WritePendingInvalid(blob);
    const Json::Value parsed = ThroughText(blob);
    CoW::Hydrology::HydrologyPending p;
    p.stepDay = 9;
    SaveError err;
    ASSERT_TRUE(DecodeP(parsed, nullptr, p, err)) << err.field.AsCStr() << ": " << err.reason.AsCStr();
    EXPECT_FALSE(p.valid);
    EXPECT_EQ(0u, p.fields.CellCount());
    EXPECT_EQ(0u, p.basins.volume.Size());
}

// AC 23 codec half.
TEST_F(HydrologyPendingSaveTest, DefectiveBlobsAreRejectedNamingTheFieldAndLeaveTheResultEmpty)
{
    const BiomeRegistry& reg = T::ShippedBiomeRegistry();
    Rig rig(reg);
    InFlight(rig);
    const Json::Value good = Pending(rig.sim);
    const Json::Value committed = Encode(rig.sim, reg);
    CoW::Hydrology::HydrologyPending p;
    SaveError err;
    ASSERT_TRUE(DecodeP(good, &committed, p, err));

    struct Case { const char* name; Json::Value blob; const Json::Value* committed; };
    std::vector<Case> cases;
    Json::Value m = good; m["cell_count"] = good["cell_count"].asUInt() + 1;
    cases.push_back({ "wrong cell_count", m, &committed });
    m = good; m["surface_water"].resize(good["surface_water"].size() - 1);
    cases.push_back({ "short cell array", m, &committed });
    m = good; m["volume"].append(0.0);
    cases.push_back({ "wrong basin_count (long basin array)", m, &committed });
    Json::Value shortCommitted = committed; shortCommitted["basin_count"] = committed["basin_count"].asUInt() + 1;
    cases.push_back({ "committed basin_count differs", good, &shortCommitted });
    m = good; m["soil_moisture"][0u] = std::numeric_limits<double>::quiet_NaN();
    cases.push_back({ "non-finite value", m, &committed });
    m = good; m.removeMember("step_day");
    cases.push_back({ "missing step_day", m, &committed });
    m = good; m.removeMember("totals");
    cases.push_back({ "missing totals", m, &committed });
    m = good; m["totals"]["in"] = std::numeric_limits<double>::infinity();
    cases.push_back({ "non-finite total", m, &committed });
    m = good; m["totals"].removeMember("deep_cells");
    cases.push_back({ "missing counter", m, &committed });
    m = good; m["totals"]["deep_cells"] = 1.5;
    cases.push_back({ "fractional counter", m, &committed });
    cases.push_back({ "no committed record", good, nullptr });
    for (const Case& c : cases)
    {
        SCOPED_TRACE(c.name);
        CoW::Hydrology::HydrologyPending q;
        q.valid = true;
        q.stepDay = 5;
        SaveError e;
        EXPECT_FALSE(DecodeP(c.blob, c.committed, q, e));
        EXPECT_FALSE(q.valid);
        EXPECT_EQ(0u, q.stepDay);
        EXPECT_EQ(0u, q.fields.CellCount());
        EXPECT_FALSE(e.field.IsEmpty());
    }
}

TEST_F(HydrologyPendingSaveTest, ABlobWithABiomeKeyIsStillAccepted)
{
    const BiomeRegistry& reg = T::ShippedBiomeRegistry();
    Rig rig(reg);
    InFlight(rig);
    Json::Value blob = Pending(rig.sim);
    const Json::Value committed = Encode(rig.sim, reg);
    CoW::Hydrology::HydrologyPending p;
    SaveError err;
    ASSERT_TRUE(DecodeP(blob, &committed, p, err)) << "no biome key: " << err.field.AsCStr();
    blob["biome"] = Json::Value(Json::arrayValue);
    EXPECT_TRUE(DecodeP(blob, &committed, p, err)) << err.field.AsCStr() << ": " << err.reason.AsCStr();
}

// ---- Hydrology save, plan task 21: biome palette edge cases (the codec half of suite HydrologySaveEdges) ----
// Its own suite name: the fixture-based tests cannot share a suite with the plain TESTs of the participant edges.
class HydrologySaveEdgesCodec : public HydrologySaveRecordTest {};

TEST_F(HydrologySaveEdgesCodec, APaletteOfOneIdDecodesEveryCellToThatBiome)
{
    const BiomeRegistry& reg = T::ShippedBiomeRegistry();
    const BiomeIndex grass = T::B(reg, "Biome.Grassland");
    Rig rig(reg);
    Biomes biomes = rig.CopyBiomes();
    for (uint32_t i = 0; i < rig.n; ++i) { biomes[i] = static_cast<BiomeIndex>(i % reg.Count()); }
    rig.Restore(2, rig.sim.Fields(), rig.sim.Basins(), biomes);
    Json::Value parsed = Encode(rig.sim, reg);
    ASSERT_GT(parsed["biome_palette"].size(), 1u);
    Json::Value palette(Json::arrayValue);
    palette.append("Biome.Grassland");
    parsed["biome_palette"] = palette;
    for (Json::UInt c = 0; c < parsed["biome"].size(); ++c) { parsed["biome"][c] = 0u; }

    CoW::Hydrology::HydrologyRecord rec;
    SaveError err;
    ASSERT_TRUE(Decode(parsed, reg, rec, err)) << err.field.AsCStr() << ": " << err.reason.AsCStr();
    ASSERT_EQ(rig.n, rec.biomes.Size());
    for (uint32_t i = 0; i < rig.n; ++i) { EXPECT_EQ(grass, rec.biomes[i]) << "cell " << i; }
}

TEST_F(HydrologySaveEdgesCodec, APaletteOfOneUnknownIdMapsEveryCellToTheFallbackWithOneWarning)
{
    const BiomeRegistry reg = T::LoadShippedVariant({});   // fresh: its warned-id set starts empty
    Rig rig(reg);
    Json::Value parsed = Encode(rig.sim, reg);
    Json::Value palette(Json::arrayValue);
    palette.append("Biome.NoSuchOne");
    parsed["biome_palette"] = palette;
    for (Json::UInt c = 0; c < parsed["biome"].size(); ++c) { parsed["biome"][c] = 0u; }

    LogCapture log("HexWorld");
    CoW::Hydrology::HydrologyRecord rec;
    SaveError err;
    ASSERT_TRUE(Decode(parsed, reg, rec, err)) << err.field.AsCStr() << ": " << err.reason.AsCStr();
    const BiomeIndex fallback = reg.ResolveOrFallback(Dia::Core::StringCRC("Biome.NoSuchOne"));
    ASSERT_EQ(rig.n, rec.biomes.Size());
    for (uint32_t i = 0; i < rig.n; ++i) { EXPECT_EQ(fallback, rec.biomes[i]) << "cell " << i; }
    EXPECT_EQ(1u, log.Warnings("NoSuchOne"));
}

TEST_F(HydrologySaveEdgesCodec, APaletteLargerThanTheRegistryKeepsKnownCellsAndWarnsOncePerUnknownId)
{
    const BiomeRegistry reg = T::LoadShippedVariant({});
    Rig rig(reg);
    Biomes biomes = rig.CopyBiomes();
    for (uint32_t i = 0; i < rig.n; ++i) { biomes[i] = static_cast<BiomeIndex>(i % reg.Count()); }
    rig.Restore(2, rig.sim.Fields(), rig.sim.Basins(), biomes);
    Json::Value parsed = Encode(rig.sim, reg);
    const Json::UInt known = parsed["biome_palette"].size();
    ASSERT_EQ(reg.Count(), known);
    const Json::UInt extras = 6;
    for (Json::UInt k = 0; k < extras; ++k) { parsed["biome_palette"].append("Biome.Extra" + std::to_string(k)); }
    ASSERT_GT(parsed["biome_palette"].size(), reg.Count());
    for (Json::UInt c = 0; c < extras; ++c) { parsed["biome"][c] = known + c; }   // the first cells point at the unknown rows

    LogCapture log("HexWorld");
    CoW::Hydrology::HydrologyRecord rec;
    SaveError err;
    ASSERT_TRUE(Decode(parsed, reg, rec, err)) << err.field.AsCStr() << ": " << err.reason.AsCStr();
    const BiomeIndex fallback = reg.ResolveOrFallback(Dia::Core::StringCRC("Biome.Extra0"));
    ASSERT_EQ(rig.n, rec.biomes.Size());
    for (uint32_t i = 0; i < rig.n; ++i)
    {
        EXPECT_EQ(i < extras ? fallback : biomes[i], rec.biomes[i]) << "cell " << i;
    }
    for (Json::UInt k = 0; k < extras; ++k) { EXPECT_EQ(1u, log.Warnings(("Biome.Extra" + std::to_string(k)).c_str())) << k; }
}

TEST_F(HydrologySaveEdgesCodec, APaletteBeyondTheRegistryMaximumIsRejectedNamingBiomePalette)
{
    const BiomeRegistry& reg = T::ShippedBiomeRegistry();
    Rig rig(reg);
    Json::Value parsed = Encode(rig.sim, reg);
    Json::Value palette(Json::arrayValue);
    for (uint32_t k = 0; k < BiomeRegistry::kMaxBiomes; ++k) { palette.append("Biome.Row" + std::to_string(k)); }
    parsed["biome_palette"] = palette;
    CoW::Hydrology::HydrologyRecord rec;
    SaveError err;
    EXPECT_TRUE(Decode(parsed, reg, rec, err)) << "control: exactly the maximum is accepted: " << err.field.AsCStr();
    palette.append("Biome.OneTooMany");
    parsed["biome_palette"] = palette;
    EXPECT_FALSE(Decode(parsed, reg, rec, err));
    EXPECT_STREQ("biome_palette", err.field.AsCStr());
    EXPECT_EQ(0u, rec.biomes.Size());
    EXPECT_EQ(0u, rec.fields.CellCount());
}

TEST_F(HydrologySaveEdgesCodec, AnEmptyPaletteWithCellsIsRejectedNamingBiome)
{
    const BiomeRegistry& reg = T::ShippedBiomeRegistry();
    Rig rig(reg);
    Json::Value parsed = Encode(rig.sim, reg);
    parsed["biome_palette"] = Json::Value(Json::arrayValue);
    CoW::Hydrology::HydrologyRecord rec;
    SaveError err;
    EXPECT_FALSE(Decode(parsed, reg, rec, err));
    EXPECT_STREQ("biome", err.field.AsCStr());
    EXPECT_EQ(0u, rec.biomes.Size());
}
