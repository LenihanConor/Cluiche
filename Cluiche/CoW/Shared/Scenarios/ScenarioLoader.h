#pragma once
// Loads a folder of `*.scenario.json`: every file is parsed and validated on its own; a bad file is rejected with its
// findings and the others still load. Warnings load and keep their findings. An unregistered check id rejects a file.
// Spec: docs/specs/applications/cow/systems/weathertestbed/scenarios-and-walkthrough.md (Loader, AC 5, 6).
#include "Scenario.h"
#include "ScenarioValidator.h"

#include <string>
#include <vector>

namespace Draoi { namespace HexWorld { namespace SimRunner { class CheckRegistry; } } }

namespace CoW {
namespace Scenarios {

class IFolderSource
{
public:
    virtual ~IFolderSource() = default;
    virtual std::vector<std::string> ListFiles() const = 0;                       // file names, in a stable order
    virtual bool Read(const std::string& fileName, std::string& contents) const = 0;
};

// A directory on disk (cwd-relative like the other stage data readers). Lists `*.scenario.json`, sorted by name.
class DirectoryFolderSource : public IFolderSource
{
public:
    explicit DirectoryFolderSource(std::string directory) : mDirectory(std::move(directory)) {}
    std::vector<std::string> ListFiles() const override;
    bool Read(const std::string& fileName, std::string& contents) const override;

private:
    std::string mDirectory;
};

struct FileFinding
{
    std::string file;
    Finding     finding;
};

struct LoadResult
{
    std::vector<Scenario>    valid;
    std::vector<FileFinding> findings;   // Errors of rejected files and the Warnings of loaded ones
    std::vector<std::string> rejected;   // file names
};

// `baseContext` supplies the catalogue, vocabulary and worlds; fileStem and siblingIds are set per file here.
// `registry` may be null (then check ids are not checked against it).
void LoadScenarioFolder(const IFolderSource& folder, const ValidateContext& baseContext,
                        const Draoi::HexWorld::SimRunner::CheckRegistry* registry, LoadResult& out);

// The loaded set a stage keeps: loads at start and on reload; logs counts and rejections on channel SCN.
class ScenarioLibrary
{
public:
    struct Sources
    {
        const IFolderSource*                                  folder = nullptr;
        ValidateContext                                       context;
        const Draoi::HexWorld::SimRunner::CheckRegistry*      registry = nullptr;
    };

    explicit ScenarioLibrary(const Sources& sources) : mSources(sources) {}

    void Load();
    const LoadResult& Result() const { return mResult; }
    const Scenario* Find(const std::string& id) const;
    bool IsDegraded() const { return !mResult.rejected.empty(); }   // any file rejected: the stage reports Degraded

private:
    Sources    mSources;
    LoadResult mResult;
};

} // namespace Scenarios
} // namespace CoW
