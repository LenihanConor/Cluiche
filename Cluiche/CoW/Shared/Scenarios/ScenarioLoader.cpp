#include "ScenarioLoader.h"

#include <DraoiHexWorldSimRunner/CheckRegistry.h>
#include <DiaObservation/Log/DiaLog.h>
#include <DiaObservation/Trace/DiaTrace.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>

namespace CoW {
namespace Scenarios {

namespace {

constexpr const char* kLog = "SCN";
constexpr const char* kSuffix = ".scenario.json";

bool EndsWith(const std::string& s, const std::string& suffix)
{
    return s.size() >= suffix.size() && s.compare(s.size() - suffix.size(), suffix.size(), suffix) == 0;
}

FileFinding Make(const std::string& file, Severity severity, const char* rule, const std::string& message)
{
    FileFinding f;
    f.file = file;
    f.finding.severity = severity;
    f.finding.rule = rule;
    f.finding.message = message;
    return f;
}

} // namespace

//-----------------------------------------------------------------------------
std::vector<std::string> DirectoryFolderSource::ListFiles() const
{
    std::vector<std::string> names;
    std::error_code ec;
    for (const auto& entry : std::filesystem::directory_iterator(mDirectory, ec))
    {
        if (!entry.is_regular_file(ec)) { continue; }
        const std::string name = entry.path().filename().string();
        if (EndsWith(name, kSuffix)) { names.push_back(name); }
    }
    std::sort(names.begin(), names.end());
    return names;
}

bool DirectoryFolderSource::Read(const std::string& fileName, std::string& contents) const
{
    std::ifstream in(std::filesystem::path(mDirectory) / fileName, std::ios::binary);
    if (!in.good()) { return false; }
    contents.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    return true;
}

//-----------------------------------------------------------------------------
void LoadScenarioFolder(const IFolderSource& folder, const ValidateContext& baseContext,
                        const Draoi::HexWorld::SimRunner::CheckRegistry* registry, LoadResult& out)
{
    out = LoadResult();
    std::vector<std::string> acceptedIds;

    for (const std::string& file : folder.ListFiles())
    {
        std::string text;
        if (!folder.Read(file, text))
        {
            out.rejected.push_back(file);
            out.findings.push_back(Make(file, Severity::Error, "file_unreadable", "the file could not be read"));
            continue;
        }
        if (text.size() >= 3 && static_cast<unsigned char>(text[0]) == 0xEF && static_cast<unsigned char>(text[1]) == 0xBB &&
            static_cast<unsigned char>(text[2]) == 0xBF)
        {
            text.erase(0, 3);
        }

        Json::Value root;
        Json::CharReaderBuilder builder;
        std::string errors;
        std::unique_ptr<Json::CharReader> reader(builder.newCharReader());
        if (!reader->parse(text.data(), text.data() + text.size(), &root, &errors))
        {
            out.rejected.push_back(file);
            out.findings.push_back(Make(file, Severity::Error, "json_parse", errors));
            continue;
        }

        ValidateContext context = baseContext;
        context.fileStem = EndsWith(file, kSuffix) ? file.substr(0, file.size() - std::char_traits<char>::length(kSuffix)) : file;
        context.siblingIds = acceptedIds;
        Findings findings = Validate(root, context);

        Scenario scenario;
        ParseScenario(root, scenario);
        if (registry != nullptr)
        {
            for (size_t i = 0; i < scenario.checks.size(); ++i)
            {
                if (registry->Find(Dia::Core::StringCRC(scenario.checks[i].c_str())) == nullptr)
                {
                    Finding f;
                    f.severity = Severity::Error;
                    f.rule = "check_unregistered";
                    f.jsonPath = "checks[" + std::to_string(i) + "]";
                    f.message = "check '" + scenario.checks[i] + "' is not registered";
                    findings.push_back(f);
                }
            }
        }

        const bool bad = HasErrors(findings);
        for (const Finding& f : findings)
        {
            FileFinding ff;
            ff.file = file;
            ff.finding = f;
            out.findings.push_back(ff);
        }
        if (bad) { out.rejected.push_back(file); continue; }
        acceptedIds.push_back(scenario.id);
        out.valid.push_back(scenario);
    }
}

//-----------------------------------------------------------------------------
void ScenarioLibrary::Load()
{
    DIA_TRACE_ZONE("ScenarioLibrary::Load", Dia::Observation::Trace::Category::kNone);
    mResult = LoadResult();
    if (mSources.folder == nullptr)
    {
        DIA_LOG_WARNING(kLog, "ScenarioLibrary: no scenario folder is set, nothing loaded");
        return;
    }
    LoadScenarioFolder(*mSources.folder, mSources.context, mSources.registry, mResult);
    for (const FileFinding& f : mResult.findings)
    {
        if (f.finding.severity == Severity::Error)
        {
            DIA_LOG_WARNING(kLog, "scenario file '%s' rejected: [%s] %s %s", f.file.c_str(), f.finding.rule.c_str(),
                            f.finding.jsonPath.c_str(), f.finding.message.c_str());
        }
        else
        {
            DIA_LOG_WARNING(kLog, "scenario file '%s': [%s] %s %s", f.file.c_str(), f.finding.rule.c_str(),
                            f.finding.jsonPath.c_str(), f.finding.message.c_str());
        }
    }
    DIA_LOG_INFO(kLog, "ScenarioLibrary: %u scenarios loaded, %u files rejected",
                 static_cast<unsigned>(mResult.valid.size()), static_cast<unsigned>(mResult.rejected.size()));
}

const Scenario* ScenarioLibrary::Find(const std::string& id) const
{
    for (const Scenario& s : mResult.valid)
    {
        if (s.id == id) { return &s; }
    }
    return nullptr;
}

} // namespace Scenarios
} // namespace CoW
