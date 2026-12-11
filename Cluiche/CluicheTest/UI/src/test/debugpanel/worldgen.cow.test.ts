// S-1 World Generation card (worldgen-panel.plan.md task 4) in the CoW debug-panel.html.
// Fixture matches the 'State JSON contract' of the plan / WorldGenDebugDomain::GetJSONState.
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

const NAME = "World Generation";
const ID = "WorldGen";

function slider(key: string, stage: number, stageName: string, min: number, max: number, step: number, value: number, def: number) {
  return { key, label: key, type: "slider", min, max, step, value, default: def, stage, stageName };
}
function fixture(over: Record<string, any> = {}): any {
  const base: any = {
    _displayName: NAME,
    _id: ID,
    _group: "CoreDebug",
    drawers: [],
    stats: {
      status: "Complete", revision: 14, seed: 12345678, size: "Small", width: 66, height: 42, locked: false,
      lastMs: 38, preset: "continental", presetModified: false, stagesRan: ["Landmass", "Mountains"],
    },
    controls: [
      slider("landFraction", 1, "Landmass", 0.2, 0.65, 0.01, 0.42, 0.42),
      slider("continents", 1, "Landmass", 1, 3, 1, 2, 1),
      slider("mountainousness", 2, "Mountains", 0, 1, 0.01, 0.55, 0.55),
      { key: "barrierForm", label: "Barrier form", type: "select", values: ["Ridge", "Sea", "Desert"], value: "Ridge", default: "Ridge", stage: 3, stageName: "Barrier" },
      slider("barrier", 3, "Barrier", 0, 1, 0.01, 0.6, 0.6),
    ],
    presets: [{ id: "continental", displayName: "Continental" }, { id: "archipelago", displayName: "Archipelago" }],
    sizes: [
      { name: "Small", width: 66, height: 42, selected: true },
      { name: "Standard", width: 80, height: 52, selected: false },
      { name: "Large", width: 104, height: 64, selected: false },
    ],
    view: {
      colourMode: "terrain",
      drawers: [
        { name: "Tiles", enabled: true, available: true },
        { name: "rivers", enabled: true, available: true },
        { name: "sites", label: "Sites", enabled: false, available: true },
        { name: "sites.hearth", label: "Sites Hearth", enabled: true, available: true },
        { name: "sites.keep", label: "Sites Keep", enabled: false, available: false },
        { name: "Selection", enabled: true, available: true },
      ],
    },
    cell: null,
    lastSave: null,
  };
  return { ...base, ...over };
}
function cellState(): any {
  return {
    success: true, x: 23, y: 17, index: 1121, elevation: 0.5, latitude: 0.4, waterSource: "none", terrain: "Plain",
    stratum: "None", landmass: 1, flags: 0, downstream: null,
    layers: { landPotential: 0.55, coastDistance: 3 },
    neighbours: [{ dir: 0, x: 24, y: 17 }, "edge", { dir: 2, x: 22, y: 17 }, "edge", { dir: 4, x: 23, y: 18 }, "edge"],
    selected: { x: 23, y: 17 },
  };
}

let p: Panel;
beforeEach(() => {
  vi.useFakeTimers();
  p = loadPanel();
});
afterEach(() => {
  p.close();
  vi.useRealTimers();
});

const push = (st: any = fixture()) => p.win.updateDomainState({ [NAME]: st });
const card = () => p.doc.querySelector(`.domain[data-domain="${NAME}"]`) as HTMLElement;
const q = <T extends Element = HTMLElement>(sel: string) => card().querySelector(sel) as T;
const qa = (sel: string) => Array.from(card().querySelectorAll(sel)) as HTMLElement[];
const commands = () => p.calls.filter((c) => c[0] === "command").map((c) => ({ id: c[1], cmd: c[2], args: JSON.parse(c[3]) }));
const sec = (k: string) => q(`.wg-sec[data-sec="${k}"]`);
const row = (k: string) => q(`.wg-row[data-control="${k}"]`);
const range = (k: string) => row(k).querySelector("input[type=range]") as HTMLInputElement;
const fire = (el: Element, type: string) => el.dispatchEvent(new p.win.Event(type, { bubbles: true }));
const drag = (k: string, v: number) => { const r = range(k); r.value = String(v); fire(r, "input"); };
const click = (el: Element) => p.click(el);

describe("rendering", () => {
  beforeEach(() => push());

  it("renders one card with the six sections in mockup order (no timings or view: the shared sections own them)", () => {
    expect(p.doc.querySelectorAll(".domain").length).toBe(1);
    const keys = qa(".wg-sec").map((s) => s.getAttribute("data-sec"));
    expect(keys).toEqual(["world", "file", "validation", "shape", "sites", "cell"]);
  });

  it("renders one slider per slider control, a select for barrierForm, grouped by stage", () => {
    expect(qa(".wg-row input[type=range]").length).toBe(4);
    for (const k of ["landFraction", "continents", "mountainousness", "barrier"]) expect(range(k)).not.toBeNull();
    expect(row("barrierForm").querySelector("select")).not.toBeNull();
    expect(row("barrierForm").querySelector("input[type=range]")).toBeNull();
    const subs = qa(".wg-sec[data-sec=shape] .wg-sub").map((s) => s.textContent);
    expect(subs.length).toBe(3);
    expect(subs[0]).toContain("LANDMASS");
    expect(subs[2]).toContain("BARRIER");
  });

  it("slider carries min/max/step/value and a default tick", () => {
    const r = range("continents");
    expect([r.min, r.max, r.step, r.value]).toEqual(["1", "3", "1", "2"]);
    expect(row("continents").querySelector(".dtick")).not.toBeNull();
    expect((row("continents").querySelector(".wg-v") as HTMLElement).textContent).toBe("2");
    expect((row("landFraction").querySelector(".wg-v") as HTMLElement).textContent).toBe("0.42");
  });

  it("marks a control modified only when value != default", () => {
    expect(row("continents").classList.contains("modified")).toBe(true);
    expect(row("landFraction").classList.contains("modified")).toBe(false);
    const st = fixture();
    st.controls[1].value = 1;
    push(st);
    expect(row("continents").classList.contains("modified")).toBe(false);
  });

  it("select lists values and shows current", () => {
    const s = row("barrierForm").querySelector("select") as HTMLSelectElement;
    expect(Array.from(s.options).map((o) => o.value)).toEqual(["Ridge", "Sea", "Desert"]);
    expect(s.value).toBe("Ridge");
  });

  it("world section: seed, size segments, presets, status", () => {
    expect((q("[data-role=wg-seed]") as HTMLInputElement).value).toBe("12345678");
    const segs = qa("[data-role=wg-size] button");
    expect(segs.map((b) => b.getAttribute("data-size"))).toEqual(["Small", "Standard", "Large"]);
    expect(segs.map((b) => b.classList.contains("on"))).toEqual([true, false, false]);
    expect(segs[0].textContent).toContain("66");
    const ps = q<HTMLSelectElement>("[data-role=wg-preset]");
    expect(ps.value).toBe("continental");
    expect(q("[data-role=wg-status]").textContent).toContain("Complete");
    expect(q("[data-role=wg-status]").textContent).toContain("14");
  });

  it("preset select shows (modified) when the preset was edited", () => {
    const st = fixture();
    st.stats.preset = ""; st.stats.presetModified = true;
    push(st);
    expect(q<HTMLSelectElement>("[data-role=wg-preset]").value).toBe("");
  });

  it("sites section: only the site toggles render, unavailable ones disabled", () => {
    const boxes = qa("[data-role=wg-drawers] input[type=checkbox]") as HTMLInputElement[];
    expect(boxes.map((b) => b.checked)).toEqual([false, true, false]);
    expect(boxes.map((b) => b.disabled)).toEqual([false, false, true]);
    expect(qa("[data-role=wg-drawers] label").map((l) => l.textContent)).toEqual(["Sites", "Sites Hearth", "Sites Keep"]);
  });

  it("headline stat and enabled card", () => {
    expect(q("[data-role=headline]").textContent).toContain("Complete");
    expect(card().classList.contains("enabled")).toBe(true);
  });
});

describe("collapsible sections", () => {
  it("opens WORLD, WORLD FILE, VALIDATION and TERRAIN SHAPE by default", () => {
    push();
    const closed = qa(".wg-sec").filter((s) => s.classList.contains("closed")).map((s) => s.getAttribute("data-sec"));
    expect(closed).toEqual(["sites", "cell"]);
  });

  it("collapse/expand survives a state push and a structural rebuild", () => {
    push();
    click(sec("world").querySelector(".wg-sh")!);
    click(sec("sites").querySelector(".wg-sh")!);
    expect(sec("world").classList.contains("closed")).toBe(true);
    expect(sec("sites").classList.contains("closed")).toBe(false);
    push(fixture());
    expect(sec("world").classList.contains("closed")).toBe(true);
    expect(sec("sites").classList.contains("closed")).toBe(false);
    const st = fixture();
    st.controls.push(slider("rivers", 6, "Rivers", 0, 1, 0.01, 0.5, 0.5));   // structure change => rebuild
    push(st);
    expect(range("rivers")).not.toBeNull();
    expect(sec("world").classList.contains("closed")).toBe(true);
    expect(sec("sites").classList.contains("closed")).toBe(false);
  });
});

describe("live slider drag (throttled setScale)", () => {
  beforeEach(() => push());

  it("sends the first input immediately, throttles the rest and delivers the trailing value", () => {
    drag("continents", 2.0);
    drag("continents", 3);
    drag("continents", 1);
    drag("continents", 2);
    const sent = () => commands().filter((c) => c.cmd === "setScale");
    expect(sent().length).toBe(1);
    expect(sent()[0]).toEqual({ id: ID, cmd: "setScale", args: { key: "continents", value: 2 } });
    vi.advanceTimersByTime(60);
    expect(sent().length).toBe(2);
    expect(sent()[1].args).toEqual({ key: "continents", value: 2 });
    vi.advanceTimersByTime(500);
    expect(sent().length).toBe(2);   // nothing pending, nothing re-sent
  });

  it("trailing send carries the LAST value, not the first throttled one", () => {
    drag("landFraction", 0.3);
    drag("landFraction", 0.4);
    drag("landFraction", 0.5);
    vi.advanceTimersByTime(60);
    const vals = commands().filter((c) => c.cmd === "setScale").map((c) => c.args.value);
    expect(vals).toEqual([0.3, 0.5]);
  });

  it("at most one send per ~50 ms window", () => {
    for (let i = 0; i < 20; ++i) { drag("landFraction", 0.2 + i * 0.01); vi.advanceTimersByTime(10); }
    vi.advanceTimersByTime(100);
    const n = commands().filter((c) => c.cmd === "setScale").length;
    expect(n).toBeGreaterThanOrEqual(3);
    expect(n).toBeLessThanOrEqual(6);
  });

  it("change delivers the final value and cancels the pending trailing send", () => {
    drag("continents", 3);
    drag("continents", 1);
    fire(range("continents"), "change");
    const sent = commands().filter((c) => c.cmd === "setScale").map((c) => c.args.value);
    expect(sent).toEqual([3, 1]);
    vi.advanceTimersByTime(200);
    expect(commands().filter((c) => c.cmd === "setScale").length).toBe(2);
  });

  it("updates the displayed value and modified highlight locally while dragging", () => {
    drag("landFraction", 0.5);
    expect((row("landFraction").querySelector(".wg-v") as HTMLElement).textContent).toBe("0.50");
    expect(row("landFraction").classList.contains("modified")).toBe(true);
  });

  it("barrierForm select sends setScale with the string value", () => {
    const s = row("barrierForm").querySelector("select") as HTMLSelectElement;
    s.value = "Sea";
    fire(s, "change");
    expect(commands().pop()).toEqual({ id: ID, cmd: "setScale", args: { key: "barrierForm", value: "Sea" } });
  });
});

describe("state pushes do not clobber user input", () => {
  beforeEach(() => push());

  it("an actively dragged slider keeps its value across a push", () => {
    drag("continents", 3);
    const st = fixture();
    st.controls[1].value = 1;
    push(st);
    expect(range("continents").value).toBe("3");
  });

  it("after release the slider is held briefly (stale push), then follows the state", () => {
    drag("continents", 3);
    fire(range("continents"), "change");
    const st = fixture();
    st.controls[1].value = 1;
    push(st);
    expect(range("continents").value).toBe("3");
    vi.advanceTimersByTime(600);
    push(st);
    expect(range("continents").value).toBe("1");
  });

  it("an idle slider follows the pushed value", () => {
    const st = fixture();
    st.controls[1].value = 3;
    push(st);
    expect(range("continents").value).toBe("3");
    expect((row("continents").querySelector(".wg-v") as HTMLElement).textContent).toBe("3");
  });

  it("a focused seed text input is not overwritten", () => {
    const seed = q<HTMLInputElement>("[data-role=wg-seed]");
    seed.focus();
    seed.value = "99";
    fire(seed, "input");
    const st = fixture();
    st.stats.seed = 555;
    push(st);
    expect(seed.value).toBe("99");
  });

  it("an unfocused, untouched seed input follows the state", () => {
    const st = fixture();
    st.stats.seed = 555;
    push(st);
    expect(q<HTMLInputElement>("[data-role=wg-seed]").value).toBe("555");
  });

  it("an open/focused select is not overwritten", () => {
    const s = row("barrierForm").querySelector("select") as HTMLSelectElement;
    s.focus();
    s.value = "Desert";
    const st = fixture();
    st.controls[3].value = "Sea";
    push(st);
    expect(s.value).toBe("Desert");
  });

  it("typed cell coordinates are kept until Select/Clear", () => {
    const x = q<HTMLInputElement>("[data-role=wg-cx]");
    x.value = "7";
    fire(x, "input");
    push(fixture({ cell: cellState() }));
    expect(x.value).toBe("7");
  });
});

describe("commands", () => {
  beforeEach(() => push());
  const last = () => commands().pop()!;

  it("Regenerate with an unchanged seed sends the typed seed", () => {
    click(q("[data-role=wg-regen]"));
    expect(last()).toEqual({ id: ID, cmd: "regenerate", args: { seed: 12345678 } });
  });

  it("Regenerate with a typed seed sends it as a number", () => {
    const seed = q<HTMLInputElement>("[data-role=wg-seed]");
    p.typeInto(seed, "42");
    click(q("[data-role=wg-regen]"));
    expect(last()).toEqual({ id: ID, cmd: "regenerate", args: { seed: 42 } });
  });

  it("Regenerate with an invalid seed sends no seed", () => {
    const seed = q<HTMLInputElement>("[data-role=wg-seed]");
    p.typeInto(seed, "abc");
    click(q("[data-role=wg-regen]"));
    expect(last()).toEqual({ id: ID, cmd: "regenerate", args: {} });
  });

  it("committing the seed field (change) sends setSeed; invalid does not", () => {
    const seed = q<HTMLInputElement>("[data-role=wg-seed]");
    seed.value = "777";
    fire(seed, "change");
    expect(last()).toEqual({ id: ID, cmd: "setSeed", args: { seed: 777 } });
    const n = commands().length;
    seed.value = "-3";
    fire(seed, "change");
    expect(commands().length).toBe(n);
  });

  it("Random fills a numeric seed and regenerates with it", () => {
    click(q("[data-role=wg-random]"));
    const c = last();
    expect(c.cmd).toBe("regenerate");
    expect(typeof c.args.seed).toBe("number");
    expect(q<HTMLInputElement>("[data-role=wg-seed]").value).toBe(String(c.args.seed));
  });

  it("size segment sends setSize", () => {
    click(qa("[data-role=wg-size] button")[2]);
    expect(last()).toEqual({ id: ID, cmd: "setSize", args: { size: "Large" } });
  });

  it("Load sends presetLoad with the selected id; (modified) sends nothing", () => {
    const ps = q<HTMLSelectElement>("[data-role=wg-preset]");
    ps.value = "archipelago";
    click(q("[data-role=wg-preset-load]"));
    expect(last()).toEqual({ id: ID, cmd: "presetLoad", args: { id: "archipelago" } });
    const st = fixture();
    st.stats.preset = ""; st.stats.presetModified = true;
    push(st);
    const n = commands().length;
    click(q("[data-role=wg-preset-load]"));
    expect(commands().length).toBe(n);
  });

  it("Save... reveals the save row; Save sends presetSave (overwrite optional)", () => {
    const saveRow = q("[data-role=wg-saverow]");
    expect(saveRow.style.display).toBe("none");
    click(q("[data-role=wg-preset-save]"));
    expect(saveRow.style.display).not.toBe("none");
    p.typeInto(q<HTMLInputElement>("[data-role=wg-save-id]"), "my_world");
    p.typeInto(q<HTMLInputElement>("[data-role=wg-save-name]"), "My World");
    click(q("[data-role=wg-save-go]"));
    expect(last()).toEqual({ id: ID, cmd: "presetSave", args: { id: "my_world", displayName: "My World" } });
    const ow = q<HTMLInputElement>("[data-role=wg-save-overwrite]");
    ow.checked = true;
    click(q("[data-role=wg-save-go]"));
    expect(last().args).toEqual({ id: "my_world", displayName: "My World", overwrite: true });
  });

  it("Save without an id sends nothing; an over-long payload is refused with a message", () => {
    click(q("[data-role=wg-preset-save]"));
    const n = commands().length;
    click(q("[data-role=wg-save-go]"));
    expect(commands().length).toBe(n);
    p.typeInto(q<HTMLInputElement>("[data-role=wg-save-id]"), "an_id");
    p.typeInto(q<HTMLInputElement>("[data-role=wg-save-name]"), "x".repeat(80));
    click(q("[data-role=wg-save-go]"));
    expect(commands().length).toBe(n);
    expect(q("[data-role=wg-savemsg]").textContent).toMatch(/too long/i);
  });

  it("lastSave result is displayed", () => {
    push(fixture({ lastSave: { success: true, writtenTo: "out/my_world.worldshape.json", isSource: false } }));
    expect(q("[data-role=wg-savemsg]").textContent).toContain("out/my_world.worldshape.json");
    push(fixture({ lastSave: { success: false, error: "exists" } }));
    expect(q("[data-role=wg-savemsg]").textContent).toContain("exists");
  });

  it("Select sends integer selectCell; Clear sends clearCell", () => {
    p.typeInto(q<HTMLInputElement>("[data-role=wg-cx]"), "23");
    p.typeInto(q<HTMLInputElement>("[data-role=wg-cy]"), "17");
    click(q("[data-role=wg-cell-go]"));
    expect(last()).toEqual({ id: ID, cmd: "selectCell", args: { x: 23, y: 17 } });
    click(q("[data-role=wg-cell-clear]"));
    expect(last()).toEqual({ id: ID, cmd: "clearCell", args: {} });
  });

  it("Select with non-integer coordinates sends nothing", () => {
    p.typeInto(q<HTMLInputElement>("[data-role=wg-cx]"), "1.5");
    p.typeInto(q<HTMLInputElement>("[data-role=wg-cy]"), "2");
    const n = commands().length;
    click(q("[data-role=wg-cell-go]"));
    expect(commands().length).toBe(n);
  });

  it("site drawer checkbox sends toggle", () => {
    const box = qa("[data-role=wg-drawers] input[type=checkbox]")[0] as HTMLInputElement;
    box.checked = true;
    fire(box, "change");
    expect(last()).toEqual({ id: ID, cmd: "toggle", args: { drawer: "sites" } });
  });
});

describe("cell inspector", () => {
  it("shows a stub with no selection", () => {
    push();
    expect(q("[data-role=wg-cell]").textContent).toMatch(/no cell selected|Select/i);
    expect(sec("cell").querySelector(".wg-sr")!.textContent).toContain("no selection");
  });

  it("shows fields, stage values and neighbours generically", () => {
    push(fixture({ cell: cellState() }));
    const t = q("[data-role=wg-cell]").textContent!;
    for (const s of ["terrain", "Plain", "elevation", "0.5", "waterSource", "landPotential", "0.55", "coastDistance", "neighbours", "0:(24,17)", "1:edge"]) expect(t).toContain(s);
    expect(t).not.toContain("success");
    expect(sec("cell").querySelector(".wg-sr")!.textContent).toContain("(23, 17)");
    expect(sec("cell").querySelector(".wg-sr")!.textContent).toContain("1121");
  });

  it("shows cellError when present", () => {
    push(fixture({ cellError: "no world generated yet" }));
    expect(q("[data-role=wg-cell]").textContent).toContain("no world generated yet");
  });
});

describe("other domains are unchanged", () => {
  it("a generic domain still renders slider-only controls with commit-on-change", () => {
    p.win.updateDomainState({
      "Game Speed": {
        _displayName: "Game Speed", _id: "gamespeed", _group: "CoreDebug",
        drawers: [], stats: { tier: 2 },
        controls: [{ key: "scale", label: "Scale", min: 0, max: 4, value: 1 }, { key: "x", type: "select", values: ["a"], value: "a" }],
      },
    });
    const c = p.doc.querySelector('.domain[data-domain="Game Speed"]') as HTMLElement;
    expect(c.querySelector(".wg")).toBeNull();
    expect(c.querySelectorAll(".ctrl").length).toBe(1);
    const r = c.querySelector(".ctrl input[type=range]") as HTMLInputElement;
    r.value = "3";
    r.dispatchEvent(new p.win.Event("input", { bubbles: true }));
    vi.advanceTimersByTime(200);
    expect(commands().length).toBe(0);               // no live send on input
    r.dispatchEvent(new p.win.Event("change", { bubbles: true }));
    expect(commands()).toEqual([{ id: "gamespeed", cmd: "setScale", args: { key: "scale", value: 3 } }]);
  });

  it("a CellLayers golden still renders its viewer next to a WorldGen card", () => {
    const g = JSON.parse(fs.readFileSync(path.join(GOLDEN_DIR, "domain_states_celllayers.json"), "utf-8"));
    p.win.updateDomainState({ ...g, [NAME]: fixture() });
    expect(p.doc.querySelectorAll(".domain").length).toBe(2);
    expect(p.doc.querySelector("[data-role=cell-layer-viewer]")).not.toBeNull();
    expect(card().querySelector(".wg")).not.toBeNull();
  });
});

// ---- Static / lean frames and partial pushes (perf fix 2026-11-09) ----
// A FULL frame carries the static fields; a LEAN frame (what the domain sends most frames) has dynamic fields only and the
// page merges the static ones from the last full frame. updateDomainState({__partial:true, ...}) merges changed domains.

function lean(over: Record<string, any> = {}): any {
  const full = fixture();
  const st: any = {
    _displayName: NAME, _id: ID, _group: "CoreDebug", full: false, staticVersion: 1,
    drawers: [],
    stats: full.stats,
    controls: full.controls.map((c: any) => ({ key: c.key, value: c.value })),
    sizes: full.sizes.map((s: any) => ({ name: s.name, selected: s.selected })),
    view: { colourMode: "terrain", drawers: full.view.drawers },
    cell: null, lastSave: null,
  };
  return { ...st, ...over };
}

describe("static / lean frames", () => {
  it("a lean frame after a full frame renders the same card (definitions kept)", () => {
    push({ ...fixture(), full: true, staticVersion: 1 });
    const before = card().innerHTML;
    push(lean());
    expect(card().innerHTML).toBe(before);
    expect(qa(".wg-row input[type=range]").length).toBe(4);
    expect(qa(".wg-preset option, [data-role=wg-presets] option, select option").length).toBeGreaterThan(0);
  });

  it("lean frames still update values and selected size", () => {
    push({ ...fixture(), full: true, staticVersion: 1 });
    const l = lean();
    l.controls[1].value = 3;
    l.sizes = l.sizes.map((s: any) => ({ name: s.name, selected: s.name === "Large" }));
    push(l);
    expect(range("continents").value).toBe("3");
    expect(range("continents").max).toBe("3");              // static min/max survived
  });

  it("a lean frame before any full frame does not throw", () => {
    expect(() => push(lean())).not.toThrow();
  });

  it("a new full frame (staticVersion bump) replaces the cached static part", () => {
    push({ ...fixture(), full: true, staticVersion: 1 });
    const f2 = fixture();
    f2.presets = [{ id: "continental", displayName: "Continental" }, { id: "archipelago", displayName: "Archipelago" }, { id: "fresh", displayName: "Fresh" }];
    push({ ...f2, full: true, staticVersion: 2 });
    push(lean({ staticVersion: 2 }));
    expect(card().innerHTML).toContain("Fresh");
  });
});

describe("partial pushes", () => {
  it("merges only the named domains and keeps the others", () => {
    const g = JSON.parse(fs.readFileSync(path.join(GOLDEN_DIR, "domain_states_celllayers.json"), "utf-8"));
    p.win.updateDomainState({ ...g, [NAME]: fixture() });
    expect(p.doc.querySelectorAll(".domain").length).toBe(2);
    const st = fixture();
    st.controls[1].value = 3;
    p.win.updateDomainState({ __partial: true, [NAME]: st });
    expect(p.doc.querySelectorAll(".domain").length).toBe(2);           // the other domain is still there
    expect(range("continents").value).toBe("3");
    expect(p.doc.querySelector("[data-role=cell-layer-viewer]")).not.toBeNull();
  });

  it("a partial push works with lean world-gen frames", () => {
    push({ ...fixture(), full: true, staticVersion: 1 });
    const l = lean();
    l.controls[0].value = 0.5;
    p.win.updateDomainState({ __partial: true, [NAME]: l });
    expect((row("landFraction").querySelector(".wg-v") as HTMLElement).textContent).toBe("0.50");
  });

  it("a complete push (no __partial) replaces the state", () => {
    const g = JSON.parse(fs.readFileSync(path.join(GOLDEN_DIR, "domain_states_celllayers.json"), "utf-8"));
    p.win.updateDomainState({ ...g, [NAME]: fixture() });
    p.win.updateDomainState({ [NAME]: fixture() });
    expect(p.doc.querySelectorAll(".domain").length).toBe(1);
  });
});

// ---- SITES section (extract-hexworld-view task 7 part C2): the colour picker, legend, generic overlays and stage timings
// moved to the shared viewer and health sections; only the site-kind toggles stay on the card. ----

function viewFixture(drawers: any[]): any {
  const f = fixture({ full: true, staticVersion: 1 });
  f.view = { colourMode: "terrain", drawers };
  return f;
}

describe("sites section", () => {
  it("has no colour picker, legend, generic overlay checkboxes or stage timings", () => {
    push(fixture());
    expect(q("[data-role=wg-mode]")).toBeNull();
    expect(q("[data-role=wg-legend]")).toBeNull();
    expect(q("[data-role=wg-timings]")).toBeNull();
    expect(qa("[data-role=wg-drawers] label[data-drawer=rivers], [data-role=wg-drawers] label[data-drawer=Tiles], [data-role=wg-drawers] label[data-drawer=Selection]").length).toBe(0);
    expect(card().querySelector(".wg-sec[data-sec=view]")).toBeNull();
    expect(card().querySelector(".wg-sec[data-sec=timings]")).toBeNull();
  });

  it("an unknown site kind id is humanised when the domain sends no label", () => {
    push(viewFixture([{ name: "sites.dragon_lair", enabled: false, available: true }]));
    expect(qa("[data-role=wg-drawers] label").map((l) => l.textContent)).toEqual(["Sites dragon lair"]);
  });

  it("toggling a site kind sends the drawer id, not the display name", () => {
    push(fixture());
    const box = qa("[data-role=wg-drawers] input[type=checkbox]")[1] as HTMLInputElement;
    box.checked = false;
    fire(box, "change");
    expect(commands().pop()).toEqual({ id: ID, cmd: "toggle", args: { drawer: "sites.hearth" } });
  });

  it("an unavailable site kind becomes enabled when a later frame makes it available", () => {
    push(fixture());
    const g = fixture();
    g.view.drawers[4].available = true;
    push(g);
    const boxes = qa("[data-role=wg-drawers] input[type=checkbox]") as HTMLInputElement[];
    expect(boxes[2].disabled).toBe(false);
  });

  it("the section header counts the enabled toggles", () => {
    push(fixture());
    expect((sec("sites").querySelector(".wg-sr") as HTMLElement).textContent).toBe("1 of 3 shown");
  });

  it("a lean frame updates the toggle states without rebuilding the card", () => {
    const f = fixture({ full: true, staticVersion: 1 });
    push(f);
    const l = lean({ view: { colourMode: "terrain", drawers: f.view.drawers.map((d: any) => (d.name === "sites" ? { ...d, enabled: true } : d)) }, staticVersion: 1 });
    push(l);
    const boxes = qa("[data-role=wg-drawers] input[type=checkbox]") as HTMLInputElement[];
    expect(boxes.map((b) => b.checked)).toEqual([true, true, false]);
  });

  it("HTML in a site label is text, never markup", () => {
    const evil = '<img src=x onerror="window.__pwned=1"><b>x</b>';
    push(viewFixture([{ name: "sites.evil", label: evil, enabled: false, available: true }]));
    expect(qa("[data-role=wg-drawers] img, [data-role=wg-drawers] b").length).toBe(0);
    expect(q("[data-role=wg-drawers]").textContent).toContain("<img");
    expect((p.win as any).__pwned).toBeUndefined();
  });

  it("no site drawers renders an empty section without throwing", () => {
    expect(() => push(viewFixture([{ name: "Tiles", enabled: true, available: true }]))).not.toThrow();
    expect(qa("[data-role=wg-drawers] label").length).toBe(0);
  });

  it("keeps the coordinate box and Clear button", () => {
    push(fixture());
    expect(q("[data-role=wg-cx]")).not.toBeNull();
    click(q("[data-role=wg-cell-clear]"));
    expect(commands().pop()).toEqual({ id: ID, cmd: "clearCell", args: {} });
  });
});

// extract-hexworld-view task 7 part C1: the card lists the shared viewer and health sections in `uses`; the page shows the
// chips and the card keeps its WorldGen-specific content (controls, site toggles; part C2 stripped what the sections provide).
describe("World Generation card uses the shared viewer and health sections", () => {
  const sections = () => ({
    sections: [
      { key: "viewer", name: "HexWorld Viewer", state: { source: "celllayers" }, contributions: [] },
      { key: "health", name: "Health", state: { step_ms: 0, rows: [] }, contributions: [] },
    ],
    descriptors: [],
  });
  const chips = () => qa(".uses-chip").map((c) => c.getAttribute("data-uses"));

  it("renders a chip per used section, none marked missing once the sections are registered", () => {
    push(fixture({ uses: ["viewer", "health"] }));
    p.win.updateSections(sections());
    expect(chips()).toEqual(["viewer", "health"]);
    expect(qa(".uses-chip.missing").length).toBe(0);
  });

  it("marks a used section that is not registered as missing", () => {
    push(fixture({ uses: ["viewer", "health"] }));
    expect(qa(".uses-chip.missing").map((c) => c.getAttribute("data-uses"))).toEqual(["viewer", "health"]);
  });

  it("keeps the card's own content next to the chips", () => {
    push(fixture({ uses: ["viewer", "health"] }));
    p.win.updateSections(sections());
    expect(card().style.display).not.toBe("none");
    expect(row("landFraction")).not.toBeNull();
    expect(qa("[data-role=wg-drawers] label").length).toBeGreaterThan(0);
  });

  it("hides the viewer's source domain card while this card uses the viewer section", () => {
    p.win.updateDomainState({
      [NAME]: fixture({ uses: ["viewer", "health"] }),
      "Cell Layers": { _displayName: "Cell Layers", _id: "celllayers", _group: "Spatial", drawers: [], empty: true },
    });
    p.win.updateSections(sections());
    const viewerCard = p.doc.querySelector('.domain[data-domain="Cell Layers"]') as HTMLElement | null;
    if (viewerCard) expect(viewerCard.style.display).toBe("none");
    expect(card().style.display).not.toBe("none");
  });
});
