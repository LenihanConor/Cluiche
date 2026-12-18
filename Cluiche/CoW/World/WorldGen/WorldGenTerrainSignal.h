#pragma once
#include <World/AssetBundle/BundleLoader.h>

#include <cstdint>
#include <string>

namespace CoW {

class WorldGenerationModule;

// The bundle loader's terrain step, decided by World Generation's own session (SimPU, same PU as the loader).
// Arm() is called just before the terrain participant applies the bundle's terrain; it records the world and report
// revisions then, so a world that existed before the request (or an automatic first generation still settling) never
// counts as the bundle's terrain.
//   Complete: the session is idle and the world revision moved past the armed one, with no failed run since the arm.
//   Failed:   no World Generation module, or a Regenerate since the arm ended Failed.
//   Pending:  otherwise (the loader's terrainTimeoutSeconds watchdog covers a request that never starts).
class WorldGenTerrainSignal : public ITerrainLoadSignal
{
public:
    // Null when World Generation is not active in the current stage. Not owned.
    void SetModule(WorldGenerationModule* module) { mModule = module; }
    WorldGenerationModule* Module() const { return mModule; }

    void Arm() override;
    void Settle() override;
    std::string FailureText() const override;
    Result Poll() override;
    uint32_t WorldRevision() const override;

private:
    WorldGenerationModule* mModule = nullptr;
    uint32_t mArmedRevision = 0;
    uint32_t mArmedReportRevision = 0;
};

} // namespace CoW
