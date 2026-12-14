#pragma once
#include <DiaApplicationFlow/SimModule.h>
#include <DiaApplicationFlow/PUAffinity.h>
#include <DiaApplicationFlow/ModuleRefV2.h>
#include <DiaCore/CRC/StringCRC.h>
#include <DiaObservation/Health/HealthReporterBase.h>
#include <DiaObservation/Metric/MetricRegistry.h>
#include <DraoiHexWorld/SharedWorldHexGrid.h>
#include <DraoiHexWorldTerrain/SiteRegistry.h>
#include <DraoiHexWorld/WorldCellFields.h>
#include <DraoiHexWorldTerrain/StrataAssigner.h>
#include <DraoiHexWorldTerrain/TerrainFieldContribution.h>
#include <DraoiHexWorldTerrain/WorldGenSession.h>
#include "World/WorldGen/WorldGenerationMessages.h"
#include "Modules/MessageBusHostModule.h"
#include "Game/Plumbing/RandomStreamModule.h"
#include <DiaStreams/ServiceStreamReader.h>
#include "Modules/SimQueryHostModule.h"
#include "World/AssetBundle/IWorldValidatedReceiver.h"
#include "Shared/Debug/SimCommandSet.h"
#include "World/AssetBundle/IWorldAssetParticipantProvider.h"
#include "World/WorldGen/TerrainParticipant.h"
#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace Dia { namespace Attribute { class ParameterFile; } }
namespace Dia { namespace Threading { class JobSystem; } }   // full definition: DiaThreading/JobSystem.h (pulls windows.h; kept out of this header)
namespace CoW { namespace Debug { class ParamCommandHelper; struct ParamMutation; } }
namespace Draoi { namespace HexWorld { class BiomeRegistry; class BiomeFieldSource; } }   // full definition: DraoiHexWorld/BiomeRegistry.h (pulls windows.h; kept out of this header)

namespace CoW {

class HexWorldAssetBundleModule;   // full definition: Modules/HexWorldAssetBundle/HexWorldAssetBundleModule.h

class WorldGenerationHealthReporter : public Dia::Observation::Health::HealthReporterBase
{
public:
    WorldGenerationHealthReporter() { SetOK(); }
    Dia::Core::StringCRC GetReporterName() const override { return Dia::Core::StringCRC("WorldGenerationModule"); }
};

// S-1 World Generation SimPU module: owns a pure WorldGenSession, ticks it each sim frame with the
// WLD random stream and publishes WorldGenerationComplete when a new world revision exists.
// Everything here runs on the SimPU thread only. Commands (Task 4) call GetSession() then NotifyAction().
class WorldGenerationModule : public Dia::ApplicationFlow::SimModule, public IWorldAssetParticipantProvider
{
public:
    static const Dia::Core::StringCRC kTypeId;
    static constexpr Dia::ApplicationFlow::PUAffinity kAllowedPUs = Dia::ApplicationFlow::PUAffinity::kSim;
    static constexpr const char* kDescription = "S-1 terrain world generation session, regenerates on demand";

    explicit WorldGenerationModule(const Dia::Core::StringCRC& instanceId);
    ~WorldGenerationModule() override;

    // SimPU thread only. Mutating calls must be followed by NotifyAction().
    Draoi::HexWorld::WorldGenSession& GetSession() { return mSession; }
    const Draoi::HexWorld::WorldGenSession& GetSession() const { return mSession; }

    // nullptr until the first world has been generated.
    const Draoi::HexWorld::WorldStructure* GetCurrentWorld() const
    {
        return mSession.Revision() > 0 ? &mSession.World() : nullptr;
    }
    uint32_t GetWorldRevision() const { return mSession.Revision(); }

#ifdef DIA_DEBUG
    // The one hex grid every cell-layer registrant of the world registers against (S-1 view, A4, A1). Null until the
    // first Update after DoStart. Rebuilt in place when the world dimensions change (stable CellGridDesc address).
    // Debug builds only: every registrant is debug-only, so Release neither builds nor references it.
    const Draoi::HexWorld::WorldHexGrid* GetHexGrid() const { return mHexGrid.Get(); }
    // For a registrant that choreographs layer (un)registration around a size change (see SharedWorldHexGrid).
    Draoi::HexWorld::SharedWorldHexGrid& HexGridOwner() { return mHexGrid; }
#endif
    // True once a world of at least this revision exists (the hand-off contract for dependants, SD-S1-010).
    bool IsReady(uint32_t revision) const { return GetWorldRevision() >= revision; }

    // World hand-off (SD-S1-010): empty when the module config named no world or named it correctly. Otherwise the
    // reason the named world could not be loaded (the module stays started, health is Failing, no world is generated
    // until an explicit action).
    const std::string& GetHandoffError() const { return mHandoffError; }

    // Site placers for the regions-and-sites pass. A module that depends on this one registers its kinds here in its
    // own DoStart (and Unregisters them in DoStop). SimPU thread only.
    // Deferral: generation is held back until the first DoUpdate after this module's DoStart (so every dependant that
    // becomes ready in the same start pass has registered), and for as long as any HoldGeneration() is outstanding.
    // A dependant whose DoStart returns kLoading across frames calls HoldGeneration() in its first DoStart call and
    // ReleaseGeneration() once its registrations are in place.
    // Strata assigners (strata.json selects one per set by type). A game registers its own before the strata load; the
    // built-in coast_cost_bands is always present.
    Draoi::HexWorld::StrataAssignerRegistry& GetStrataAssignerRegistry() { return mStrataAssigners; }
    Draoi::HexWorld::SiteRegistry& GetSiteRegistry() { return mSiteRegistry; }
    const Draoi::HexWorld::SiteRegistry& GetSiteRegistry() const { return mSiteRegistry; }
    void HoldGeneration() { ++mGenerationHolds; }
    void ReleaseGeneration() { if (mGenerationHolds > 0) --mGenerationHolds; }

    // Lets a module configured with auto_generate=false start generating after an explicit action.
    void NotifyAction() { mActionSeen = true; }

    // World file actions: the ONE path behind cow.worldgen.export / cow.worldgen.import and the panel's export / import
    // commands (SD-S1-002). Import also does the module-side follow-up (gauges, health, WorldGenerationComplete).
    // SimPU thread only; the caller still calls NotifyAction().
    Json::Value ExportWorldFile(const Json::Value& args);
    Json::Value ImportWorldFile(const Json::Value& args);
    // Path-accepting export beside the name-only one (C++ callers only, no console command): same bytes as
    // ExportWorldFile, written to any absolute path; optional `root` refuses paths that escape it.
    Json::Value ExportWorldFileToPath(const std::string& absolutePath, const std::string& root = std::string());

    // Path-accepting import beside the name-only one (C++ callers only): exactly ImportWorldFile for an absolute file
    // path (locked world, WorldGenerationComplete once with the new revision, all-or-nothing). A success records the
    // file stem as the terrain baked id.
    Json::Value ImportWorldFileFromPath(const std::string& absolutePath);
    // As ImportWorldFileFromPath for an already-parsed `.wld.json` document (what the real bundle loader hands the
    // terrain participant). Same locked / publish-once / all-or-nothing behaviour; records NO baked id.
    Json::Value ImportWorldFileFromDocument(const Json::Value& document);

    // Off-thread form of ImportWorldFileFromDocument (the bundle loader's terrain step). The parse, validation and content
    // hash run on a worker into a plain result; DoUpdate adopts it in one cheap step on SimPU (locked world, published once,
    // all-or-nothing, same hash as the synchronous path). Refusals the synchronous import makes first (busy run, rules not
    // loaded) are returned at once as {success:false, error}. Success is {success:true, pending:true} and the world arrives
    // on a later DoUpdate; a failure then lands in ImportFailureText() (empty otherwise) and IsImportPending() turns false.
    // With no job pool (CanImportAsync() false), or one that refuses the job, the import runs inline and the reply is the
    // synchronous one (no "pending"). `document` is read by the worker: it must stay alive and unchanged until
    // IsImportPending() is false or SettleImport() has returned. SimPU thread only.
    Json::Value BeginImportWorldFromDocument(const Json::Value& document);
    bool CanImportAsync() const;
    bool IsImportPending() const { return mImportJob != nullptr; }
    // The message a failed async import became (the terrain participant's refusal text); cleared by ClearImportFailure.
    const std::string& ImportFailureText() const { return mImportFailureText; }
    void ClearImportFailure() { mImportFailureText.clear(); }
    // Blocks until a running import job has finished and drops its result (stage change / shutdown only).
    void SettleImport();
    // The refusal text of a failed document import, shared by the sync and async paths.
    static std::string DocumentImportFailureText(const std::string& why);
    // Test seam: the async import goes to this submitter instead of the JobSystemService (true = accepted and will run
    // exactly once on another thread; false = refused, the function must not have run).
    typedef std::function<bool(std::function<void()>)> ImportJobSubmitter;
    void SetImportJobSubmitter(ImportJobSubmitter submitter) { mImportSubmitter = std::move(submitter); }

    // Asset-bundle participants (HexWorldAssetBundleModule finds this module by name): the "terrain" kind is the
    // TerrainParticipant owned here, returned by reference; any other kind is null.
    Draoi::HexWorld::AssetBundle::IWorldAssetParticipant* GetParticipant(Dia::Core::StringCRC kind) override;

    // Baked-terrain record for the save path: the id a Bake / path import gave the CURRENT world, empty once the world
    // has changed since (any regenerate, edit or other import bumps the session revision). SimPU thread only.
    std::string GetTerrainBakedId() const { return (!mTerrainBakedId.empty() && mSession.Revision() == mTerrainBakedRevision) ? mTerrainBakedId : std::string(); }
    // Records `id` as the baked id of the current world (the baker calls it after a successful write).
    void MarkTerrainBaked(const std::string& id) { mTerrainBakedId = id; mTerrainBakedRevision = mSession.Revision(); }

    // Content hash (16 lower-case hex) of the current world's `.wld.json` document, as ExportWorldFile would write it:
    // hashes the parsed document (Draoi::HexWorld::AssetBundle::WorldContentHash), so it is independent of file
    // formatting and location. Empty when no world exists or it cannot be serialised. SimPU thread only.
    std::string GetWorldContentHash() const;

    // cow.worldgen.validate: with no "file" the current world is validated (session Validate; refuses when none exists).
    // With "file" (absolute .wld.json path, optional "root" the path must stay under) that file is validated instead
    // (session ValidateFile): the loaded world, its revision and the kept evidence are untouched. On a validated file the
    // reply carries "file" (relative to root, or the file name) and the result is passed to the validated-flag receiver
    // (HexWorldAssetBundleModule, or the one set below) as (file, ok). A file that does not load notifies nothing.
    Json::Value ValidateWorld(const Json::Value& args);
    // Overrides the receiver of file-validate results (tests, hosts without the bundle module). nullptr restores the
    // default, the HexWorldAssetBundleModule in the same processing unit; with neither present nothing is notified.
    void SetWorldValidatedReceiver(IWorldValidatedReceiver* receiver) { mValidatedReceiverOverride = receiver; }

    // Report of the last finished Regenerate (retry attempts, outcome, evidence); nullptr before the first. SimPU only.
    const Draoi::HexWorld::GenerationReport* GetLastReport() const { return mSession.LastReport(); }
    uint32_t GetReportRevision() const { return mSession.ReportRevision(); }

    // Terrain rules sidecar (a Dia parameter file, catalogue alias json.terrain_rules_schema). Where it comes from:
    //   - SetRulesSidecarText (a host supplied the text; tests): always wins.
    //   - config key "rules_sidecar_alias" (production): the PathStore alias the catalogue registers for the asset
    //     (SimPU read, user-approved exception to the no-statics rule 2026-11-20, precedent Scene2DModule). Aliases are
    //     registered by AssetServiceModule::DoStart, after OnConfigure, so the load and the rest of the config
    //     (seed / size / preset / regenerate_on_start) are deferred to this module's DoStart. An unregistered alias or
    //     unreadable file fails (Error log, health Failing naming the alias, "rules_not_loaded"); there is NO fallback
    //     to the default path when an alias was configured.
    //   - neither: kDefaultRulesSidecarPath (the test / dev default), read at the start of OnConfigure.
    // A failure logs an Error, puts health in Failing once DoStart runs, and every generation entry point of the
    // session refuses with "rules_not_loaded". There is no compiled fallback.
    static constexpr const char* kDefaultRulesSidecarPath = "assets/global/misc/terrain_rules.schema.json";
    void SetRulesSidecarText(const std::string& text) { mRulesSidecarText = text; mRulesSidecarTextSet = true; }
    // Drops an injected text so the path (or alias) is the source again. The params reload / save_defaults read and
    // write that same source: an injected text lives in memory (save_defaults updates it), otherwise the one resolved
    // file (the module cannot tell a source asset tree copy from a deployed copy, so it edits the file it loaded).
    void ClearRulesSidecarText() { mRulesSidecarText.clear(); mRulesSidecarTextSet = false; }
    const std::string& GetRulesSidecarText() const { return mRulesSidecarText; }
    void SetRulesSidecarPath(const std::string& path) { mRulesSidecarPath = path; }
    const std::string& GetRulesSidecarPath() const { return mRulesSidecarPath; }
    // Loads the sidecar into the session now, once (OnConfigure and DoStart call it too; later calls are no-ops).
    void LoadRulesSidecar();
    bool AreRulesLoaded() const { return mSession.RulesLoaded(); }
    // The first load failure (empty when the rules loaded): ParamError key and reason.
    const std::string& GetRulesErrorKey() const { return mRulesErrorKey; }
    const std::string& GetRulesErrorReason() const { return mRulesErrorReason; }

    // Biome registry (spec biome-registry.md, Ownership): owned here, loaded once in DoStart, immutable afterwards (no
    // reload). Where the JSON comes from (first match wins):
    //   - SetBiomesText (a host supplied the text; tests),
    //   - SetBiomesPath (a plain file path; tests / dev),
    //   - otherwise the catalogue alias kBiomesAlias ("json.biomes") resolved through PathStore (same user-approved
    //     read as the rules sidecar; aliases are registered before DoStart).
    // A failure logs an Error, puts health in Failing naming the field ("biomes_load_failed:<field>"), and every
    // generation entry point of the session refuses with "biomes_not_loaded".
    static constexpr const char* kBiomesAlias = "json.biomes";
    void SetBiomesText(const std::string& text) { mBiomesText = text; mBiomesTextSet = true; }
    void SetBiomesPath(const std::string& path) { mBiomesPath = path; }
    // Stratum table (strata.json + sidecar strata.schema.json), loaded before the biomes (which resolve stratum names
    // against it). Sources, first match: SetStrataText (tests), SetStrataPath (the sidecar is read from the same
    // directory), the directory of SetBiomesPath, else the catalogue aliases kStrataAlias / kStrataSidecarAlias.
    static constexpr const char* kStrataAlias = "json.strata";
    static constexpr const char* kStrataSidecarAlias = "json.strata_schema";
    void SetStrataText(const std::string& strata, const std::string& sidecar) { mStrataText = strata; mStrataSidecarText = sidecar; mStrataTextSet = true; }
    void SetStrataPath(const std::string& path) { mStrataPath = path; }
    // Guarantee spec (guarantees.json + sidecar guarantees.schema.json), loaded after the strata (entries name strata) and
    // installed into the session. Sources, first match: SetGuaranteesText (tests), SetGuaranteesPath (sidecar from the
    // same directory), guarantees.json beside the biomes path when it exists, the catalogue aliases kGuaranteesAlias /
    // kGuaranteesSidecarAlias when registered. With no source the spec stays empty (only registry guarantees and the
    // layout validate). A source that cannot be read or parsed fails like the strata: field "guarantees.<entry>".
    static constexpr const char* kGuaranteesAlias = "json.guarantees";
    static constexpr const char* kGuaranteesSidecarAlias = "json.guarantees_schema";
    void SetGuaranteesText(const std::string& text, const std::string& sidecar) { mGuaranteesText = text; mGuaranteesSidecarText = sidecar; mGuaranteesTextSet = true; }
    void SetGuaranteesPath(const std::string& path) { mGuaranteesPath = path; }
    const Draoi::HexWorld::BiomeRegistry& GetBiomeRegistry() const { return *mBiomes; }
    // Per-cell fields of the committed world (terrain.*, biome.index, biome.tag.<tag>; spec worldsim-kit section 4, AC 10b).
    // Cleared and re-registered by the Draoi contributions each time a world is published (WorldGenerationComplete),
    // so the readers always see the session's committed state. SimPU thread only.
    Draoi::HexWorld::WorldCellFields& GetCellFields() { return mCellFields; }
    // True exactly while the session is generating (a Regenerate in flight): the world the fields read is being rebuilt,
    // so GetCellFields() reads assert in Debug (AC 10b). Refreshed each update right after the session ticks.
    bool AreCellFieldReadsForbidden() const { return mCellFieldReadsForbidden; }
    bool AreBiomesLoaded() const { return mBiomesLoaded; }
    // The first biome load failure (empty when loaded): RegistryError field, id, row and reason / the read failure.
    const std::string& GetBiomesErrorField() const { return mBiomesErrorField; }
    const std::string& GetBiomesErrorReason() const { return mBiomesErrorReason; }

    // The bound terrain-rules ParameterFile behind cow.worldgen.params (null only before construction finishes; it is
    // loaded once the rules sidecar loaded: IsLoaded()). Read-only, SimPU thread only.
    const Dia::Attribute::ParameterFile* GetParamFile() const { return mParamFile.get(); }

    const WorldGenerationHealthReporter& GetHealthReporter() const { return mHealth; }
    bool IsHealthRegistered() const { return mHealthRegistered; }

    // True once the cow.worldgen.* terrain-slice commands are registered with the SimQueryHostModule
    // (false when no SimQueryHostModule is wired, or before DoStart / after DoStop).
    bool CommandsRegistered() const { return mCommandsRegistered; }
    // Registers the 18 commands/queries on 'host' all-or-nothing through SimCommandSet (a failure rolls back by kind).
    // 'host' must outlive the registration (UnregisterCommands or destruction removes the names). SimPU thread only.
    bool RegisterCommandsOn(Debug::ISimCommandHost& host);
    void UnregisterCommands();

    // Default writable worlds directory (PD-009: generated output lives under Cluiche/out/<AppName>/).
    static constexpr const char* kDefaultOutWorldsDir = "Cluiche/out/CoW/worlds";
    const std::string& GetOutWorldsDirectory() const { return mOutWorldsDir; }

    // Every command and query this module registers, with its full dotted name.
    static constexpr const char* kCommandNames[] = {
        "cow.worldgen.set", "cow.worldgen.set_size", "cow.worldgen.regenerate",
        "cow.worldgen.preset.load", "cow.worldgen.preset.save",
        "cow.worldgen.params", "cow.worldgen.status", "cow.worldgen.presets",
        "cow.worldgen.layers", "cow.worldgen.cell", "cow.worldgen.regions", "cow.worldgen.sites",
        "cow.worldgen.report", "cow.worldgen.export", "cow.worldgen.import", "cow.worldgen.cancel",
        "cow.worldgen.validate", "cow.worldgen.worlds" };
    static constexpr unsigned kCommandCount = sizeof(kCommandNames) / sizeof(kCommandNames[0]);

protected:
    void OnConfigure(const char* configJson) override;
    void OnConnectStreams(Dia::ApplicationFlow::Application& app) override;
    // Launch preset (Stage Catalogue F2): applies seed, size and preset from the override over the manifest config.
    void OnStageLaunch(const char* overridesJson) override;
    Dia::ApplicationFlow::StartResult DoStart() override;
    void DoUpdate(const Dia::SimTime::SimTimeContext& ctx) override;
    Dia::ApplicationFlow::StopResult DoStop() override;

private:
    void ApplySeedAndSize(const Json::Value& root);
    // The config body of OnConfigure (loads the rules first); deferred to DoStart when the rules come from an alias.
    void ApplyConfig(const char* configJson);
    void ReportRulesFailure();
    bool LoadStrata(Draoi::HexWorld::StratumTable& strata);
    bool LoadGuarantees(const Draoi::HexWorld::StratumTable& strata);
    void LoadBiomes();
    void ReportBiomesFailure();
    void ApplyHandoffPreset();
    // Clear + re-register the Draoi biome and terrain field contributions (the S-1 half of the cell-field registry).
    void RebuildCellFields();
    void RegisterCommands();
    // World hand-off failure: Error log, Failing health, automatic generation suppressed (mHandoffError holds the reason).
    void ReportHandoffFailure();
    // World hand-off, world_file form: imports the named file once (all-or-nothing, opens locked) and announces it.
    void ApplyHandoffWorldFile();
    // A Regenerate finished (any outcome): retry events, the failure event, counters, health. A cancel is not a health failure.
    void OnRetryRunFinished();
    // A world was imported from a file: gauges, health and the WorldGenerationComplete notification (the world changed).
    void OnWorldImported();
    // DoUpdate: adopts a finished async import (or reports its failure). True while one is still running.
    bool PollImport();
    bool SubmitImportJob(std::function<void()> job);
    // Logs the outcome of an export or import command reply (Info on success with each warning, Warning on failure).
    void LogWorldFileReply(const char* action, const Json::Value& reply) const;

    struct AsyncImport;
    std::shared_ptr<AsyncImport> mImportJob;
    std::string mImportFailureText;
    ImportJobSubmitter mImportSubmitter;
    Dia::ApplicationFlow::ServiceStreamReader<Dia::Threading::JobSystem> mJobsReader{this, "JobSystemService"};
    Draoi::HexWorld::WorldGenSession mSession;
    mutable std::string mContentHashCache;       // GetWorldContentHash result for mContentHashRevision
    mutable uint32_t mContentHashRevision = 0;
    TerrainParticipant mTerrainParticipant{*this};
    std::string mTerrainBakedId;
    uint32_t    mTerrainBakedRevision = 0;
    Draoi::HexWorld::TerrainFieldSource mTerrainSource{mSession};   // readers point into the session (fixed address)
    Draoi::HexWorld::WorldCellFields mCellFields;
    // Plain bool (the Draoi flag is a const bool*): generation steps run on this module's thread inside Tick, never on a worker.
    bool mCellFieldReadsForbidden = false;
    Draoi::HexWorld::SiteRegistry mSiteRegistry;
    Draoi::HexWorld::StrataAssignerRegistry mStrataAssigners;
#ifdef DIA_DEBUG
    Draoi::HexWorld::SharedWorldHexGrid mHexGrid;
#endif
    int  mGenerationHolds = 0;
    bool mStartDeferral = true;      // skip the first DoUpdate: dependants started in the same pass have registered by then
    std::string mRulesSidecarPath = kDefaultRulesSidecarPath;
    std::string mRulesSidecarText;
    bool mRulesSidecarTextSet = false;
    bool mRulesAttempted = false;
    std::string mRulesSidecarAlias;   // "rules_sidecar_alias": resolved through PathStore when given
    bool mRulesAliasGiven = false;
    bool mConfigDeferred = false;     // OnConfigure waited for the alias; DoStart applies mConfigPending
    std::string mConfigPending;
    std::string mPendingLaunchOverrides;
    std::string mRulesErrorKey;
    std::string mRulesErrorReason;
    std::unique_ptr<Draoi::HexWorld::BiomeRegistry> mBiomes;
    std::unique_ptr<Draoi::HexWorld::BiomeFieldSource> mBiomeSource;
    std::string mStrataText;
    std::string mStrataSidecarText;
    bool mStrataTextSet = false;
    std::string mStrataPath;
    std::string mGuaranteesText;
    std::string mGuaranteesSidecarText;
    bool mGuaranteesTextSet = false;
    std::string mGuaranteesPath;
    std::string mBiomesText;
    bool mBiomesTextSet = false;
    std::string mBiomesPath;
    bool mBiomesLoaded = false;
    std::string mBiomesErrorField;
    std::string mBiomesErrorReason;
    std::string mPresetsDir = "Cluiche/Assets/CoW/Global/WorldGen/Presets";
    std::string mOutPresetsDir = "Cluiche/out/CoW/presets";
    std::string mWorldsDir;                                        // read-only deployed worlds (none by default)
    std::string mOutWorldsDir = kDefaultOutWorldsDir;              // PD-009: exports land here
    bool mAutoGenerate = true;
    bool mActionSeen = false;
    // World hand-off, read from the module config (see OnConfigure): at most one source.
    std::string mHandoffPreset;       // "preset": applied at the end of OnConfigure
    std::string mHandoffWorldFile;    // "world_file": imported in DoStart
    std::string mHandoffError;        // why the hand-off failed; empty if it did not
    bool mHandoffFailed = false;      // automatic generation is suppressed until an explicit action
    bool mPublishFailed = false;
    uint32_t mPublishedReportRevision = 0;   // last report revision this module has handled
    bool mGenerationUnsatisfiable = false;   // the last Regenerate ended in a failure that is not a cancel (unsatisfiable, timeout, error)

    Dia::ApplicationFlow::ModuleRef<Cluiche::AppFlow::MessageBusHostModule> mBus{this};
    Dia::ApplicationFlow::ModuleRef<RandomStreamModule> mRandom{this};
    // Optional: the cow.worldgen.* commands are sim-hosted, so they exist only when this module is wired.
    Dia::ApplicationFlow::ModuleRef<Cluiche::AppFlow::SimQueryHostModule> mSimQueryHost{this};
    // Optional: where a file validate reports its result (the catalogue's `validated` flag). Absent means no notification.
    Dia::ApplicationFlow::ModuleRef<HexWorldAssetBundleModule> mAssetBundle{this, Dia::Core::StringCRC("HexWorldAssetBundleModule")};   // the type id (incomplete type here)
    IWorldValidatedReceiver* mValidatedReceiverOverride = nullptr;

    bool mCommandsRegistered = false;
    std::unique_ptr<Debug::ISimCommandHost> mHostAdapter;   // declared before the set: outlives its destructor's unregister
    Debug::SimCommandSet mCommandSet;

    // cow.worldgen.params (worldsim-kit task 32): ParamCommandHelper over a module-owned ParameterFile loaded from the
    // same rules sidecar text the session loaded. S-1 has no Capture, so a `set` waits in mPendingParams and is applied
    // to the file (helper.ApplyMutation) at the start of the next generation step. effectiveDay reports the next world
    // revision (Revision() + 1). The session keeps its own copy of the rules; see ApplyPendingParams.
    static const size_t kMaxPendingParams = 64;
    void CreateParamHelper();
    void BuildParamHelper(const std::string& sidecarText);
    void ApplyPendingParams();
    bool ReadRulesSidecar(std::string& text, std::string& path, std::string& error);
    bool WriteRulesSidecar(const std::string& text);
    // Source-asset twin of a (possibly deployed) sidecar path, or empty when no source tree / no unique match / same file.
    static std::string FindSourceSidecar(const std::string& loadedPath);
    std::unique_ptr<Dia::Attribute::ParameterFile> mParamFile;
    std::unique_ptr<Debug::ParamCommandHelper> mParamHelper;
    std::unique_ptr<std::vector<Debug::ParamMutation>> mPendingParams;
    std::string mParamSidecarText;

    WorldGenerationHealthReporter mHealth;
    bool mHealthRegistered = false;

    Dia::Observation::Metric::Counter* mGenerationsCounter = nullptr;
    Dia::Observation::Metric::Counter* mPublishDroppedCounter = nullptr;
    Dia::Observation::Metric::Counter* mAttemptsCounter = nullptr;
    Dia::Observation::Metric::Counter* mUnsatisfiableCounter = nullptr;
    Dia::Observation::Metric::Counter* mTimeoutsCounter = nullptr;
    Dia::Observation::Metric::Counter* mErrorsCounter = nullptr;
    Dia::Observation::Metric::Counter* mCancelsCounter = nullptr;
    Dia::Observation::Metric::Gauge*   mLastMsGauge = nullptr;
    Dia::Observation::Metric::Gauge*   mRevisionGauge = nullptr;
};

} // namespace CoW
