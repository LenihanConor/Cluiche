#include "Testbeds/WeatherTestbed/WeatherTestbedSelectors.h"

#include <World/Weather/WeatherStage.h>
#include <World/Weather/Debug/WeatherCellFields.h>
#include <World/Weather/Debug/WeatherLayerSource.h>

#include <DraoiHexWorld/WorldCellFields.h>
#include <DiaGeometry2D/Grid/HexTopology.h>
#include <DiaObservation/Log/DiaLog.h>
#include <DiaObservation/Profile/DiaProfile.h>

#include <fstream>

namespace CoW {

namespace {

constexpr const char* kLog = "WeatherTestbed";

using Draoi::HexWorld::Weather::WeatherTerrain;

// Readers over the committed sim's terrain; the same terrain slot the shipped presets' selectors read.
float TerrainElevation(const void* ctx, uint32_t c) { return static_cast<const WeatherTerrain*>(ctx)->elevation[c]; }
float TerrainLatitude(const void* ctx, uint32_t c) { return static_cast<const WeatherTerrain*>(ctx)->latitude[c]; }
float TerrainWaterSource(const void* ctx, uint32_t c)
{
    return static_cast<float>(static_cast<uint8_t>(static_cast<const WeatherTerrain*>(ctx)->waterSource[c]));
}

void Fail(std::string& error, const std::string& why)
{
    error = why;
    DIA_LOG_WARNING(kLog, "WeatherTestbed selectors: %s", why.c_str());
}

} // namespace

bool WeatherTestbedSelectors::LoadBlock(const Json::Value& block, std::string& error)
{
    if (!block.isObject() || !block["selectors"].isObject())
    {
        Fail(error, "selector block must be an object with a \"selectors\" object");
        return false;
    }
    mBlock = block;
    mHasBlock = true;
    mResolved = false;
    return true;
}

bool WeatherTestbedSelectors::LoadFile(const char* path, std::string& error)
{
    std::ifstream in(path, std::ios::binary);
    if (!in.good())
    {
        Fail(error, std::string("cannot read ") + path);
        return false;
    }
    Json::CharReaderBuilder builder;
    Json::Value doc;
    std::string errs;
    if (!Json::parseFromStream(builder, in, &doc, &errs))
    {
        Fail(error, std::string(path) + ": " + errs);
        return false;
    }
    return LoadBlock(doc, error);
}

bool WeatherTestbedSelectors::Resolve(const Weather::WeatherStage& stage, std::string& error)
{
    DIA_PROFILE_SCOPE("WeatherTestbedSelectors::Resolve", ::Dia::Observation::Profile::Category::kNone);
    mResolved = false;
    if (!mHasBlock) { Fail(error, "no selector block loaded"); return false; }
    const Draoi::HexWorld::Weather::WeatherSimulation* sim = stage.CommittedSim();
    if (sim == nullptr) { Fail(error, "no committed weather sim to resolve selectors over"); return false; }
    const WeatherTerrain& terrain = sim->Terrain();

    // Terrain slot plus the weather slot; the readers only live while this function runs.
    Draoi::HexWorld::WorldCellFields fields;
    const Dia::Core::StringCRC terrainSlot("terrain");
    Draoi::HexWorld::FieldReader reader;
    reader.ctx = &terrain;
    reader.getFloat = &TerrainElevation;
    fields.Register(terrainSlot, Dia::Core::StringCRC("elevation"), reader);
    reader.getFloat = &TerrainLatitude;
    fields.Register(terrainSlot, Dia::Core::StringCRC("latitude"), reader);
    reader.getFloat = &TerrainWaterSource;
    fields.Register(terrainSlot, Dia::Core::StringCRC("water_source"), reader);
    const WeatherDebug::StageLayerSource layers(stage);
    const WeatherDebug::WeatherCellFields weatherFields(layers);
    weatherFields.Register(fields);

    Draoi::HexWorld::CellSelectorSet set;
    Draoi::HexWorld::SelectorError se;
    if (!set.Load(mBlock, fields, se))
    {
        Fail(error, std::string("selector '") + se.item.AsCStr() + "' does not load: " + se.reason.AsCStr());
        return false;
    }
    const Dia::Geometry2D::HexTopology topo(static_cast<int>(terrain.width), static_cast<int>(terrain.height));
    if (!set.Resolve(fields, topo, se))
    {
        Fail(error, std::string("selector '") + se.item.AsCStr() + "' does not resolve: " + se.reason.AsCStr());
        return false;
    }
    mSet = std::move(set);
    mResolved = true;
    return true;
}

void WeatherTestbedSelectors::Clear()
{
    mResolved = false;
    mHasBlock = false;
    mBlock = Json::Value();
}

} // namespace CoW
