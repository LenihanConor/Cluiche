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
        int   minRidgeSeparation  = 3;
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
}
