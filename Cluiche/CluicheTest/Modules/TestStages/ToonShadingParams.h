#pragma once

// ToonShadingTestStage parameters (task 5 of the E2E showcase). Everything the stage draws with is an attribute:
//   - the library groups (Light, Hatch, Ink, Line, Palette, BandGrade, Grain, Shadow), each a ToonParamBlock over its sidecar;
//   - the stage's own scene, composition, palette-colour and technique-toggle constants (ToonStageParams + its sidecar).
// Ranges and defaults live in the sidecars (Assets/CluicheTest/Stages/ToonShadingTestStage/params/*.schema.json); the
// stage look (values that differ from a group's neutral library default) lives in look.pack.json. There is no
// per-technique code here: the set, the panel controls and the by-name commands are all generated from the schemas.
//
// Threading: pure data, no streams. The owner (the stage module, SimPU) mutates it; the render thread only ever sees a
// ToonShadingParamFrame copied through a FrameStream.
// Spec: docs/specs/applications/dia/systems/diatoonshading/toonshading-e2e-showcase.md (Goals 3, 4; AC 3; TOON-006)

#include <DiaCore/Json/external/json/json.h>
#include <DiaToonShading/BandGradeParams.h>
#include <DiaToonShading/GrainParams.h>
#include <DiaToonShading/HatchParams.h>
#include <DiaToonShading/InkParams.h>
#include <DiaToonShading/LightParams.h>
#include <DiaToonShading/LineParams.h>
#include <DiaToonShading/PaletteParams.h>
#include <DiaToonShading/ShadowParams.h>
#include <DiaToonShading/ToonParams.h>

#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace CluicheTest {

// The stage's own constants. Plain struct, bound to stage_params.schema.json (no defaults in code beyond mirroring it).
// Uniform layout, kSlotCount = 14 vec4 slots (slots 12-13 = u_toonExtra[2], see fs_toonshading.sc):
//   slots 0-1  u_toonScene[2]          = (frequency, driftX, driftY, octaves | lacunarity, gain, ridgedMix, hatchThreshold)
//                                        (the render module turns the drift rates into a time offset: rate * tick)
//   slots 2-5  u_toonCompose[4]        = (light.xyz, heightScale | isoLevel, isoWidthPx, contourInterval, contourWidthPx |
//                                         hatchSlopeGain, hatchPixelScale, hatchStrength, inkWeight | ink.rgb, paperLevel)
//   slots 6-8  u_toonPaletteColours[3] = (primary.rgb,0 | secondary.rgb,0 | accent.rgb,0)
//   slots 9-10 u_toonToggles[2]        = (ramp, hatch, ink, contours | palette, grade, grain, 0)
//   slots 12-13 u_toonExtra[2]         = (warp, seaLevel, formLineWidthPx, heightPalette | water.rgb, 0)
//   slot  11   (not a uniform)         = (seed, pinTime, pinnedTime, 0); the render module resolves it with ResolveSceneOffset
struct ToonStageParams
{
    static constexpr uint32_t kSlotCount = 14;
    static constexpr uint32_t kSceneSlot = 0, kSceneSlots = 2;
    static constexpr uint32_t kComposeSlot = 2, kComposeSlots = 4;
    static constexpr uint32_t kPaletteColourSlot = 6, kPaletteColourSlots = 3;
    static constexpr uint32_t kToggleSlot = 9, kToggleSlots = 2;
    static constexpr uint32_t kCaptureSlot = 11;
    static constexpr uint32_t kExtraSlot = 12, kExtraSlots = 2;

    // Mirror the sidecar defaults (a test asserts they agree).
    float   frequency = 3.5f, driftX = 0.011f, driftY = 0.007f;
    int32_t octaves = 3;
    float   lacunarity = 2.0f, gain = 0.4f, ridgedMix = 0.4f;
    float   lightX = -0.5f, lightY = 0.6f, lightZ = 1.0f, heightScale = 0.2f;
    float   isoLevel = 0.45f, isoWidthPx = 4.0f, contourInterval = 0.25f, contourWidthPx = 0.8f;
    float   hatchSlopeGain = 0.3f, hatchPixelScale = 0.05f, hatchStrength = 0.35f, inkWeight = 1.0f;
    float   hatchThreshold = 0.25f;
    float   inkR = 0.05f, inkG = 0.04f, inkB = 0.08f, paperLevel = 0.9f;
    float   primaryR = 0.85f, primaryG = 0.74f, primaryB = 0.45f;
    float   secondaryR = 0.55f, secondaryG = 0.66f, secondaryB = 0.38f;
    float   accentR = 0.76f, accentG = 0.50f, accentB = 0.36f;
    float   warp = 0.35f, seaLevel = 0.38f, formLineWidthPx = 2.0f;
    float   waterR = 0.42f, waterG = 0.66f, waterB = 0.72f, heightPalette = 0.6f;
    bool    formLinesOn = true;
    bool    holdOpen = false;   // not packed: keeps the stage up (no pass, no budget) for a live tweak session
    // Capture mode (default ON so automation is golden-stable; a live session unpins with stage.pinTime = 0).
    int32_t seed = 7;
    bool    pinTime = true;
    float   pinnedTime = 60.0f;
    bool    rampOn = true, hatchOn = true, inkOn = true, contoursOn = true, paletteOn = true, gradeOn = true, grainOn = true;

    static void Bind(Dia::Attribute::ParamBinding<ToonStageParams>& b);
    void Pack(Dia::ToonShading::SlotWriter& out) const;
};

// Noise-space offset of the height field. Pure: pinned -> pinnedTime exactly, else the tick count; the seed adds a whole
// number of lattice cells per step. `stage` is ToonShadingParamFrame::stage.
struct ToonSceneOffset { float x = 0.0f, y = 0.0f; };
ToonSceneOffset ResolveSceneOffset(const float* stage, uint32_t tick);

// What crosses SimPU -> RenderPU each frame: every uniform array, already packed. Plain data (one FrameStream value).
struct ToonShadingParamFrame
{
    uint32_t revision = 0;                 // bumps on every change; 0 = nothing loaded
    float stage[ToonStageParams::kSlotCount * 4] = {};
    float light[4] = {};
    float hatch[8] = {};
    float ink[4] = {};
    float line[4] = {};
    float palette[8] = {};
    float shadow[8] = {};
    float bandGrade[12] = {};
    float grain[4] = {};
};

// The sidecar and look-pack text the set loads from (the owner reads the files; tests read them from the repo).
struct ToonShadingParamTexts
{
    std::string light, hatch, ink, line, palette, bandGrade, grain, shadow, stage;
    // Look packs: (group name, pack JSON text) in application order. Group = stage | light | hatch | ink | line | palette |
    // band_grade | grain | shadow; each pack is a dia.value_schema pack for that group's sidecar (format = the sidecar's `for`).
    std::vector<std::pair<std::string, std::string>> lookPacks;
};

class ToonShadingParamSet
{
public:
    ToonShadingParamSet();
    ~ToonShadingParamSet();
    ToonShadingParamSet(const ToonShadingParamSet&) = delete;
    ToonShadingParamSet& operator=(const ToonShadingParamSet&) = delete;

    // Reads <dir>/{light,hatch,ink,line,palette,band_grade,grain,shadow}_params.schema.json, stage_params.schema.json and
    // look.pack.json, then LoadFromTexts. false + error on any fault (the set stays unloaded).
    bool LoadFromDirectory(const std::string& dir, std::string& error);
    // Strict: every sidecar must load and bind, the look pack must apply, and no key may appear in two groups.
    bool LoadFromTexts(const ToonShadingParamTexts& texts, std::string& error);
    bool IsLoaded() const { return mLoaded; }

    // Controls, in registration order (stage group first, then the library groups).
    uint32_t ControlCount() const { return static_cast<uint32_t>(mControls.size()); }
    const char* KeyAt(uint32_t index) const { return mControls[index].key.c_str(); }
    bool Has(const char* key) const { return Find(key) != nullptr; }

    enum class SetResult { Ok, UnknownKey, Clamped, Rejected };
    // Sets a value by key. Out-of-range values clamp to the sidecar range (Clamped); int and bool kinds round to the
    // nearest whole value. A non-finite value is Rejected and changes nothing. `applied` (optional) receives the
    // stored value.
    SetResult Set(const char* key, float value, float* applied = nullptr);
    bool Get(const char* key, float& out) const;
    // Back to the value the stage started with (sidecar default plus the look pack). false for an unknown key.
    bool Restore(const char* key);
    void RestoreAll();
    // Value the stage started with.
    bool BaselineOf(const char* key, float& out) const;

    uint32_t Revision() const { return mRevision; }
    // Snapshots every group into the frame (revision stamped).
    void Pack(ToonShadingParamFrame& out);

    // Generated panel controls: [{key,label,type:"slider",min,max,step,value,default,group}] (DiaDebugPanel shape).
    Json::Value ControlsJson() const;
    // {key,value,min,max,default} for one key, or an object with "error" when unknown.
    Json::Value DescribeJson(const char* key) const;

private:
    struct IGroup;
    template<class T, size_t N> struct Group;
    struct Control
    {
        std::string key;
        std::string group;
        uint32_t    groupIndex = 0;
        uint32_t    attrIndex = 0;
        float       minimum = 0, maximum = 0, baseline = 0;
        bool        isWhole = false;   // int or bool kind
    };

    const Control* Find(const char* key) const;
    bool Index(std::string& error);

    std::vector<std::unique_ptr<IGroup>> mGroups;
    std::vector<Control> mControls;
    uint32_t mRevision = 0;
    bool mLoaded = false;
};

} // namespace CluicheTest
