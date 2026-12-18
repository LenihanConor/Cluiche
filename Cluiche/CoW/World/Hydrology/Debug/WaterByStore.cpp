#include <World/Hydrology/Debug/WaterByStore.h>

namespace CoW::Hydrology {

WaterByStore WaterByStore::FromTotals(const Draoi::HexWorld::Hydrology::WaterTotals& t)
{
    WaterByStore w;
    w.surface = t.surfaceStore;
    w.soil = t.soilStore;
    w.ground = t.groundStore;
    w.riverStore = t.riverStore;
    w.ice = t.iceStore;
    w.glacier = t.glacierStore;
    w.basins = t.basinStore;
    w.storage = t.storage;
    w.in = t.in;
    w.seaOut = t.seaOut;
    w.etOut = t.etOut;
    w.drawOut = t.drawOut;
    w.drawUnmet = t.drawUnmet;
    w.basinEvapOut = t.basinEvapOut;
    w.fixedLakeMakeup = t.fixedLakeMakeup;
    w.error = t.error;
    w.floodedCells = t.floodedCells;
    w.deepCells = t.deepCells;
    w.glacierCells = t.glacierCells;
    w.largestTreeNodes = t.largestTreeNodes;
    w.largestTreeNodesKnown = true;   // WaterTotals carries it (structural, set at Initialise)
    return w;
}

} // namespace CoW::Hydrology
