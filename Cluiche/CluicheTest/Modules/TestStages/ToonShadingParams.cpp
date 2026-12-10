#include "Modules/TestStages/ToonShadingParams.h"

#include <DiaObservation/Log/DiaLog.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>

namespace CluicheTest {

using Dia::Core::StringCRC;
using Dia::ToonShading::SlotWriter;

// ---- ToonStageParams -------------------------------------------------------------------------------------------

void ToonStageParams::Bind(Dia::Attribute::ParamBinding<ToonStageParams>& b)
{
    b.Bind(StringCRC("stage.frequency"), &ToonStageParams::frequency);
    b.Bind(StringCRC("stage.driftX"), &ToonStageParams::driftX);
    b.Bind(StringCRC("stage.driftY"), &ToonStageParams::driftY);
    b.Bind(StringCRC("stage.octaves"), &ToonStageParams::octaves);
    b.Bind(StringCRC("stage.lacunarity"), &ToonStageParams::lacunarity);
    b.Bind(StringCRC("stage.gain"), &ToonStageParams::gain);
    b.Bind(StringCRC("stage.ridgedMix"), &ToonStageParams::ridgedMix);
    b.Bind(StringCRC("stage.lightX"), &ToonStageParams::lightX);
    b.Bind(StringCRC("stage.lightY"), &ToonStageParams::lightY);
    b.Bind(StringCRC("stage.lightZ"), &ToonStageParams::lightZ);
    b.Bind(StringCRC("stage.heightScale"), &ToonStageParams::heightScale);
    b.Bind(StringCRC("stage.isoLevel"), &ToonStageParams::isoLevel);
    b.Bind(StringCRC("stage.isoWidthPx"), &ToonStageParams::isoWidthPx);
    b.Bind(StringCRC("stage.contourInterval"), &ToonStageParams::contourInterval);
    b.Bind(StringCRC("stage.contourWidthPx"), &ToonStageParams::contourWidthPx);
    b.Bind(StringCRC("stage.hatchSlopeGain"), &ToonStageParams::hatchSlopeGain);
    b.Bind(StringCRC("stage.hatchPixelScale"), &ToonStageParams::hatchPixelScale);
    b.Bind(StringCRC("stage.hatchStrength"), &ToonStageParams::hatchStrength);
    b.Bind(StringCRC("stage.hatchThreshold"), &ToonStageParams::hatchThreshold);
    b.Bind(StringCRC("stage.inkWeight"), &ToonStageParams::inkWeight);
    b.Bind(StringCRC("stage.inkR"), &ToonStageParams::inkR);
    b.Bind(StringCRC("stage.inkG"), &ToonStageParams::inkG);
    b.Bind(StringCRC("stage.inkB"), &ToonStageParams::inkB);
    b.Bind(StringCRC("stage.paperLevel"), &ToonStageParams::paperLevel);
    b.Bind(StringCRC("stage.primaryR"), &ToonStageParams::primaryR);
    b.Bind(StringCRC("stage.primaryG"), &ToonStageParams::primaryG);
    b.Bind(StringCRC("stage.primaryB"), &ToonStageParams::primaryB);
    b.Bind(StringCRC("stage.secondaryR"), &ToonStageParams::secondaryR);
    b.Bind(StringCRC("stage.secondaryG"), &ToonStageParams::secondaryG);
    b.Bind(StringCRC("stage.secondaryB"), &ToonStageParams::secondaryB);
    b.Bind(StringCRC("stage.accentR"), &ToonStageParams::accentR);
    b.Bind(StringCRC("stage.accentG"), &ToonStageParams::accentG);
    b.Bind(StringCRC("stage.accentB"), &ToonStageParams::accentB);
    b.Bind(StringCRC("stage.seed"), &ToonStageParams::seed);
    b.Bind(StringCRC("stage.pinTime"), &ToonStageParams::pinTime);
    b.Bind(StringCRC("stage.pinnedTime"), &ToonStageParams::pinnedTime);
    b.Bind(StringCRC("stage.rampOn"), &ToonStageParams::rampOn);
    b.Bind(StringCRC("stage.hatchOn"), &ToonStageParams::hatchOn);
    b.Bind(StringCRC("stage.inkOn"), &ToonStageParams::inkOn);
    b.Bind(StringCRC("stage.contoursOn"), &ToonStageParams::contoursOn);
    b.Bind(StringCRC("stage.paletteOn"), &ToonStageParams::paletteOn);
    b.Bind(StringCRC("stage.gradeOn"), &ToonStageParams::gradeOn);
    b.Bind(StringCRC("stage.grainOn"), &ToonStageParams::grainOn);
    b.Bind(StringCRC("stage.warp"), &ToonStageParams::warp);
    b.Bind(StringCRC("stage.seaLevel"), &ToonStageParams::seaLevel);
    b.Bind(StringCRC("stage.formLineWidthPx"), &ToonStageParams::formLineWidthPx);
    b.Bind(StringCRC("stage.shadowTint"), &ToonStageParams::shadowTint);
    b.Bind(StringCRC("stage.shadowR"), &ToonStageParams::shadowR);
    b.Bind(StringCRC("stage.shadowG"), &ToonStageParams::shadowG);
    b.Bind(StringCRC("stage.shadowB"), &ToonStageParams::shadowB);
    b.Bind(StringCRC("stage.shadowLift"), &ToonStageParams::shadowLift);
    b.Bind(StringCRC("stage.waterR"), &ToonStageParams::waterR);
    b.Bind(StringCRC("stage.waterG"), &ToonStageParams::waterG);
    b.Bind(StringCRC("stage.waterB"), &ToonStageParams::waterB);
    b.Bind(StringCRC("stage.heightPalette"), &ToonStageParams::heightPalette);
    b.Bind(StringCRC("stage.formLinesOn"), &ToonStageParams::formLinesOn);
    b.Bind(StringCRC("stage.holdOpen"), &ToonStageParams::holdOpen);
}

void ToonStageParams::Pack(SlotWriter& out) const
{
    const uint32_t s = kSceneSlot;
    out.Float(s, 0, frequency); out.Float(s, 1, driftX); out.Float(s, 2, driftY); out.Int(s, 3, octaves);
    out.Float(s + 1, 0, lacunarity); out.Float(s + 1, 1, gain); out.Float(s + 1, 2, ridgedMix); out.Float(s + 1, 3, hatchThreshold);

    const uint32_t c = kComposeSlot;
    out.Float(c, 0, lightX); out.Float(c, 1, lightY); out.Float(c, 2, lightZ); out.Float(c, 3, heightScale);
    out.Float(c + 1, 0, isoLevel); out.Float(c + 1, 1, isoWidthPx); out.Float(c + 1, 2, contourInterval); out.Float(c + 1, 3, contourWidthPx);
    out.Float(c + 2, 0, hatchSlopeGain); out.Float(c + 2, 1, hatchPixelScale); out.Float(c + 2, 2, hatchStrength); out.Float(c + 2, 3, inkWeight);
    out.Float(c + 3, 0, inkR); out.Float(c + 3, 1, inkG); out.Float(c + 3, 2, inkB); out.Float(c + 3, 3, paperLevel);

    const uint32_t p = kPaletteColourSlot;
    out.Float(p, 0, primaryR); out.Float(p, 1, primaryG); out.Float(p, 2, primaryB);
    out.Float(p + 1, 0, secondaryR); out.Float(p + 1, 1, secondaryG); out.Float(p + 1, 2, secondaryB);
    out.Float(p + 2, 0, accentR); out.Float(p + 2, 1, accentG); out.Float(p + 2, 2, accentB);

    const uint32_t t = kToggleSlot;
    out.Bool(t, 0, rampOn); out.Bool(t, 1, hatchOn); out.Bool(t, 2, inkOn); out.Bool(t, 3, contoursOn);
    out.Int(kCaptureSlot, 0, seed); out.Bool(kCaptureSlot, 1, pinTime); out.Float(kCaptureSlot, 2, pinnedTime);
    out.Bool(t + 1, 0, paletteOn); out.Bool(t + 1, 1, gradeOn); out.Bool(t + 1, 2, grainOn); out.Bool(t + 1, 3, formLinesOn);

    const uint32_t x = kExtraSlot;
    out.Float(x, 0, warp); out.Float(x, 1, seaLevel); out.Float(x, 2, formLineWidthPx); out.Float(x, 3, shadowTint);
    out.Float(x + 1, 0, shadowR); out.Float(x + 1, 1, shadowG); out.Float(x + 1, 2, shadowB); out.Float(x + 1, 3, shadowLift);
    out.Float(x + 2, 0, waterR); out.Float(x + 2, 1, waterG); out.Float(x + 2, 2, waterB); out.Float(x + 2, 3, heightPalette);
}

ToonSceneOffset ResolveSceneOffset(const float* stage, uint32_t tick)
{
    // Distinct whole-cell strides per axis so successive seeds are unrelated arrangements (a stride is a lattice
    // constant of the seed mapping, not a look value).
    constexpr float kSeedStrideX = 17.0f, kSeedStrideY = 31.0f;
    const float* scene = stage + ToonStageParams::kSceneSlot * 4;
    const float* capture = stage + ToonStageParams::kCaptureSlot * 4;
    const float seed = capture[0];
    const bool pinned = capture[1] >= 0.5f;
    const float time = pinned ? capture[2] : static_cast<float>(tick);
    ToonSceneOffset o;
    o.x = scene[1] * time + seed * kSeedStrideX;
    o.y = scene[2] * time + seed * kSeedStrideY;
    return o;
}

// ---- Groups (type-erased ToonParamBlock<T>) --------------------------------------------------------------------

struct ToonShadingParamSet::IGroup
{
    virtual ~IGroup() = default;
    virtual const char* Name() const = 0;
    virtual bool Load(const std::string& text, std::string& error) = 0;
    virtual const Dia::Attribute::ParameterFile& File() const = 0;
    virtual Dia::Attribute::AttributeSet& Values() = 0;
    virtual bool ApplyPack(const Json::Value& pack, std::string& error) = 0;
    virtual void PackInto(ToonShadingParamFrame& frame) = 0;
};

template<class T, size_t N>
struct ToonShadingParamSet::Group : ToonShadingParamSet::IGroup
{
    static_assert(T::kSlotCount * 4 == N, "frame array must match the group's slot count");
    Group(const char* name, float (ToonShadingParamFrame::*dest)[N]) : mName(name), mDest(dest) {}

    const char* Name() const override { return mName; }
    bool Load(const std::string& text, std::string& error) override
    {
        Dia::Attribute::ParamError err;
        if (mBlock.Load(text.c_str(), mName, err))
            return true;
        error = std::string(mName) + ": " + err.reason.AsCStr();
        return false;
    }
    const Dia::Attribute::ParameterFile& File() const override { return mBlock.File(); }
    Dia::Attribute::AttributeSet& Values() override { return mBlock.Attributes(); }
    bool ApplyPack(const Json::Value& pack, std::string& error) override
    {
        // The look pack is hand-authored, not exported from a schema: stamp it with the sidecar it is applied to so the
        // stale-pack check (basedOn) only reports a real fault.
        Json::Value stamped = pack;
        char hash[32];
        snprintf(hash, sizeof(hash), "%016llx", static_cast<unsigned long long>(mBlock.File().SchemaHash()));
        stamped["basedOn"] = hash;
        Dia::Attribute::ParamWarnings warn;
        Dia::Attribute::ParamError err;
        if (!mBlock.ApplyPack(stamped, warn, err))
        {
            error = std::string(mName) + " look pack: " + err.reason.AsCStr() + " (" + err.key.AsCStr() + ")";
            return false;
        }
        for (uint32_t i = 0; i < warn.items.Size(); ++i)
            DIA_LOG_WARNING("CluicheTest", "ToonShading look pack (%s): %s: %s", mName, warn.items[i].key.AsCStr(), warn.items[i].reason.AsCStr());
        return true;
    }
    void PackInto(ToonShadingParamFrame& frame) override
    {
        const auto packed = mBlock.Pack();
        std::memcpy(frame.*mDest, packed.data(), N * sizeof(float));
    }

    const char* mName;
    float (ToonShadingParamFrame::*mDest)[N];
    Dia::ToonShading::ToonParamBlock<T> mBlock;
};

// ---- ToonShadingParamSet ---------------------------------------------------------------------------------------

ToonShadingParamSet::ToonShadingParamSet() = default;
ToonShadingParamSet::~ToonShadingParamSet() = default;

namespace {
    bool ReadText(const std::string& path, std::string& text, std::string& error)
    {
        std::ifstream in(path, std::ios::binary);
        if (!in.good())
        {
            error = "cannot read " + path;
            return false;
        }
        std::stringstream ss;
        ss << in.rdbuf();
        text = ss.str();
        return true;
    }
}

bool ToonShadingParamSet::LoadFromDirectory(const std::string& dir, std::string& error)
{
    const std::string base = dir.empty() || dir.back() == '/' || dir.back() == '\\' ? dir : dir + "/";
    ToonShadingParamTexts t;
    struct Item { const char* file; std::string* dest; };
    const Item items[] = {
        { "stage_params.schema.json", &t.stage },
        { "light_params.schema.json", &t.light },
        { "hatch_params.schema.json", &t.hatch },
        { "ink_params.schema.json", &t.ink },
        { "line_params.schema.json", &t.line },
        { "palette_params.schema.json", &t.palette },
        { "band_grade_params.schema.json", &t.bandGrade },
        { "grain_params.schema.json", &t.grain },
    };
    for (const Item& item : items)
    {
        if (!ReadText(base + item.file, *item.dest, error))
            return false;
    }
    // Look packs are optional, one file per group: look_<group>.json.
    for (const char* group : { "stage", "light", "hatch", "ink", "line", "palette", "band_grade", "grain" })
    {
        const std::string path = base + "look_" + group + ".json";
        std::ifstream probe(path, std::ios::binary);
        if (!probe.good())
            continue;
        std::string text;
        if (!ReadText(path, text, error))
            return false;
        t.lookPacks.emplace_back(group, text);
    }
    return LoadFromTexts(t, error);
}

bool ToonShadingParamSet::LoadFromTexts(const ToonShadingParamTexts& texts, std::string& error)
{
    mGroups.clear();
    mControls.clear();
    mLoaded = false;
    mRevision = 0;

    mGroups.emplace_back(new Group<ToonStageParams, ToonStageParams::kSlotCount * 4>("stage", &ToonShadingParamFrame::stage));
    mGroups.emplace_back(new Group<Dia::ToonShading::LightParams, 4>("light", &ToonShadingParamFrame::light));
    mGroups.emplace_back(new Group<Dia::ToonShading::HatchParams, 8>("hatch", &ToonShadingParamFrame::hatch));
    mGroups.emplace_back(new Group<Dia::ToonShading::InkParams, 4>("ink", &ToonShadingParamFrame::ink));
    mGroups.emplace_back(new Group<Dia::ToonShading::LineParams, 4>("line", &ToonShadingParamFrame::line));
    mGroups.emplace_back(new Group<Dia::ToonShading::PaletteParams, 8>("palette", &ToonShadingParamFrame::palette));
    mGroups.emplace_back(new Group<Dia::ToonShading::BandGradeParams, 12>("band_grade", &ToonShadingParamFrame::bandGrade));
    mGroups.emplace_back(new Group<Dia::ToonShading::GrainParams, 4>("grain", &ToonShadingParamFrame::grain));

    const std::string* sidecars[] = { &texts.stage, &texts.light, &texts.hatch, &texts.ink, &texts.line, &texts.palette, &texts.bandGrade, &texts.grain };
    for (size_t i = 0; i < mGroups.size(); ++i)
    {
        if (!mGroups[i]->Load(*sidecars[i], error))
        {
            DIA_LOG_ERROR("CluicheTest", "ToonShading params: %s", error.c_str());
            mGroups.clear();
            return false;
        }
    }

    for (const auto& look : texts.lookPacks)
    {
        Json::Value pack;
        Json::CharReaderBuilder builder;
        std::string errs;
        std::istringstream in(look.second);
        IGroup* group = nullptr;
        for (auto& g : mGroups)
        {
            if (look.first == g->Name()) { group = g.get(); break; }
        }
        if (group == nullptr)
            error = "look pack names an unknown group: " + look.first;
        else if (!Json::parseFromStream(builder, in, &pack, &errs) || !pack.isObject())
            error = "look pack '" + look.first + "' is not a JSON object: " + errs;
        else if (!group->ApplyPack(pack, error))
        {
            // error already set
        }
        else
            continue;
        DIA_LOG_ERROR("CluicheTest", "ToonShading params: %s", error.c_str());
        mGroups.clear();
        return false;
    }

    if (!Index(error))
    {
        DIA_LOG_ERROR("CluicheTest", "ToonShading params: %s", error.c_str());
        mGroups.clear();
        mControls.clear();
        return false;
    }
    mLoaded = true;
    mRevision = 1;
    return true;
}

bool ToonShadingParamSet::Index(std::string& error)
{
    for (uint32_t g = 0; g < mGroups.size(); ++g)
    {
        const Dia::Attribute::ParameterFile& file = mGroups[g]->File();
        const Dia::Attribute::AttributeSchema& schema = file.Schema();
        for (uint32_t a = 0; a < schema.GetAttributeCount(); ++a)
        {
            const Dia::Attribute::AttributeDefinition& def = schema.GetAttributeByIndex(a);
            Control c;
            c.key = def.fullKey.AsCStr();
            c.group = mGroups[g]->Name();
            c.groupIndex = g;
            c.attrIndex = a;
            c.minimum = def.minimum_value;
            c.maximum = def.maximum_value;
            c.isWhole = def.kind == Dia::Attribute::AttributeKind::Int || def.kind == Dia::Attribute::AttributeKind::Bool;
            if (def.kind == Dia::Attribute::AttributeKind::Bool) { c.minimum = 0.0f; c.maximum = 1.0f; }
            c.baseline = file.Values().GetBaseValueByIndex(a);
            for (const Control& existing : mControls)
            {
                if (existing.key == c.key)
                {
                    error = "key '" + c.key + "' appears in groups '" + existing.group + "' and '" + c.group + "'";
                    return false;
                }
            }
            mControls.push_back(std::move(c));
        }
    }
    return true;
}

const ToonShadingParamSet::Control* ToonShadingParamSet::Find(const char* key) const
{
    if (key == nullptr) return nullptr;
    for (const Control& c : mControls)
    {
        if (c.key == key) return &c;
    }
    return nullptr;
}

ToonShadingParamSet::SetResult ToonShadingParamSet::Set(const char* key, float value, float* applied)
{
    const Control* c = Find(key);
    if (c == nullptr)
        return SetResult::UnknownKey;
    if (!std::isfinite(value))
        return SetResult::Rejected;
    float v = c->isWhole ? std::round(value) : value;
    const float clamped = std::min(std::max(v, c->minimum), c->maximum);
    const bool wasClamped = clamped != v;
    mGroups[c->groupIndex]->Values().SetBaseValueByIndex(c->attrIndex, clamped);
    if (applied) *applied = clamped;
    ++mRevision;
    return wasClamped ? SetResult::Clamped : SetResult::Ok;
}

bool ToonShadingParamSet::Get(const char* key, float& out) const
{
    const Control* c = Find(key);
    if (c == nullptr) return false;
    out = mGroups[c->groupIndex]->File().Values().GetBaseValueByIndex(c->attrIndex);
    return true;
}

bool ToonShadingParamSet::BaselineOf(const char* key, float& out) const
{
    const Control* c = Find(key);
    if (c == nullptr) return false;
    out = c->baseline;
    return true;
}

bool ToonShadingParamSet::Restore(const char* key)
{
    const Control* c = Find(key);
    if (c == nullptr) return false;
    return Set(key, c->baseline) != SetResult::Rejected;
}

void ToonShadingParamSet::RestoreAll()
{
    for (const Control& c : mControls)
        Set(c.key.c_str(), c.baseline);
}

void ToonShadingParamSet::Pack(ToonShadingParamFrame& out)
{
    for (auto& g : mGroups)
        g->PackInto(out);
    out.revision = mRevision;
}

namespace {
    // A slider step that gives roughly 200 stops across the range, rounded down to a power of ten.
    double StepFor(float lo, float hi, bool whole)
    {
        if (whole) return 1.0;
        const double range = static_cast<double>(hi) - static_cast<double>(lo);
        if (!(range > 0.0)) return 0.01;
        return std::max(1e-4, std::pow(10.0, std::floor(std::log10(range / 200.0))));
    }
}

Json::Value ToonShadingParamSet::ControlsJson() const
{
    Json::Value controls(Json::arrayValue);
    for (const Control& c : mControls)
    {
        Json::Value e(Json::objectValue);
        e["key"] = c.key;
        e["label"] = c.key;
        e["type"] = "slider";
        e["group"] = c.group;
        e["min"] = c.minimum;
        e["max"] = c.maximum;
        e["step"] = StepFor(c.minimum, c.maximum, c.isWhole);
        float v = 0.0f;
        Get(c.key.c_str(), v);
        e["value"] = v;
        e["default"] = c.baseline;
        controls.append(e);
    }
    return controls;
}

Json::Value ToonShadingParamSet::DescribeJson(const char* key) const
{
    Json::Value out(Json::objectValue);
    const Control* c = Find(key);
    if (c == nullptr)
    {
        out["error"] = std::string("unknown key '") + (key ? key : "") + "'";
        return out;
    }
    float v = 0.0f;
    Get(key, v);
    out["key"] = c->key;
    out["value"] = v;
    out["min"] = c->minimum;
    out["max"] = c->maximum;
    out["default"] = c->baseline;
    return out;
}

} // namespace CluicheTest
