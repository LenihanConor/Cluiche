#pragma once
// A4 weather influence kinds catalogue: data-driven kinds (storm, warmer, ...) with strict loading.
// Spec: docs/specs/applications/cow/systems/draoihexworldweather/weather-influence.md (Feature 2, AC 54-56)
//
// The loader takes an already-parsed data file and its already-parsed sidecar (draoi.weather_influence_kinds
// value schema); reading files is the caller's job. Ranges come from the sidecar entries `kinds[].<column>`.
// There is no compiled fallback catalogue: any fault fails the whole file.

#include <DraoiHexWorldWeather/WeatherInfluence.h>

#include <DiaCore/CRC/StringCRC.h>
#include <DiaCore/Containers/Arrays/DynamicArray.h>
#include <DiaCore/Strings/String64.h>
#include <DiaCore/Strings/String128.h>
#include <DiaCore/Strings/String256.h>


#include <DiaCore/Json/external/json/json.h>

namespace Draoi {
namespace HexWorld {
namespace Weather {

// A kind row's optional parameter effect: applied as a modifier on the weather parameter file while an influence of the
// kind is live (weather-influence amendment 2). The key is a weather parameter sidecar key.
enum class KindParameterOp : uint8_t { Add, Multiply, Override };

struct KindParameter
{
    Dia::Core::Containers::String128 key;
    Dia::Core::StringCRC             keyId;
    KindParameterOp                  op = KindParameterOp::Add;
    float                            value = 0.0f;
};

// Supplied by the caller to the loader: whether `key` exists in the weather parameter sidecar and `op` is legal for its kind.
class IParamLegality
{
public:
    virtual ~IParamLegality() {}
    virtual bool IsLegal(const char* key, KindParameterOp op, float value, Dia::Core::Containers::String256& why) const = 0;
};

// Per-kind columns only; global caps (max_strength, max_lifetime_weeks) stay in the parameters sidecar.
struct InfluenceKindRow
{
    Dia::Core::StringCRC id;
    Dia::Core::Containers::String64 idText;
    Dia::Core::Containers::String64 name;
    InfluenceMode        mode = InfluenceMode::Impulse;
    float                pressure = 0.0f;      // per weight 1, signed
    float                temperature = 0.0f;
    float                moisture = 0.0f;
    float                water = 0.0f;         // signed water-weight handed to A5
    // Visual-only influence preview look (A4 F9); read by InfluencePreview, never by the simulation.
    float                previewCloudAdd = 0.0f;
    float                previewPrecipAdd = 0.0f;
    float                previewCloudScale = 0.0f;   // 0 = not used; else cloud is scaled by 1 - (1 - scale) * s * w
    float                previewTempAdd = 0.0f;
    InfluenceFalloff     defaultFalloff = InfluenceFalloff::Smooth;
    static const uint32_t kMaxParameters = 8;
    uint32_t             parameterCount = 0;
    KindParameter        parameters[kMaxParameters];   // optional parameter effects; none on the shipped kinds
};

// Which file, record, and field failed, and why.
struct InfluenceKindError
{
    Dia::Core::Containers::String256 file;
    Dia::Core::Containers::String64  record;   // row id text, or "#<index>" when the id is unusable
    Dia::Core::Containers::String64  field;
    Dia::Core::Containers::String256 reason;
    Dia::Core::Containers::String256 Message() const;
};

class InfluenceKindCatalogue
{
public:
    InfluenceKindCatalogue() {}
    InfluenceKindCatalogue(const InfluenceKindCatalogue& o) { CopyFrom(o); }
    InfluenceKindCatalogue& operator=(const InfluenceKindCatalogue& o) { if (this != &o) { CopyFrom(o); } return *this; }

    // Strict: on any fault returns false, fills err, and leaves the catalogue unchanged. A row's `parameters` list is
    // checked through `legality`; with none supplied a row that has parameters is rejected.
    bool Load(const Json::Value& data, const Json::Value& sidecar, const char* fileName, InfluenceKindError& err,
              const IParamLegality* legality = nullptr);

    const InfluenceKindRow* Find(Dia::Core::StringCRC id) const;   // null if unknown
    uint32_t                Count() const { return mRows.Size(); }
    const InfluenceKindRow& At(uint32_t i) const { return mRows[i]; }

private:
    void CopyFrom(const InfluenceKindCatalogue& o);
    void SetRows(const Dia::Core::Containers::DynamicArray<InfluenceKindRow>& rows);

    Dia::Core::Containers::DynamicArray<InfluenceKindRow> mRows;
};

// A kind a reload would remove while live influences still use it (AC 56).
struct InfluenceKindInUse
{
    Dia::Core::StringCRC                                   kind;
    Dia::Core::Containers::String64                        kindText;   // the id text from the current catalogue
    Dia::Core::Containers::DynamicArray<InfluenceId>       ids;        // every live influence of that kind, ascending
};

// First kind (in book order) that `book` still uses and `next` lacks; fills `out` and returns true. False when the reload
// removes nothing in use. Pure: neither catalogue nor the book changes.
bool FindRemovedKindInUse(const InfluenceKindCatalogue& current, const InfluenceKindCatalogue& next,
                          const InfluenceBook& book, InfluenceKindInUse& out);

} // namespace Weather
} // namespace HexWorld
} // namespace Draoi
