// The shared `viewer` section of the CoW debug-panel.html renders the REAL cell-layer viewer UI (picker with groups, legend, overlays,
// selection, inspector), not the generic key/value dump (which printed ", , , ," for arrays of objects).
// Fixture: fixtures/worldgen_viewer_state.json is the real CellLayerViewerDomain state of the shipped terrain view, produced by the
// gtest WorldGenViewHost.ViewerDomainStateOfTheShippedTerrainViewMatchesTheVitestFixture (DIA_UPDATE_GOLDEN=1 rewrites it).
// NOTE: runs in jsdom, not Ultralight's JavaScriptCore: proves page logic only.
import { describe, it, expect, beforeEach, afterEach, vi } from "vitest";
import fs from "node:fs";
import path from "node:path";
import { fileURLToPath } from "node:url";
import { loadPanel as loadPanelFile, type Panel } from "./loadPanel";

const here = path.dirname(fileURLToPath(import.meta.url));
const COW_PAGE = path.resolve(here, "../../../../../Assets/CoW/Global/Presentation/UI/debug-panel.html");
const GOLDEN_DIR = path.resolve(here, "../../../../../../Dia/Tests/Contracts/debugpanel");
const loadPanel = (): Panel => loadPanelFile(process.env.COW_PANEL_HTML_OVERRIDE || COW_PAGE);
const readJson = (file: string): any => JSON.parse(fs.readFileSync(file, "utf-8"));

const NAME = "Cell Layers";
const real = (): any => readJson(path.join(here, "fixtures", "worldgen_viewer_state.json"))[NAME];
const goldenLegend = (): any => readJson(path.join(GOLDEN_DIR, "domain_states_celllayers.json"))[NAME].legend;

let p: Panel;
beforeEach(() => {
  vi.useFakeTimers();
  p = loadPanel();
});
afterEach(() => {
  p.close();
  vi.useRealTimers();
});

const sections = (extra: any[] = []) => ({
  sections: [{ key: "viewer", name: "HexWorld Viewer", state: { source: "celllayers" }, contributions: [] }, ...extra],
  descriptors: [],
});
const push = (state: any) => p.win.updateDomainState({ [NAME]: state });
const section = () => p.doc.querySelector('.sx[data-sx="viewer"]') as HTMLElement;
const body = () => section().querySelector(".sx-body") as HTMLElement;
const item = (id: string) => body().querySelector(`.layer-item[data-layer="${id}"]`) as HTMLElement;
const overlay = (id: string) => body().querySelector(`.layer-item[data-overlay="${id}"]`) as HTMLElement;
const commands = () => p.calls.filter((c) => c[0] === "command");
const txt = (el: Element | null) => el?.textContent ?? "";

describe("viewer section renders the viewer card UI from the real terrain view state", () => {
  beforeEach(() => {
    push(real());
    p.win.updateSections(sections());
  });

  it("has no run of commas anywhere in the section", () => {
    expect(body().textContent).not.toMatch(/(, ){2,}|,\s*,/);
    expect(txt(section())).not.toMatch(/(, ){2,}|,\s*,/);
  });

  it("does not fall back to the generic key/value dump", () => {
    expect(body().querySelector(".sx-kv")).toBeNull();
    expect(body().querySelector('[data-role="cell-layer-viewer"]')).not.toBeNull();
  });

  it("lists the layer picker under its groups, one row per layer", () => {
    const s = real();
    const groupNames = Array.from(body().querySelectorAll(".layer-group[data-group]")).map((g) => g.getAttribute("data-group"));
    for (const g of s.groups) expect(groupNames).toContain(g.name);
    expect(groupNames).toContain("Overlays");
    for (const g of s.groups) {
      const grp = body().querySelector(`.layer-group[data-group="${g.name}"]`) as HTMLElement;
      for (const id of g.layers) {
        const layer = s.layers.find((l: any) => l.id === id);
        const row = grp.querySelector(`.layer-item[data-layer="${id}"]`) as HTMLElement;
        expect(row, `${g.name}/${id}`).not.toBeNull();
        expect(txt(row.querySelector(".layer-label"))).toBe(layer.label);
      }
    }
    expect(body().querySelectorAll(".layer-item[data-layer]").length).toBe(s.layers.length);
  });

  it("marks the active base layer and shows it in the section summary", () => {
    expect(item("worldgen.relief").querySelector(".layer-radio")!.classList.contains("active")).toBe(true);
    expect(item("worldgen.elevation").querySelector(".layer-radio")!.classList.contains("active")).toBe(false);
    expect(txt(section().querySelector(".sx-sum"))).toBe("base: worldgen.relief");
  });

  it("clicking a layer sends the base command to the viewer domain id", () => {
    p.click(item("worldgen.elevation"));
    expect(commands().pop()).toEqual(["command", "celllayers", "base", JSON.stringify({ id: "worldgen.elevation" })]);
  });

  it("renders every overlay as a toggle and clicking one sends toggle", () => {
    const s = real();
    expect(s.overlays.length).toBeGreaterThan(0);
    for (const o of s.overlays) expect(txt(overlay(o.id).querySelector(".layer-label"))).toBe(o.label);
    p.click(overlay("rivers"));
    expect(commands().pop()).toEqual(["command", "celllayers", "toggle", JSON.stringify({ drawer: "rivers" })]);
  });

  it("follows a layer change in place: radio moves, summary updates, DOM is kept", () => {
    const rootBefore = body().querySelector('[data-role="cell-layer-viewer"]');
    const s = real();
    for (const l of s.layers) l.selected = l.id === "worldgen.elevation";
    s.activeBase = "worldgen.elevation";
    push(s);
    expect(item("worldgen.elevation").querySelector(".layer-radio")!.classList.contains("active")).toBe(true);
    expect(item("worldgen.relief").querySelector(".layer-radio")!.classList.contains("active")).toBe(false);
    expect(txt(section().querySelector(".sx-sum"))).toBe("base: worldgen.elevation");
    expect(body().querySelector('[data-role="cell-layer-viewer"]')).toBe(rootBefore);
  });

  it("keeps the viewer DOM when another section's text changes", () => {
    const rootBefore = body().querySelector('[data-role="cell-layer-viewer"]');
    p.win.updateSections(sections([{ key: "health", name: "Health", state: { step_ms: 3 }, contributions: [] }]));
    p.win.updateSections(sections([{ key: "health", name: "Health", state: { step_ms: 4 }, contributions: [] }]));
    expect(body().querySelector('[data-role="cell-layer-viewer"]')).toBe(rootBefore);
    expect(item("worldgen.relief")).not.toBeNull();
  });
});

describe("viewer section with schema labels and a legend", () => {
  it("shows layer labels and the legend of the active layer", () => {
    const s = real();
    const relief = s.layers.find((l: any) => l.id === "worldgen.relief");
    const elev = s.layers.find((l: any) => l.id === "worldgen.elevation");
    relief.label = "Relief";
    elev.label = "Elevation";
    s.legend = goldenLegend();
    push(s);
    p.win.updateSections(sections());
    const terrain = body().querySelector('.layer-group[data-group="Terrain"]') as HTMLElement;
    expect(txt(terrain.querySelector('[data-layer="worldgen.relief"] .layer-label'))).toBe("Relief");
    expect(txt(terrain.querySelector('[data-layer="worldgen.elevation"] .layer-label'))).toBe("Elevation");
    expect(txt(body().querySelector('[data-role="legend-title"]'))).toBe("LEGEND: RELIEF");
    expect(body().querySelector('[data-role="legend"] .legend-strip')).not.toBeNull();
    expect(txt(section().querySelector(".sx-sum"))).toBe("base: Relief");
  });
});

describe("generic section dump", () => {
  it("prints arrays of objects as a count, never as a run of commas", () => {
    p.win.updateSections({
      sections: [{ key: "misc", name: "Misc", state: { drawers: [{ a: 1 }, { a: 2 }, { a: 3 }], one: [{ a: 1 }], tags: ["x", "y"], n: 5 }, contributions: [] }],
      descriptors: [],
    });
    const el = p.doc.querySelector('.sx[data-sx="misc"]') as HTMLElement;
    const values = Array.from(el.querySelectorAll(".sx-v")).map((v) => v.textContent);
    expect(values).toEqual(["3 items", "1 item", "x, y", "5"]);
    expect(el.textContent).not.toMatch(/(, ){2,}|,\s*,/);
  });

  it("a viewer-source section whose domain is not a viewer keeps the generic dump", () => {
    p.win.updateDomainState({ Other: { _displayName: "Other", _id: "other", drawers: [], stats: { a: 1 } } });
    p.win.updateSections({ sections: [{ key: "viewer", name: "V", state: { source: "other" }, contributions: [] }], descriptors: [] });
    expect(section().querySelector(".sx-kv")).not.toBeNull();
  });
});
