// Hydrology Feature 1 task 18: packs, Set, Reload and Hash on Hydrology's own sidecar, through ParameterFile.
// These assert Hydrology's data (43 scalars, 3 biome maps, 2 constraints); ParameterFile itself is tested in DiaAttribute.
#include <gtest/gtest.h>

#include <DiaAttribute/ParameterFile.h>
#include <DraoiHexWorld/BiomeRegistry.h>
#include <DraoiHexWorld/Testing/BiomeTestRegistry.h>
#include <DraoiHexWorldWeather/Testing/RegistryMapKeys.h>

#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace
{
    using Dia::Attribute::ParameterFile;
    using Dia::Attribute::ParamError;
    using Dia::Attribute::ParamWarnings;
    using Dia::Core::StringCRC;
    using namespace Draoi::HexWorld;
    using Draoi::HexWorld::Weather::Testing::RegistryMapKeySource;
    namespace T = Draoi::HexWorld::Testing;

    const char* kSidecarPath = "Draoi/HexWorld/DraoiHexWorldHydrology/Testing/Data/hydro_parameters.schema.json";

    std::string ReadSidecar()
    {
        std::error_code ec;
        std::filesystem::path dir = std::filesystem::absolute(std::filesystem::path(__FILE__), ec).parent_path();
        while (!dir.empty())
        {
            const std::filesystem::path candidate = dir / kSidecarPath;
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
        ADD_FAILURE() << "sidecar not found: " << kSidecarPath;
        return std::string();
    }

    const BiomeRegistry& Reg() { return T::ShippedBiomeRegistry(); }
    const RegistryMapKeySource& Keys() { static const RegistryMapKeySource keys(Reg()); return keys; }

    const std::string& SidecarText() { static const std::string s = ReadSidecar(); return s; }

    const Json::Value& Entries()
    {
        static const Json::Value entries = []
        {
            Json::Value v;
            Json::Reader reader;
            EXPECT_TRUE(reader.parse(SidecarText(), v));
            return v["entries"];
        }();
        return entries;
    }

    // One flat addressable value: full key (maps expand to `<key>.<BiomeId>`), range, default, int-ness.
    struct Slot
    {
        std::string key;
        std::string mapKey;   // empty for scalars
        std::string biomeId;
        double      mn = 0, mx = 0, def = 0;
        bool        isInt = false;
    };

    const std::vector<Slot>& Slots()
    {
        static const std::vector<Slot> slots = []
        {
            std::vector<Slot> out;
            const Json::Value& e = Entries();
            for (Json::ArrayIndex i = 0; i < e.size(); ++i)
            {
                const std::string key = e[i]["key"].asString();
                const bool isMap = e[i]["type"].asString() == "map";
                if (isMap)
                {
                    for (uint32_t b = 0; b < Reg().Count(); ++b)
                    {
                        const std::string id = Reg().IdText(b);
                        Slot s;
                        s.key = key + "." + id; s.mapKey = key; s.biomeId = id;
                        s.mn = e[i]["min"].asDouble(); s.mx = e[i]["max"].asDouble();
                        s.def = e[i]["default"][id].asDouble();
                        out.push_back(s);
                    }
                }
                else
                {
                    Slot s;
                    s.key = key;
                    s.mn = e[i]["min"].asDouble(); s.mx = e[i]["max"].asDouble(); s.def = e[i]["default"].asDouble();
                    s.isInt = e[i]["type"].asString() == "int";
                    out.push_back(s);
                }
            }
            return out;
        }();
        return slots;
    }

    const Slot* FindSlot(const std::string& key)
    {
        for (const Slot& s : Slots()) if (s.key == key) return &s;
        return nullptr;
    }

    struct Loaded
    {
        ParameterFile file;
        Loaded()
        {
            ParamError err;
            EXPECT_TRUE(file.Load(SidecarText().c_str(), "hydro_parameters", &Keys(), err)) << err.reason.AsCStr();
        }
        float Get(const std::string& key) const { return file.Values().GetValue(StringCRC(key.c_str())); }
        std::vector<float> All() const
        {
            std::vector<float> v;
            for (const Slot& s : Slots()) v.push_back(Get(s.key));
            return v;
        }
        // Bytewise comparison so -0 / NaN differences cannot hide.
        bool SameAs(const std::vector<float>& before) const
        {
            const std::vector<float> now = All();
            return now.size() == before.size() && std::memcmp(now.data(), before.data(), now.size() * sizeof(float)) == 0;
        }
    };

    std::string BasedOn(const ParameterFile& f)
    {
        char buf[32];
        snprintf(buf, sizeof(buf), "%016llx", static_cast<unsigned long long>(f.SchemaHash()));
        return buf;
    }

    Json::Value NewPack(const ParameterFile& f)
    {
        Json::Value p(Json::objectValue);
        p["format"] = "draoi.hydro_params";
        p["version"] = 1;
        p["basedOn"] = BasedOn(f);
        return p;
    }

    // A value inside [min, max] that differs from the default.
    double Different(const Slot& s) { return s.def < s.mx ? (s.def + s.mx) * 0.5 : (s.def + s.mn) * 0.5; }

    std::string Describe(const ParamWarnings& w)
    {
        std::string out;
        for (uint32_t i = 0; i < w.items.Size(); ++i)
            out += std::string(w.items[i].key.AsCStr()) + ": " + w.items[i].reason.AsCStr() + "; ";
        return out;
    }

    const char* kScalar = "freeze.rate";
    const char* kMapValue = "hydro.biome.soil_capacity.Biome.Grassland";
}

TEST(HydrologyParametersPacks, SlotTableCoversEveryScalarAndMapValue)
{
    EXPECT_EQ(Slots().size(), 43u + 3u * Reg().Count());
    ASSERT_NE(FindSlot(kScalar), nullptr);
    ASSERT_NE(FindSlot(kMapValue), nullptr);
}

TEST(HydrologyParametersPacks, SparsePackChangesOnlyItsScalarAndItsMapValue)
{
    Loaded l;
    const std::vector<float> before = l.All();
    const uint64_t hashBefore = l.file.Hash();
    const Slot& sc = *FindSlot(kScalar);
    const Slot& mv = *FindSlot(kMapValue);

    Json::Value pack = NewPack(l.file);
    pack[sc.key] = Different(sc);
    pack[mv.mapKey][mv.biomeId] = Different(mv);
    ParamWarnings warn; ParamError err;
    ASSERT_TRUE(l.file.ApplyPack(pack, warn, err)) << err.reason.AsCStr();
    EXPECT_EQ(warn.items.Size(), 0u) << Describe(warn);

    const std::vector<Slot>& slots = Slots();
    const std::vector<float> after = l.All();
    for (size_t i = 0; i < slots.size(); ++i)
    {
        if (slots[i].key == sc.key)       EXPECT_FLOAT_EQ(after[i], static_cast<float>(Different(sc))) << slots[i].key;
        else if (slots[i].key == mv.key)  EXPECT_FLOAT_EQ(after[i], static_cast<float>(Different(mv))) << slots[i].key;
        else                              EXPECT_EQ(std::memcmp(&after[i], &before[i], sizeof(float)), 0) << "unexpected change: " << slots[i].key;
    }
    EXPECT_NE(l.file.Hash(), hashBefore);
}

TEST(HydrologyParametersPacks, OneBadEntryAmongGoodIsLenientAndAtomicPerEntry)
{
    Loaded l;
    const std::vector<float> before = l.All();
    const Slot& good = *FindSlot(kScalar);
    const Slot& over = *FindSlot("freeze.thaw_rate");   // will be clamped to max
    const Slot& mv = *FindSlot(kMapValue);

    Json::Value pack = NewPack(l.file);
    pack[good.key] = Different(good);
    pack["no.such_key"] = 0.5;                     // unknown: dropped with a Warning
    pack[over.key] = over.mx + 10.0;               // out of range: clamped with a Warning
    pack[mv.mapKey][mv.biomeId] = Different(mv);
    ParamWarnings warn; ParamError err;
    ASSERT_TRUE(l.file.ApplyPack(pack, warn, err)) << err.reason.AsCStr();
    EXPECT_EQ(warn.items.Size(), 2u) << Describe(warn);
    const std::string all = Describe(warn);
    EXPECT_NE(all.find("no.such_key"), std::string::npos) << all;
    EXPECT_NE(all.find(over.key), std::string::npos) << all;

    EXPECT_FLOAT_EQ(l.Get(good.key), static_cast<float>(Different(good)));
    EXPECT_FLOAT_EQ(l.Get(mv.key), static_cast<float>(Different(mv)));
    EXPECT_FLOAT_EQ(l.Get(over.key), static_cast<float>(over.mx));   // clamped
    EXPECT_EQ(l.file.Schema().FindAttribute(StringCRC("no.such_key")), nullptr);

    // Everything else untouched.
    const std::vector<Slot>& slots = Slots();
    const std::vector<float> after = l.All();
    for (size_t i = 0; i < slots.size(); ++i)
    {
        if (slots[i].key == good.key || slots[i].key == over.key || slots[i].key == mv.key) continue;
        EXPECT_EQ(std::memcmp(&after[i], &before[i], sizeof(float)), 0) << slots[i].key;
    }
}

TEST(HydrologyParametersPacks, PackBreakingAConstraintIsRejectedWhole)
{
    struct Case { const char* a; const char* b; double aVal; };
    const Case cases[] = {
        { "routing.release_floor", "routing.release_ceil", 0.9 },   // ceil default 0.85
        { "freeze.threshold", "freeze.thaw_temp", 0.5 },            // thaw_temp default 0.32
    };
    for (const Case& c : cases)
    {
        Loaded l;
        const std::vector<float> before = l.All();
        const uint64_t hashBefore = l.file.Hash();
        const Slot& other = *FindSlot(kScalar);

        Json::Value pack = NewPack(l.file);
        pack[c.a] = c.aVal;
        pack[other.key] = Different(other);   // a good entry riding along must not apply either
        ParamWarnings warn; ParamError err;
        EXPECT_FALSE(l.file.ApplyPack(pack, warn, err)) << c.a;
        const std::string all = std::string(err.key.AsCStr()) + "|" + err.otherKey.AsCStr() + "|" + err.reason.AsCStr();
        EXPECT_NE(all.find(c.a), std::string::npos) << all;
        EXPECT_NE(all.find(c.b), std::string::npos) << all;
        EXPECT_TRUE(l.SameAs(before)) << c.a;
        EXPECT_EQ(l.file.Hash(), hashBefore) << c.a;
    }
}

TEST(HydrologyParametersPacks, SetBreakingAConstraintFailsAndChangesNothing)
{
    struct Case { const char* a; const char* b; double aVal; };
    const Case cases[] = {
        { "routing.release_floor", "routing.release_ceil", 0.9 },
        { "freeze.threshold", "freeze.thaw_temp", 0.5 },
        { "routing.release_ceil", "routing.release_floor", 0.0 },
        { "freeze.thaw_temp", "freeze.threshold", 0.1 },
    };
    for (const Case& c : cases)
    {
        Loaded l;
        const std::vector<float> before = l.All();
        const uint64_t hashBefore = l.file.Hash();
        ParamError err;
        EXPECT_FALSE(l.file.Set(StringCRC(c.a), Json::Value(c.aVal), err)) << c.a;
        const std::string all = std::string(err.key.AsCStr()) + "|" + err.otherKey.AsCStr() + "|" + err.reason.AsCStr();
        EXPECT_NE(all.find(c.a), std::string::npos) << all;
        EXPECT_TRUE(l.SameAs(before)) << c.a;
        EXPECT_EQ(l.file.Hash(), hashBefore) << c.a;
    }
}

TEST(HydrologyParametersPacks, StaleBasedOnAppliesWithExactlyOneWarning)
{
    Loaded l;
    const Slot& sc = *FindSlot(kScalar);
    Json::Value pack = NewPack(l.file);
    pack["basedOn"] = "0000000000000000";
    pack[sc.key] = Different(sc);
    ParamWarnings warn; ParamError err;
    ASSERT_TRUE(l.file.ApplyPack(pack, warn, err)) << err.reason.AsCStr();
    EXPECT_EQ(warn.items.Size(), 1u) << Describe(warn);
    EXPECT_EQ(std::string(warn.items[0].key.AsCStr()), "basedOn");
    EXPECT_FLOAT_EQ(l.Get(sc.key), static_cast<float>(Different(sc)));
}

TEST(HydrologyParametersPacks, ReloadWithAPackEqualsLoadPlusApplyPack)
{
    Loaded a;
    const Slot& sc = *FindSlot(kScalar);
    const Slot& mv = *FindSlot(kMapValue);
    Json::Value pack = NewPack(a.file);
    pack[sc.key] = Different(sc);
    pack[mv.mapKey][mv.biomeId] = Different(mv);
    ParamWarnings w1; ParamError e1;
    ASSERT_TRUE(a.file.ApplyPack(pack, w1, e1));

    Loaded b;
    const Json::Value* packs[] = { &pack };
    ParamWarnings w2; ParamError e2;
    ASSERT_TRUE(b.file.Reload(SidecarText().c_str(), packs, 1, w2, e2)) << e2.reason.AsCStr();
    EXPECT_EQ(b.file.Hash(), a.file.Hash());

    // Reload with no packs discards the pack and a Set value: back to the defaults.
    Loaded fresh;
    ParamError e3;
    ASSERT_TRUE(b.file.Set(StringCRC("freeze.rate"), Json::Value(sc.mx), e3));
    ParamWarnings w3;
    ASSERT_TRUE(b.file.Reload(SidecarText().c_str(), nullptr, 0, w3, e3)) << e3.reason.AsCStr();
    EXPECT_EQ(b.file.Hash(), fresh.file.Hash());
    EXPECT_TRUE(b.SameAs(fresh.All()));
}

TEST(HydrologyParametersPacks, HashChangesWhenAnyOneValueChangesByOneUlp)
{
    Loaded l;
    const uint64_t baseHash = l.file.Hash();
    const std::vector<float> base = l.All();
    uint32_t cases = 0;
    for (const Slot& s : Slots())
    {
        const float def = static_cast<float>(s.def);
        float changed;
        if (s.isInt)
            changed = (s.def + 1.0 <= s.mx) ? def + 1.0f : def - 1.0f;
        else
        {
            const float toward = (s.def < s.mx) ? std::numeric_limits<float>::infinity() : -std::numeric_limits<float>::infinity();
            changed = std::nextafter(def, toward);
        }
        ASSERT_NE(changed, def) << s.key;

        ParamError err;
        ASSERT_TRUE(l.file.Set(StringCRC(s.key.c_str()), Json::Value(static_cast<double>(changed)), err)) << s.key << ": " << err.reason.AsCStr();
        EXPECT_NE(l.file.Hash(), baseHash) << "hash unchanged for " << s.key;

        ASSERT_TRUE(l.file.Set(StringCRC(s.key.c_str()), Json::Value(s.def), err)) << s.key << " restore: " << err.reason.AsCStr();
        EXPECT_EQ(l.file.Hash(), baseHash) << "hash not restored for " << s.key;
        ++cases;
    }
    EXPECT_EQ(cases, 43u + 3u * Reg().Count());
    EXPECT_TRUE(l.SameAs(base));
}
