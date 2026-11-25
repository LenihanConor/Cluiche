#include <Shared/Weather/Debug/WeatherStateCommands.h>
#include <Shared/Weather/WeatherSaveFields.h>

#include <DiaObservation/Log/DiaLog.h>

#include <filesystem>
#include <fstream>
#include <sstream>

namespace CoW {
namespace Weather {

namespace {
namespace fs = std::filesystem;

WeatherStateResult Reject(const char* what, const std::string& file, const std::string& reason)
{
    WeatherStateResult r;
    r.ok = false;
    r.message = std::string(what) + " rejected for '" + file + "': " + reason;
    DIA_LOG_WARNING(kLogChannel, "WTH: %s", r.message.c_str());
    return r;
}

fs::path PathFor(const std::string& directory, const std::string& file)
{
    return fs::path(directory) / (file + ".json");
}
}

bool IsValidStateFileName(const std::string& file)
{
    if (file.empty() || file.find("..") != std::string::npos) { return false; }
    for (char c : file)
    {
        if (c == '/' || c == '\\' || c == ':' || static_cast<unsigned char>(c) < 0x20) { return false; }
    }
    return true;
}

WeatherStateResult ExportWeatherState(const WeatherStage& stage, const std::string& directory, const std::string& file)
{
    if (!IsValidStateFileName(file)) { return Reject("state export", file, "the file name must be non-empty with no path separators, ':' or '..'"); }
    const Draoi::HexWorld::Weather::WeatherSimulation* sim = stage.CommittedSim();
    if (sim == nullptr) { return Reject("state export", file, "the weather simulation has no committed state yet"); }
    if (stage.GetRegistry() == nullptr) { return Reject("state export", file, "no biome registry"); }

    Json::Value doc(Json::objectValue);
    if (!EncodeState(*sim, stage.ParametersHash(), *stage.GetRegistry(), doc))
    {
        return Reject("state export", file, "the committed state could not be encoded");
    }
    const fs::path path = PathFor(directory, file);
    std::error_code ec;
    const bool existed = fs::exists(path, ec);
    fs::create_directories(path.parent_path(), ec);
    if (ec) { return Reject("state export", file, "cannot create the directory: " + ec.message()); }
    {
        std::ofstream out(path, std::ios::binary | std::ios::trunc);
        out << Draoi::HexWorld::Serialize(doc);
        out.flush();
        if (!out) { return Reject("state export", file, "cannot write " + path.generic_string()); }
    }
    WeatherStateResult r;
    r.ok = true;
    r.path = path.generic_string();
    r.message = "state exported to " + r.path + (existed ? " (overwrote the existing file)" : "");
    DIA_LOG_INFO(kLogChannel, "WTH: %s", r.message.c_str());
    return r;
}

WeatherStateResult ImportWeatherState(WeatherStage& stage, const WorldStep::RecordSpec& spec, const std::string& directory,
                                      const std::string& file)
{
    static const char* kWhat = "state import";
    if (!IsValidStateFileName(file)) { return Reject(kWhat, file, "the file name must be non-empty with no path separators, ':' or '..'"); }
    const Draoi::HexWorld::Weather::WeatherSimulation* sim = stage.CommittedSim();
    if (sim == nullptr) { return Reject(kWhat, file, "the weather simulation has no committed state to replace"); }
    if (stage.GetRegistry() == nullptr) { return Reject(kWhat, file, "no biome registry"); }

    const fs::path path = PathFor(directory, file);
    std::error_code ec;
    if (!fs::is_regular_file(path, ec)) { return Reject(kWhat, file, "no such file " + path.generic_string()); }
    std::ifstream in(path, std::ios::binary);
    std::stringstream text;
    text << in.rdbuf();

    Json::Value doc;
    Json::CharReaderBuilder builder;
    std::string errs;
    if (!Json::parseFromStream(builder, text, &doc, &errs)) { return Reject(kWhat, file, "not valid JSON (" + errs + ")"); }

    WeatherRecord rec;
    Draoi::HexWorld::SaveError serr;
    if (!DecodeState(doc, spec, *stage.GetRegistry(), rec, serr))
    {
        return Reject(kWhat, file, std::string(serr.field.AsCStr()) + ": " + serr.reason.AsCStr());
    }
    const Draoi::HexWorld::Weather::WeatherTerrain& terrain = sim->Terrain();
    if (rec.fields.CellCount() != terrain.biome.Size() || rec.width != terrain.width || rec.height != terrain.height)
    {
        return Reject(kWhat, file, "dimensions " + std::to_string(rec.width) + "x" + std::to_string(rec.height) + " ("
                      + std::to_string(rec.fields.CellCount()) + " cells) do not match the world's "
                      + std::to_string(terrain.width) + "x" + std::to_string(terrain.height) + " ("
                      + std::to_string(terrain.biome.Size()) + " cells)");
    }

    WeatherStateRecord record;
    record.cellCount = rec.fields.CellCount();
    record.week = rec.week;
    record.paramsHash = rec.paramsHash;
    record.width = rec.width;
    record.height = rec.height;
    record.fields.Resize(record.cellCount);
    const float* src[kWeatherSaveFieldCount];
    float* dst[kWeatherSaveFieldCount];
    WeatherFieldPointers(rec.fields, src);
    WeatherFieldPointers(record.fields, dst);
    for (uint32_t f = 0; f < kWeatherSaveFieldCount; ++f)
    {
        for (uint32_t c = 0; c < record.cellCount; ++c) { dst[f][c] = src[f][c]; }
    }
    record.biomes.Reserve(record.cellCount);
    for (uint32_t i = 0; i < rec.biomes.Size(); ++i) { record.biomes.Add(rec.biomes[i]); }

    if (!stage.QueueStateReplace(record)) { return Reject(kWhat, file, "the mutation queue is full; nothing was queued"); }

    WeatherStateResult r;
    r.ok = true;
    r.path = path.generic_string();
    r.message = "state import queued from " + r.path + "; applies at the next weekly step (Capture)";
    DIA_LOG_INFO(kLogChannel, "WTH: %s", r.message.c_str());
    return r;
}

} // namespace Weather
} // namespace CoW
