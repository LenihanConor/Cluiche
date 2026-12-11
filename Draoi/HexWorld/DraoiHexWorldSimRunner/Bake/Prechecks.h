// Bake prechecks: pure shape/wind checks a baked test world must pass. Read WorldStructure cell data only
// (never generator layers). No module, singleton, logging or exceptions: results are returned values.
#pragma once

#include <DraoiHexWorld/WorldStructure.h>

#include <DiaCore/CRC/StringCRC.h>

namespace Draoi::HexWorld::SimRunner::Bake
{
    // Stable precheck ids (exact names are part of recipe data).
    inline const Dia::Core::StringCRC kOceanPresent        {"ocean_present"};
    inline const Dia::Core::StringCRC kCoastBand           {"coast_band"};
    inline const Dia::Core::StringCRC kInteriorFarFromWater{"interior_far_from_water"};
    inline const Dia::Core::StringCRC kRidgeCrossesWind    {"ridge_crosses_wind"};
    inline const Dia::Core::StringCRC kLowlandsDownstream  {"lowlands_downstream"};

    // margin = measured - threshold: positive means headroom, negative means the shortfall. passed == (margin >= 0).
    struct PrecheckResult
    {
        Dia::Core::StringCRC id;
        bool   passed    = false;
        double measured  = 0.0;
        double threshold = 0.0;
        double margin    = 0.0;
    };

    struct Thresholds
    {
        int   minOceanCells       = 200;   // ocean_present
        int   minCoastCells       = 40;    // coast_band
        int   coastBandSteps      = 2;
        int   minInteriorCells    = 30;    // interior_far_from_water
        int   interiorMinDistance = 8;
        // Wind prechecks (ridge_crosses_wind, lowlands_downstream)
        float ridgeElevation      = 0.6f;
        int   minRidgeCells       = 6;
        float lowlandElevation    = 0.4f;
        int   minLowlandCells     = 20;
        int   lowlandSteps        = 8;
        int   minRidgeSeparation  = 3;   // reserved: not used by the current wind prechecks (kept for recipe data compatibility)
    };

    // Prevailing wind, radians counter-clockwise, 0 = east, y down.
    struct WindInput
    {
        float prevailingRadians = 0.0f;
    };

    // "Ocean" = Cell::waterSource == WaterSource::Ocean (lakes and rivers are not ocean).
    // "Water" = any waterSource != None; "land" = waterSource == None.
    PrecheckResult CheckOceanPresent(const ::Draoi::HexWorld::WorldStructure& world, const Thresholds& thresholds);
    // Land cells within coastBandSteps hex steps of any water cell.
    PrecheckResult CheckCoastBand(const ::Draoi::HexWorld::WorldStructure& world, const Thresholds& thresholds);
    // Land cells at hex distance >= interiorMinDistance from any water cell (a world with no water counts all land).
    PrecheckResult CheckInteriorFarFromWater(const ::Draoi::HexWorld::WorldStructure& world, const Thresholds& thresholds);

    // Wind prechecks. Wind direction: prevailingRadians is snapped with Weather::SnapWindDirection(angle, column of
    // the cell being stepped from), i.e. the weather's own convention (d0 NE, d1 N, d2 NW, d3 SW, d4 S, d5 SE, the
    // same indices as HexTopology::NeighbourAt; exact east/west ties alternate by column parity, giving a zigzag
    // east/west line). "Downwind" of cell c = neighbour in direction d(c); "upwind" = neighbour in (d(c)+3)%6.
    // Ridge cell = terrainFlags has TerrainFlag::Ridge AND elevation >= ridgeElevation. A crest is a hex-connected
    // component of ridge cells. A ridge cell is "crossed" when its crest has >= minRidgeCells cells AND its upwind
    // and downwind neighbours both exist, are land (waterSource None) and are not ridge cells.
    // ridge_crosses_wind: measured = crossed ridge cell count, threshold = minRidgeCells. A ridge parallel to the wind
    // crosses nothing (each cell has crest on its upwind or downwind side); a crest shorter than minRidgeCells gives 0.
    PrecheckResult CheckRidgeCrossesWind(const ::Draoi::HexWorld::WorldStructure& world, const Thresholds& thresholds, const WindInput& wind);
    // lowlands_downstream: from every crossed ridge cell walk downwind up to lowlandSteps steps (stopping at the grid
    // edge); measured = distinct land, non-ridge cells with elevation < lowlandElevation reached (water cells are
    // walked through but not counted); threshold = minLowlandCells. No crossed ridge gives 0. Upwind lowlands never count.
    PrecheckResult CheckLowlandsDownstream(const ::Draoi::HexWorld::WorldStructure& world, const Thresholds& thresholds, const WindInput& wind);

    // The single precheck table (Prechecks.cpp) backs all three lookups below.
    // Name text of a known precheck id, or nullptr when the id is not in the table.
    const char* PrecheckName(Dia::Core::StringCRC id);
    // Runs one precheck by id. An unknown id returns passed=false, the id preserved, measured 0, threshold 1 and
    // margin -1 (a marker that it can never pass); ValidateRecipe (Recipe.h) is the real guard.
    PrecheckResult RunPrecheck(Dia::Core::StringCRC id, const ::Draoi::HexWorld::WorldStructure& world, const Thresholds& thresholds, const WindInput& wind);
}
