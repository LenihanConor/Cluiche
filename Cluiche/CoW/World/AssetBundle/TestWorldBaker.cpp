#include "TestWorldBaker.h"

#include "TestWorldRecipes.h"
#include "WorldAssetKinds.h"

#include <World/AssetBundle/Pure/CatalogueFile.h>

#include <DiaAttribute/AssetEnvelope.h>
#include <DiaObservation/Profile/DiaProfile.h>
#include <DraoiHexWorldAssetBundle/BundleResolver.h>
#include <DraoiHexWorldAssetBundle/WorldBundleSpec.h>

#include <cmath>
#include <cstdio>
#include <utility>

namespace CoW {

namespace {
    namespace Bake = Draoi::HexWorld::SimRunner::Bake;
    namespace Wx   = Draoi::HexWorld::Weather;

    constexpr double kPi = 3.14159265358979323846;

    const char* SizeName(uint32_t size)
    {
        switch (size)
        {
        case 0: return "Small";
        case 1: return "Standard";
        case 2: return "Large";
        default: return "unknown";
        }
    }

    // Global-relative path of an asset ("WorldGen/Baked/<id>.wld.json"), as BundleSaver writes terrain.baked.
    std::string GlobalPath(const HexWorldAssetBundle::AssetKind& row, const std::string& id)
    {
        return HexWorldAssetBundle::FolderNoSlash(row) + "/" + id + row.match;
    }

    std::string Fmt(const char* format, double a, double b = 0.0)
    {
        char buf[96];
        std::snprintf(buf, sizeof(buf), format, a, b);
        return buf;
    }

    bool ReadCatalogue(ICatalogueFileSystem& fs, const std::string& sourceRoot, CatalogueFile& out)
    {
        std::string text;
        CatalogueStamp stamp;
        if (!fs.Read(CataloguePathFor(sourceRoot), text, stamp)) return false;
        if (!stamp.exists) return true;   // no catalogue yet: empty
        return out.Parse(text);
    }

    const CatalogueValue* FindRecord(const CatalogueFile& file, const std::string& field, const std::string& value)
    {
        const auto assets = file.Root().members.find("assets");
        if (assets == file.Root().members.end() || assets->second.kind != CatalogueValue::Kind::Array) return nullptr;
        for (const CatalogueValue& rec : assets->second.items)
        {
            if (rec.kind != CatalogueValue::Kind::Object) continue;
            const auto it = rec.members.find(field);
            if (it != rec.members.end() && it->second.text == value) return &rec;
        }
        return nullptr;
    }

    std::string StringMember(const CatalogueValue& rec, const char* key)
    {
        const auto it = rec.members.find(key);
        return (it != rec.members.end() && it->second.kind == CatalogueValue::Kind::String) ? it->second.text : std::string();
    }

    const HexWorldAssetBundle::AssetKind& BakedRow() { return *HexWorldAssetBundle::FindKindByName("baked world"); }
    const HexWorldAssetBundle::AssetKind& BundleRow() { return *HexWorldAssetBundle::FindKindByName("world bundle"); }

    std::string BundleSourcePath(const std::string& id)
    {
        return HexWorldAssetBundle::RootRelativeFolder(BundleRow()) + "/" + id + BundleRow().match;
    }

    // The catalogue id of the bundle record: the existing record for that source file when there is one (the shipped
    // test worlds are catalogued as `json.world_bundle_<id>`), else the saver's own `cow.world_bundle_<id>`.
    std::string BundleRecordId(const CatalogueFile& file, const std::string& id)
    {
        if (const CatalogueValue* existing = FindRecord(file, "source_path", BundleSourcePath(id)))
        {
            const std::string recordId = StringMember(*existing, "id");
            if (!recordId.empty()) return recordId;
        }
        return MakeRecordId(BundleRow().formatId, id);
    }

    void Refuse(TestWorldBakeResult& r, const char* field, const std::string& why)
    {
        r.ok = false;
        r.field = field;
        r.error = std::string(field) + ": " + why;
        LogWas(BundleLogLevel::Warning, "test world bake refused: " + r.error);
    }
}

TestWorldBaker::TestWorldBaker(ITerrainBaker& baker, std::string sourceRoot, ICatalogueFileSystem* fs)
    : mBaker(baker), mSaver(baker, mScratch, sourceRoot, fs), mSourceRoot(std::move(sourceRoot)), mFs(fs)
{
}

bool TestWorldBaker::IsEastWestTie(float radians)
{
    const double twoPi = 2.0 * kPi;
    double a = std::fmod(static_cast<double>(radians), twoPi);
    if (a < 0.0) a += twoPi;
    const double eps = static_cast<double>(Wx::kWindTieEpsilon);
    return a <= eps || a >= twoPi - eps || std::fabs(a - kPi) <= eps;
}

float TestWorldBaker::WindAngleFor(const Draoi::HexWorld::WorldStructure& world, const Draoi::HexWorld::Weather::WesterlyBand& band,
                                   double* meanLatitudeOut)
{
    const int width = world.dimensions.width;
    const int height = world.dimensions.height;
    double sum = 0.0;
    if (width > 0 && height > 0)
    {
        const int row = height / 2;
        for (int x = 0; x < width; ++x) sum += static_cast<double>(world.At(x, row).latitude);
        sum /= static_cast<double>(width);
    }
    if (meanLatitudeOut) *meanLatitudeOut = sum;
    return Wx::PrevailingDirection(static_cast<float>(sum), band);
}

std::string TestWorldBaker::LoadSequenceFor(const Bake::Recipe& recipe)
{
    char seed[32];
    std::snprintf(seed, sizeof(seed), "%llu", static_cast<unsigned long long>(recipe.seed));
    return std::string("cow.worldgen.preset.load {\"id\":\"") + recipe.preset.AsCStr()
        + "\",\"unlock\":true}; cow.worldgen.set_size {\"size\":\"Small\",\"unlock\":true}; cow.worldgen.regenerate {\"seed\":"
        + seed + "}; then wait until cow.worldgen.status reports the run finished";
}

std::vector<TestWorldListRow> TestWorldBaker::List() const
{
    CatalogueFile catalogue;
    ICatalogueFileSystem& fs = mFs ? *mFs : RealCatalogueFileSystem();
    const bool haveCatalogue = !mSourceRoot.empty() && ReadCatalogue(fs, mSourceRoot, catalogue);

    std::vector<TestWorldListRow> rows;
    for (unsigned i = 0; i < TestWorldRecipeCount(); ++i)
    {
        const Bake::Recipe& recipe = TestWorldRecipeAt(i);
        TestWorldListRow row;
        row.id = TestWorldRecipeName(i);
        row.displayName = recipe.displayName.AsCStr();
        row.preset = recipe.preset.AsCStr();
        row.seed = recipe.seed;
        for (unsigned p = 0; p < recipe.prechecks.Size(); ++p)
        {
            const char* name = Bake::PrecheckName(recipe.prechecks[p]);
            row.prechecks.push_back(name ? name : "?");
        }
        if (haveCatalogue)
        {
            if (const CatalogueValue* rec = FindRecord(catalogue, "id", MakeRecordId(BakedRow().formatId, row.id)))
            {
                row.baked = true;
                row.terrainHash = StringMember(*rec, "terrain_hash");
            }
        }
        rows.push_back(std::move(row));
    }
    return rows;
}

TestWorldBakeResult TestWorldBaker::Bake(const std::string& id, const AcceptedWorld& accepted, bool overwrite)
{
    DIA_PROFILE_SCOPE("TestWorldBaker::Bake", ::Dia::Observation::Profile::Category::kNone);
    TestWorldBakeResult r;
    ICatalogueFileSystem& fs = mFs ? *mFs : RealCatalogueFileSystem();

    if (mSourceRoot.empty())
    {
        Refuse(r, "source", kMissingSourceMessage);
        CountSaveRefusal(mCounters);
        return r;
    }
    const Bake::Recipe* recipe = FindTestWorldRecipe(id);
    if (!recipe)
    {
        Refuse(r, "id", "unknown test world '" + id + "'; valid ids: " + TestWorldRecipeIds());
        CountSaveRefusal(mCounters);
        return r;
    }
    Dia::Core::Containers::String256 recipeError;
    if (!Bake::ValidateRecipe(*recipe, recipeError))
    {
        Refuse(r, "id", std::string("the shipped recipe is invalid: ") + recipeError.AsCStr());
        CountSaveRefusal(mCounters);
        return r;
    }
    if (accepted.world == nullptr || !mBaker.HasAcceptedWorld())
    {
        Refuse(r, "world", "no accepted world to bake; load the recipe first: " + LoadSequenceFor(*recipe));
        CountSaveRefusal(mCounters);
        return r;
    }

    // The baked world must be what the recipe says, not whatever happens to be loaded.
    const bool same = accepted.presetId == recipe->preset.AsCStr() && accepted.seed == recipe->seed && accepted.size == recipe->size;
    if (!same)
    {
        char seeds[96];
        std::snprintf(seeds, sizeof(seeds), "seed %llu, recipe needs seed %llu",
                      static_cast<unsigned long long>(accepted.seed), static_cast<unsigned long long>(recipe->seed));
        Refuse(r, "world", std::string("the accepted world is preset '") + (accepted.presetId.empty() ? "(none or modified)" : accepted.presetId)
            + "', " + seeds + ", size " + SizeName(accepted.size) + "; recipe '" + id + "' needs preset '" + recipe->preset.AsCStr()
            + "', seed " + std::to_string(recipe->seed) + ", size Small. Load it with: " + LoadSequenceFor(*recipe));
        CountSaveRefusal(mCounters);
        return r;
    }

    // Prechecks, with the wind derived from the world itself.
    r.windRadians = WindAngleFor(*accepted.world, mBand, &r.windLatitude);
    r.windIsEastWestTie = IsEastWestTie(r.windRadians);
    r.windText = "prevailing wind " + Fmt("%.4f rad", r.windRadians) + " at mean latitude " + Fmt("%.3f", r.windLatitude)
        + " of the middle row (default westerly band)";
    if (r.windIsEastWestTie)
        r.windText += "; exact east/west: a hex tie, so the wind direction alternates by column parity (zigzag)";

    Bake::WindInput wind;
    wind.prevailingRadians = r.windRadians;
    r.report = Bake::RunPrechecks(*recipe, *accepted.world, mThresholds, wind);
    r.prechecksRan = true;
    if (!r.report.allPassed)
    {
        Refuse(r, "prechecks", std::string("the world '") + id + "' failed a declared precheck, nothing was written: " + r.report.firstFailure.AsCStr());
        CountSaveRefusal(mCounters);
        return r;
    }

    // Everything that can refuse, before anything is written (a half bake would leave the bundle out of step).
    CatalogueFile catalogue;
    if (!ReadCatalogue(fs, mSourceRoot, catalogue))
    {
        Refuse(r, "catalogue", "cannot read the catalogue at " + CataloguePathFor(mSourceRoot));
        CountSaveRefusal(mCounters);
        return r;
    }
    const std::string bakedRecordId = MakeRecordId(BakedRow().formatId, id);
    const std::string bundleRecordId = BundleRecordId(catalogue, id);
    if (const CatalogueValue* oldRecord = FindRecord(catalogue, "id", bakedRecordId)) r.oldHash = StringMember(*oldRecord, "terrain_hash");

    const SaveCheck bakedCheck = mSaver.Check(id, overwrite);
    if (!bakedCheck.error.empty())
    {
        Refuse(r, "overwrite", "the baked world was not written: " + bakedCheck.error);
        CountSaveRefusal(mCounters);
        return r;
    }
    const SaveCheck bundleCheck = PreflightSave(mSourceRoot, "bundle", id, bundleRecordId, overwrite, fs);
    if (!bundleCheck.error.empty())
    {
        Refuse(r, "overwrite", "the bundle was not written: " + bundleCheck.error);
        CountSaveRefusal(mCounters);
        return r;
    }

    // 1. the baked world: the existing terrain.bake path (file, read-back, WorldContentHash, catalogue record).
    const SafeSaveResult baked = mSaver.Bake(id, overwrite);
    if (!baked.ok)
    {
        Refuse(r, "bake", baked.error);
        return r;
    }
    r.bakedWritten = true;
    r.bakedPath = baked.path;
    r.newHash = mScratch.ContentHash();

    // 2. the terrain-only bundle, over the baked world, through the existing SafeSave route.
    Draoi::HexWorld::AssetBundle::WorldBundleSpec spec;
    spec.displayName = recipe->displayName.AsCStr();
    spec.terrain.isPreset = false;
    spec.terrain.baked = GlobalPath(BakedRow(), id);

    CatalogueRecordSpec record;
    record.id = bundleRecordId;
    record.type = BundleRow().formatId;
    record.sourcePath = BundleSourcePath(id);
    record.displayName = recipe->displayName.AsCStr();
    record.contains.push_back(bakedRecordId);

    const std::string text = Dia::Attribute::SerialiseStable(Draoi::HexWorld::AssetBundle::ToJson(spec));
    const SafeSaveResult bundle = SafeSave(mSourceRoot, "bundle", id, text, record, overwrite, fs, mCounters);
    if (!bundle.ok)
    {
        Refuse(r, "bundle", "the baked world was written (" + r.bakedPath + ") but the bundle was refused: " + bundle.error);
        return r;
    }
    r.bundleWritten = true;
    r.bundlePath = bundle.path;
    r.ok = true;
    LogWas(BundleLogLevel::Info, "test world '" + id + "' baked: hash " + (r.oldHash.empty() ? std::string("(none)") : r.oldHash) + " -> " + r.newHash);
    return r;
}

} // namespace CoW
