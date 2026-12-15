#include <World/Hydrology/Debug/HydroFindQueries.h>

#include <World/Hydrology/Debug/ExplainHydroCell.h>
#include <World/Hydrology/Debug/WaterByStore.h>

#include <DiaGeometry2D/Grid/HexTopology.h>
#include <DiaPathfinding/GridSearch.h>
#include <DiaPathfinding/HexNeighbours.h>
#include <DraoiHexWorldHydrology/BasinCurve.h>
#include <DraoiHexWorldHydrology/HydrologyDerive.h>

#include <algorithm>
#include <vector>

namespace CoW {
namespace Hydrology {

namespace HH = Draoi::HexWorld::Hydrology;

namespace {

size_t JsonBytes(const Json::Value& v) { return Json::FastWriter().write(v).size(); }

Json::Value UInt(uint32_t v) { return Json::Value(static_cast<Json::UInt>(v)); }

bool Ready(const HH::HydrologySimulation& sim, Json::Value& err)
{
    if (sim.IsInitialised()) { return true; }
    err = HydroQueryError("simulation", "no committed hydrology state yet (world not ready)");
    return false;
}

Json::Value SuccessReply()
{
    Json::Value r(Json::objectValue);
    r["success"] = true;
    return r;
}

// One basin's fields. `detail` adds the extras.
Json::Value BasinEntry(const HH::HydrologySimulation& sim, const HH::HydrologyParameters& params, uint32_t id, bool detail)
{
    const HH::HydrologyTerrain& t = sim.Terrain();
    const HH::BasinRecord& rec = t.basins[sim.WorkingBasins()[id]];
    HH::BasinCurve curve;
    curve.Build(t, rec, params.basinDepthScale);
    const float capacity = curve.Capacity();
    const float volume = sim.Basins().volume[id];

    Json::Value b(Json::objectValue);
    b["id"] = UInt(id);
    b["level"] = static_cast<double>(sim.Basins().level[id]);
    b["volume"] = static_cast<double>(volume);
    b["capacity"] = static_cast<double>(capacity);
    b["percentOfSpill"] = capacity > 0.0f ? static_cast<double>(100.0f * volume / capacity) : 0.0;
    b["spillCell"] = UInt(rec.spillCell);
    b["isLake"] = rec.isLake != 0;
    b["inundatedCells"] = UInt(sim.InundatedCounts()[id]);
    if (detail)
    {
        b["iceFraction"] = static_cast<double>(sim.Basins().iceFraction[id]);
        b["footprintCells"] = UInt(rec.cellCount);
        b["spillHeight"] = static_cast<double>(curve.SpillHeight());
        b["lowestBed"] = static_cast<double>(curve.LowestBed());
        b["pitCell"] = UInt(sim.BasinPitCells()[id]);
    }
    return b;
}

struct CellSet
{
    uint32_t size = 0;
    uint32_t anchor = 0;
    float    peakRatio = 0.0f;
};

// Connected sets (hex adjacency) of cells where `member(cell)` holds, with at least `minSize` cells. The anchor is the
// highest-ratio cell (ties: lowest index) when `ratio` is given, else the lowest index. Largest first, ties lowest anchor.
template <class Member>
void FindSets(const HH::HydrologyTerrain& t, Member member, const float* ratio, uint32_t minSize, std::vector<CellSet>& out)
{
    const uint32_t n = static_cast<uint32_t>(t.width) * t.height;
    Dia::Geometry2D::HexTopology topo(static_cast<int>(t.width), static_cast<int>(t.height));
    std::vector<uint32_t> label(n), sizes(n);
    Dia::Pathfinding::GridSearchScratch scratch;
    Dia::Pathfinding::HexNeighbours graph(topo);
    const uint32_t regions = Dia::Pathfinding::ConnectedComponents(graph, member, label.data(), sizes.data(), scratch);
    std::vector<CellSet> sets(regions);
    std::vector<uint8_t> seen(regions, 0);
    for (uint32_t c = 0; c < n; ++c)
    {
        const uint32_t r = label[c];
        if (r == Dia::Pathfinding::kUnreached) { continue; }
        CellSet& s = sets[r];
        const float v = ratio ? ratio[c] : 0.0f;
        if (!seen[r]) { seen[r] = 1; s.size = sizes[r]; s.anchor = c; s.peakRatio = v; }
        else if (ratio && v > s.peakRatio) { s.anchor = c; s.peakRatio = v; }
    }
    out.clear();
    for (uint32_t r = 0; r < regions; ++r)
        if (seen[r] && sets[r].size >= (minSize == 0 ? 1 : minSize)) { out.push_back(sets[r]); }
    std::sort(out.begin(), out.end(), [](const CellSet& a, const CellSet& b) {
        return a.size != b.size ? a.size > b.size : a.anchor < b.anchor;
    });
}

// Adds the list, applies the limit and flags truncation.
void FinishList(Json::Value& reply, const char* key, Json::Value& list, uint32_t total, uint32_t limit)
{
    reply["count"] = UInt(total);
    reply["limit"] = UInt(limit);
    if (total > limit) { reply["truncated"] = true; }
    reply[key] = list;
}

}  // namespace

Json::Value HydroQueryError(const char* field, const char* message)
{
    Json::Value r(Json::objectValue);
    r["success"] = false;
    r["error"] = std::string(field) + ": " + message;
    r["field"] = field;
    return r;
}

Json::Value BuildStateReply(const HH::HydrologySimulation& sim, const HH::HydrologyParameters& params, const HydrologyCommand& cmd,
                            const HydroStateInputs& inputs)
{
    Json::Value err;
    if (!Ready(sim, err)) { return err; }

    if (cmd.hasCell)
    {
        const HydroCellExplanation e = ExplainHydroCell(sim, params, cmd.cell);
        if (!e.valid) { return HydroQueryError("cell", "out of range"); }
        Json::Value r = SuccessReply();
        r["cell"] = UInt(cmd.cell);
        r["passability"] = UInt(static_cast<uint32_t>(e.passability));
        r["passabilityReason"] = PassabilityReasonText(e.passabilityReason);
        Json::Value rows(Json::arrayValue);
        for (uint32_t i = 0; i < e.rowCount; ++i)
        {
            Json::Value row(Json::objectValue);
            row["label"] = e.rows[i].label;
            row["text"] = e.rows[i].text;
            rows.append(row);
        }
        r["rows"] = rows;
        return r;
    }

    const WaterByStore w = WaterByStore::FromTotals(sim.LastTotals());
    Json::Value r = SuccessReply();
    r["week"] = static_cast<Json::UInt64>(sim.CommittedWeek());
    r["cellCount"] = UInt(sim.Fields().CellCount());
    r["basinCount"] = UInt(sim.WorkingBasins().Size());
    r["droppedBasins"] = UInt(sim.DroppedBasinCount());
    r["basinsFromLakesOnly"] = sim.Terrain().basinsFromLakesOnly;
    r["inputSource"] = inputs.inputSource ? inputs.inputSource : "";
    r["parameterSource"] = inputs.parameterSource ? inputs.parameterSource : "";
    r["error"] = w.error;
    r["largestTreeNodes"] = UInt(w.largestTreeNodes);
    r["floodedCells"] = UInt(w.floodedCells);
    r["deepCells"] = UInt(w.deepCells);
    r["glacierCells"] = UInt(w.glacierCells);

    Json::Value water(Json::objectValue);
    water["surface"] = w.surface; water["soil"] = w.soil; water["ground"] = w.ground; water["riverStore"] = w.riverStore;
    water["ice"] = w.ice; water["glacier"] = w.glacier; water["basins"] = w.basins; water["storage"] = w.storage;
    r["water"] = water;

    Json::Value flows(Json::objectValue);
    flows["in"] = w.in; flows["seaOut"] = w.seaOut; flows["etOut"] = w.etOut; flows["drawOut"] = w.drawOut;
    flows["drawUnmet"] = w.drawUnmet; flows["basinEvapOut"] = w.basinEvapOut; flows["fixedLakeMakeup"] = w.fixedLakeMakeup;
    r["flows"] = flows;
    return r;
}

Json::Value BuildBasinsReply(const HH::HydrologySimulation& sim, const HH::HydrologyParameters& params, const HydrologyCommand& cmd,
                             uint32_t byteBudget)
{
    Json::Value err;
    if (!Ready(sim, err)) { return err; }
    const uint32_t count = sim.WorkingBasins().Size();

    if (cmd.hasBasin)
    {
        if (cmd.basin >= count) { return HydroQueryError("id", "unknown basin id"); }
        Json::Value r = SuccessReply();
        r["basin"] = BasinEntry(sim, params, cmd.basin, true);
        return r;
    }

    Json::Value r = SuccessReply();
    r["count"] = UInt(count);
    r["from"] = UInt(cmd.cursor);
    Json::Value list(Json::arrayValue);
    size_t used = 0;
    uint32_t i = cmd.cursor;
    const uint32_t limit = cmd.limit == 0 ? 1 : cmd.limit;
    for (; i < count && list.size() < limit; ++i)
    {
        Json::Value entry = BasinEntry(sim, params, i, false);
        const size_t bytes = JsonBytes(entry) + 1;
        if (list.size() > 0 && used + bytes > byteBudget) { break; }   // at least one basin per page
        used += bytes;
        list.append(entry);
    }
    r["basins"] = list;
    if (i < count)
    {
        Json::Value next(Json::objectValue);
        next["from"] = UInt(i);
        r["next"] = next;
    }
    return r;
}

Json::Value BuildFindReply(const HH::HydrologySimulation& sim, const HH::HydrologyParameters& params, const HydrologyCommand& cmd,
                           const HydroFindInputs& inputs)
{
    Json::Value err;
    if (!Ready(sim, err)) { return err; }
    const HH::HydrologyTerrain& t = sim.Terrain();
    const HH::HydrologyFields& f = sim.Fields();
    const uint32_t n = f.CellCount();
    const uint32_t limit = cmd.limit < kMinLimit ? kMinLimit : (cmd.limit > kMaxLimit ? kMaxLimit : cmd.limit);

    Json::Value r = SuccessReply();
    Json::Value list(Json::arrayValue);

    switch (cmd.findKind)
    {
        case HydrologyFindKind::Floods:
        {
            // Same ratio as ExplainHydroCell: riverFlow / (bankfull * max(meanFlow, min_flow)).
            std::vector<float> ratio(n, 0.0f);
            for (uint32_t c = 0; c < n; ++c)
            {
                const float threshold = params.floodBankfullFactor * std::max(f.meanFlow[c], params.floodMinFlow);
                ratio[c] = threshold > 0.0f ? f.riverFlow[c] / threshold : 0.0f;
            }
            std::vector<CellSet> sets;
            FindSets(t, [&f](uint32_t c) { return f.flooded[c] != 0; }, ratio.data(), inputs.floodMinSize, sets);
            r["kind"] = "floods";
            for (size_t i = 0; i < sets.size() && i < limit; ++i)
            {
                Json::Value e(Json::objectValue);
                e["size"] = UInt(sets[i].size);
                e["anchor"] = UInt(sets[i].anchor);
                e["peakRatio"] = static_cast<double>(sets[i].peakRatio);
                list.append(e);
            }
            FinishList(r, "floods", list, static_cast<uint32_t>(sets.size()), limit);
            break;
        }
        case HydrologyFindKind::DryRivers:
        {
            std::vector<CellSet> sets;
            FindSets(t, [&f, &params](uint32_t c) {
                return f.meanFlow[c] > params.floodMinFlow && f.riverFlow[c] < params.riverLowFlowFraction * f.meanFlow[c];
            }, nullptr, inputs.dryMinCells, sets);
            r["kind"] = "dry_rivers";
            for (size_t i = 0; i < sets.size() && i < limit; ++i)
            {
                Json::Value e(Json::objectValue);
                e["size"] = UInt(sets[i].size);
                e["anchor"] = UInt(sets[i].anchor);
                e["region"] = UInt(inputs.regionOf ? inputs.regionOf[sets[i].anchor] : 0);
                list.append(e);
            }
            FinishList(r, "dryRivers", list, static_cast<uint32_t>(sets.size()), limit);
            break;
        }
        case HydrologyFindKind::Records:
        {
            if (!inputs.records) { return HydroQueryError("kind", "records: the lake record tracker is not available"); }
            const LakeRecordTracker& tr = *inputs.records;
            uint32_t total = 0;
            r["kind"] = "records";
            for (uint32_t b = 0; b < tr.BasinCount(); ++b)
            {
                if (!tr.HasRecord(b)) { continue; }
                if (total < limit)
                {
                    Json::Value e(Json::objectValue);
                    e["basin"] = UInt(b);
                    e["high"] = static_cast<double>(tr.High(b));
                    e["low"] = static_cast<double>(tr.Low(b));
                    list.append(e);
                }
                ++total;
            }
            FinishList(r, "records", list, total, limit);
            break;
        }
        case HydrologyFindKind::Deep:
        {
            std::vector<uint32_t> basinOf(n, HH::kNoBasin);
            for (uint32_t w = 0; w < sim.WorkingBasins().Size(); ++w)
            {
                const HH::BasinRecord& rec = t.basins[sim.WorkingBasins()[w]];
                for (uint32_t k = 0; k < rec.cellCount; ++k) { basinOf[t.basinCells[rec.firstCell + k]] = w; }
            }
            uint32_t total = 0;
            r["kind"] = "deep";
            for (uint32_t c = 0; c < n; ++c)
            {
                if (f.passability[c] != static_cast<uint8_t>(HH::Passability::Deep)) { continue; }
                if (total < limit)
                {
                    const uint32_t b = basinOf[c];
                    Json::Value e(Json::objectValue);
                    e["cell"] = UInt(c);
                    e["basin"] = b == HH::kNoBasin ? Json::Value(-1) : UInt(b);
                    e["depth"] = b == HH::kNoBasin ? 0.0
                        : static_cast<double>((sim.Basins().level[b] - t.bedElevation[c]) * params.basinDepthScale);
                    list.append(e);
                }
                ++total;
            }
            FinishList(r, "deep", list, total, limit);
            break;
        }
    }
    return r;
}

}  // namespace Hydrology
}  // namespace CoW
