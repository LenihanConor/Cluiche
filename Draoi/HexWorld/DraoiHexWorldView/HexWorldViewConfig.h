// Config picks, sims offer: loads the CoW view config and resolves it against what the loaded sims offer.
// Spec: docs/specs/features/draoi/extract-hexworld-view.md ("Config picks, sims offer", "Mockup audit rules", AC 3, 3c, 12)
#pragma once

#include <DraoiHexWorld/IHexWorldFieldOffer.h>

#include <DiaCore/Json/external/json/json.h>

#include <cstdint>
#include <string>
#include <vector>

namespace Dia { namespace ValueSchema { class ValueSchemaService; } }

namespace Draoi
{
namespace HexWorld
{

// One loaded sim: what it offers, and the name shown when two sims offer the same label.
struct HexWorldOfferSource
{
    const IHexWorldFieldOffer* offer;
    const char*                ownerName; // e.g. "World Generation", "Weather"
};

// A layer the config picked, in picker order. Sidecar values win; config values fill only what the sidecar lacks.
struct HexWorldViewLayer
{
    std::string id;           // offer id
    std::string group;        // config group, else the offer's group
    std::string label;        // display label, qualified "Label (Owner)" when two owners share it
    std::string ownerName;
    std::string hotkey;       // lower-case, empty when none, refused or lost a duplicate
    std::string ramp;         // empty when none
    std::string schemaKey;    // "<sidecar for>/<key>" when the config names a sidecar, else empty (the view then keys the layer by its id)
    uint32_t    sourceIndex = 0;  // index into the sources passed to the loader
    uint32_t    offerIndex  = 0;  // index into that source's OfferAt()
    FieldKind   kind        = FieldKind::Continuous;
    bool        hasRange    = false;
    float       min         = 0.0f;
    float       max         = 0.0f;
    bool        hasDefault  = false;
    float       defaultValue = 0.0f;
    bool        fromSidecar = false; // the sidecar carried an entry for this layer
};

// A look number: never a literal in code. Default and range come from the sidecar (or the config when absent there).
struct HexWorldViewTweakable
{
    bool  present  = false; // a value exists (sidecar default or config value)
    float value    = 0.0f;  // clamped to [min, max] when hasRange
    bool  hasRange = false;
    float min      = 0.0f;
    float max      = 0.0f;
};

struct HexWorldViewTweakables
{
    HexWorldViewTweakable transitionMs;   // key transition_ms
    HexWorldViewTweakable shadeStrength;  // key shade_strength
    HexWorldViewTweakable overlayAlpha;   // key overlay_alpha
    HexWorldViewTweakable markerScale;    // key marker_scale
};

enum class ViewConfigIssue : uint8_t
{
    FileUnreadable,
    ParseError,
    NoLayers,
    UnknownOfferId,
    DuplicateLayerId,
    DuplicateHotkey,
    ReservedHotkey,
    EventEntrySkipped,
    BadEntry,
};

struct ViewConfigDiagnostic
{
    ViewConfigIssue issue;
    bool            isError; // Error vs Warning/Info
    std::string     message; // names the file and the id/key
};

struct HexWorldViewConfigResult
{
    bool                              loaded = false; // file parsed and at least one layer resolved
    bool                              terrainShade = false;
    std::vector<HexWorldViewLayer>    layers;
    HexWorldViewTweakables            tweakables;
    std::vector<ViewConfigDiagnostic> diagnostics;

    uint32_t Count(ViewConfigIssue issue) const;
    uint32_t ErrorCount() const;
    const HexWorldViewLayer* FindLayer(const char* id) const;
};

class HexWorldViewConfig
{
public:
    // Camera keys: w a s d q e + - home up down left right.
    static std::vector<std::string> DefaultReservedKeys();

    // schema may be null (config values then carry everything). reservedKeys are lower-case.
    static HexWorldViewConfigResult LoadFromJson(const Json::Value& config, const char* fileName,
                                                 const HexWorldOfferSource* sources, uint32_t sourceCount,
                                                 const Dia::ValueSchema::ValueSchemaService* schema,
                                                 const std::vector<std::string>& reservedKeys);

    static HexWorldViewConfigResult LoadFromFile(const char* path,
                                                 const HexWorldOfferSource* sources, uint32_t sourceCount,
                                                 const Dia::ValueSchema::ValueSchemaService* schema,
                                                 const std::vector<std::string>& reservedKeys);
};

} // namespace HexWorld
} // namespace Draoi
