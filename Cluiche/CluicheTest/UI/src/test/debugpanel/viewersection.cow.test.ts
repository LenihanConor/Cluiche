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

// ---- HexWorld Viewer mockup v4 gaps: system level of the picker, not-ready greying, LOOK block -------------------------------
// The section state (from CoW's ViewerSection) carries, next to {source}: systems [{name, ready, reason, layers[]}] and
// looks [{id, label, kind, value, enabled, note, min?, max?}]. Commands go to the section key ("viewer"), not the viewer domain.
const LOOKS = () => [
  { id: "transition_ms", label: "Week blend", kind: "float", value: 600, enabled: true, note: "", min: 0, max: 1500 },
  { id: "terrain_shade", label: "Terrain under layer", kind: "bool", value: 1, enabled: true, note: "" },
  { id: "shade_strength", label: "Terrain mix", kind: "float", value: 0.35, enabled: true, note: "", min: 0, max: 1 },
  { id: "overlay_alpha", label: "Overlay alpha", kind: "float", value: 0.85, enabled: true, note: "", min: 0.2, max: 1 },
];
const allIds = (): string[] => real().layers.map((l: any) => l.id);
const oneSystem = () => [{ name: "World Generation", ready: true, reason: "", layers: allIds() }];
const climateIds = (): string[] => real().groups.find((g: any) => g.name === "Climate").layers;
const twoSystems = (ready = false) => [
  { name: "World Generation", ready: true, reason: "", layers: allIds().filter((id) => !climateIds().includes(id)) },
  { name: "Weather", ready, reason: ready ? "" : "weather spinning up", layers: climateIds() },
];
const withSection = (state: any) => {
  push(real());
  p.win.updateSections({ sections: [{ key: "viewer", name: "HexWorld Viewer", state: { source: "celllayers", ...state }, contributions: [] }], descriptors: [] });
};
const look = (id: string) => body().querySelector(`[data-role="look"] [data-look="${id}"]`) as HTMLElement;
const slider = (id: string) => look(id).querySelector("input[type=range]") as HTMLInputElement;
const sysHead = (name: string) => body().querySelector(`.layer-system[data-system="${name}"] .sys-head`) as HTMLElement;

describe("viewer section LOOK block", () => {
  it("renders the four looks with ranges taken from the state, none from the page", () => {
    withSection({ looks: LOOKS() });
    const labels = Array.from(body().querySelectorAll('[data-role="look"] [data-look] .look-label')).map((e) => e.textContent);
    expect(labels).toEqual(["Week blend", "Terrain under layer", "Terrain mix", "Overlay alpha"]);
    expect(slider("transition_ms").min).toBe("0");
    expect(slider("transition_ms").max).toBe("1500");
    expect(slider("transition_ms").value).toBe("600");
    expect(slider("overlay_alpha").min).toBe("0.2");
    expect(slider("overlay_alpha").max).toBe("1");
    expect(look("terrain_shade").querySelector("input[type=range]")).toBeNull();
  });

  it("a different range in the state gives a different slider (no literal in the page)", () => {
    const looks = LOOKS();
    looks[0].max = 2200;
    looks[0].min = 100;
    withSection({ looks });
    expect(slider("transition_ms").min).toBe("100");
    expect(slider("transition_ms").max).toBe("2200");
  });

  it("moving a slider sends the look command to the viewer section with the new value", () => {
    withSection({ looks: LOOKS() });
    const r = slider("transition_ms");
    r.value = "900";
    r.dispatchEvent(new p.win.Event("input", { bubbles: true }));
    r.dispatchEvent(new p.win.Event("change", { bubbles: true }));
    expect(commands().pop()).toEqual(["command", "viewer", "look", JSON.stringify({ id: "transition_ms", value: 900 })]);
  });

  it("the Terrain under layer toggle sends a bool and shows which side is on", () => {
    withSection({ looks: LOOKS() });
    const on = look("terrain_shade").querySelector('[data-look-set="1"]') as HTMLElement;
    const off = look("terrain_shade").querySelector('[data-look-set="0"]') as HTMLElement;
    expect(on.classList.contains("on")).toBe(true);
    expect(off.classList.contains("on")).toBe(false);
    p.click(off);
    expect(commands().pop()).toEqual(["command", "viewer", "look", JSON.stringify({ id: "terrain_shade", value: false })]);
    p.click(on);
    expect(commands().pop()).toEqual(["command", "viewer", "look", JSON.stringify({ id: "terrain_shade", value: true })]);
  });

  it("a disabled look cannot be changed and shows its note", () => {
    const looks = LOOKS();
    looks[2].enabled = false;
    looks[1].note = "n/a: the active layer is the terrain";
    withSection({ looks });
    expect(slider("shade_strength").disabled).toBe(true);
    expect(txt(look("terrain_shade"))).toContain("n/a: the active layer is the terrain");
  });

  it("follows the state in place: a new value moves the slider and readout without rebuilding the block", () => {
    withSection({ looks: LOOKS() });
    const block = body().querySelector('[data-role="look"]');
    const looks = LOOKS();
    looks[0].value = 0;
    looks[3].value = 0.5;
    p.win.updateSections({ sections: [{ key: "viewer", name: "HexWorld Viewer", state: { source: "celllayers", looks }, contributions: [] }], descriptors: [] });
    expect(body().querySelector('[data-role="look"]')).toBe(block);
    expect(slider("transition_ms").value).toBe("0");
    expect(txt(look("transition_ms").querySelector(".look-val"))).toBe("snap");
    expect(txt(look("overlay_alpha").querySelector(".look-val"))).toBe("0.50");
  });

  it("a look without a range shows its value but no slider", () => {
    const looks = LOOKS();
    delete (looks[0] as any).min;
    delete (looks[0] as any).max;
    withSection({ looks });
    expect(look("transition_ms").querySelector("input[type=range]")).toBeNull();
    expect(txt(look("transition_ms").querySelector(".look-val"))).toBe("600 ms");
  });

  it("without looks in the state there is no LOOK block", () => {
    withSection({});
    expect(body().querySelector('[data-role="look"]')).toBeNull();
  });
});

describe("viewer section system level of the layer picker", () => {
  it("one loaded system: one system head with its layer count and the groups under it", () => {
    withSection({ systems: oneSystem() });
    const heads = body().querySelectorAll(".sys-head");
    expect(heads.length).toBe(1);
    expect(txt(sysHead("World Generation"))).toContain("World Generation");
    expect(txt(sysHead("World Generation"))).toContain(String(real().layers.length));
    const sys = body().querySelector('.layer-system[data-system="World Generation"]') as HTMLElement;
    for (const g of real().groups) expect(sys.querySelector(`.layer-group[data-group="${g.name}"]`), g.name).not.toBeNull();
    expect(body().querySelectorAll(".layer-item[data-layer]").length).toBe(real().layers.length);
  });

  it("two systems: each system head owns only its own groups and layers", () => {
    withSection({ systems: twoSystems(true) });
    const wx = body().querySelector('.layer-system[data-system="Weather"]') as HTMLElement;
    const wg = body().querySelector('.layer-system[data-system="World Generation"]') as HTMLElement;
    expect(wx.querySelector('.layer-group[data-group="Climate"]')).not.toBeNull();
    expect(wg.querySelector('.layer-group[data-group="Climate"]')).toBeNull();
    expect(wx.querySelector('.layer-item[data-layer="worldgen.temperature"]')).not.toBeNull();
    expect(wg.querySelector('.layer-item[data-layer="worldgen.relief"]')).not.toBeNull();
    expect(body().querySelectorAll(".layer-item[data-layer]").length).toBe(real().layers.length);
  });

  it("a layer in no listed system still shows, after the systems", () => {
    const systems = oneSystem();
    systems[0].layers = systems[0].layers.filter((id: string) => id !== "worldgen.relief");
    withSection({ systems });
    expect(item("worldgen.relief")).not.toBeNull();
    p.click(item("worldgen.relief"));
    expect(commands().pop()).toEqual(["command", "celllayers", "base", JSON.stringify({ id: "worldgen.relief" })]);
  });

  it("without systems the picker stays the flat group list", () => {
    withSection({});
    expect(body().querySelector(".sys-head")).toBeNull();
    expect(body().querySelector(".layer-group[data-group='Terrain']")).not.toBeNull();
  });

  it("selecting a layer under a system head still sends base to the viewer domain", () => {
    withSection({ systems: oneSystem() });
    p.click(item("worldgen.elevation"));
    expect(commands().pop()).toEqual(["command", "celllayers", "base", JSON.stringify({ id: "worldgen.elevation" })]);
  });
});

describe("viewer section not-ready systems", () => {
  it("greys the layers of a not-ready system with the reason, and a click does nothing", () => {
    withSection({ systems: twoSystems(false) });
    expect(txt(sysHead("Weather"))).toContain("weather spinning up");
    const row = item("worldgen.temperature");
    expect(row.classList.contains("unavailable")).toBe(true);
    expect(txt(row.querySelector(".layer-reason"))).toBe("weather spinning up");
    const before = commands().length;
    p.click(row);
    expect(commands().length).toBe(before);
    expect(item("worldgen.relief").classList.contains("unavailable")).toBe(false);
  });

  it("becomes selectable again in place when the system turns ready", () => {
    withSection({ systems: twoSystems(false) });
    const row = item("worldgen.temperature");
    p.win.updateSections({ sections: [{ key: "viewer", name: "HexWorld Viewer", state: { source: "celllayers", systems: twoSystems(true) }, contributions: [] }], descriptors: [] });
    expect(item("worldgen.temperature")).toBe(row);
    expect(row.classList.contains("unavailable")).toBe(false);
    expect(row.querySelector(".layer-reason")).toBeNull();
    p.click(row);
    expect(commands().pop()).toEqual(["command", "celllayers", "base", JSON.stringify({ id: "worldgen.temperature" })]);
  });
});
