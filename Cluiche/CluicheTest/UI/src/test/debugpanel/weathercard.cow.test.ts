// Weather debug card redesign (weather-debug.md "Card redesign amendment (2026-12-11)", mockup weather-card-v1.html) in the CoW
// debug-panel.html: the structured card contract (headline, status, year, sections, footer) and the generic stats fix.
// Fixture: fixtures/weather_card_state.json is the real WeatherDebugDomain state of the mockup's storm card, produced by the gtest
// WeatherDebugCard.TheStormCardStateMatchesTheVitestFixture (DIA_UPDATE_GOLDEN=1 rewrites it).
// NOTE: runs in jsdom, not Ultralight's JavaScriptCore: proves page logic only (no layout; the gap fix is checked by CSS text).
import { describe, it, expect, beforeEach, afterEach, vi } from "vitest";
import fs from "node:fs";
import path from "node:path";
import { fileURLToPath } from "node:url";
import { loadPanel as loadPanelFile, type Panel } from "./loadPanel";

const here = path.dirname(fileURLToPath(import.meta.url));
const COW_PAGE = path.resolve(here, "../../../../../Assets/CoW/Global/Presentation/UI/debug-panel.html");
const CT_PAGE = path.resolve(here, "../../../../../Assets/CluicheTest/Global/Presentation/UI/debug-panel.html");
const readJson = (file: string): any => JSON.parse(fs.readFileSync(file, "utf-8"));
const storm = (): any => readJson(path.join(here, "fixtures", "weather_card_state.json"))["Weather"];

for (const [pageName, page] of [["CoW", COW_PAGE], ["CluicheTest", CT_PAGE]] as const) {
  describe(`${pageName} panel: weather card`, () => {
    let p: Panel;
    beforeEach(() => {
      vi.useFakeTimers();
      p = loadPanelFile(page);
    });
    afterEach(() => {
      p.close();
      vi.useRealTimers();
    });

    const push = (state: any) => p.win.updateDomainState({ Weather: state });
    const card = () => p.doc.querySelector('.domain[data-domain="Weather"]') as HTMLElement;
    const txt = (el: Element | null) => (el?.textContent ?? "").replace(/\s+/g, " ").trim();
    const top = () => card().querySelector('[data-role="wcard"]') as HTMLElement;
    const foot = () => card().querySelector('[data-role="wcard-foot"]') as HTMLElement;

    describe("with the structured card", () => {
      beforeEach(() => push(storm()));

      it("puts the headline in the header instead of the first stats key", () => {
        expect(txt(card().querySelector('[data-role="headline"]'))).toBe("Spring · wk 7 · 1 storm");
      });

      it("renders the sections in order and skips the stats dump and the description", () => {
        const titles = Array.from(top().querySelectorAll(".wc-sech")).map((h) => txt(h.firstChild as Element));
        expect(titles).toEqual(["Now", "Storms & influences", "Step"]);
        expect((card().querySelector('[data-role="stats"]') as HTMLElement).innerHTML).toBe("");
        expect(card().classList.contains("has-wcard")).toBe(true);
      });

      it("shows the status chips with their tones and the baseline tooltip", () => {
        const chips = Array.from(top().querySelectorAll(".wc-chip")) as HTMLElement[];
        expect(chips.map((c) => c.className)).toEqual(["wc-chip ok", "wc-chip info"]);
        expect(txt(chips[0])).toBe("● running");
        expect(chips[1].getAttribute("title")).toContain("Ecology is not running");
        expect(top().querySelector(".wc-banner")).toBeNull();
      });

      it("draws the year strip with the marker in spring week 7", () => {
        expect(txt(top().querySelector(".wc-ylbl .cur"))).toBe("Spring wk 7/13");
        const mk = top().querySelector(".wc-year .mk") as HTMLElement;
        expect(parseFloat(mk.style.left)).toBeCloseTo(((6.5) / 52) * 100, 1);
      });

      it("renders one table row per Now row with label, value, unit, bar and change", () => {
        const rows = Array.from(top().querySelectorAll(".wc-sec")[0].querySelectorAll("tr")) as HTMLElement[];
        expect(rows.map((r) => txt(r.querySelector(".k")))).toEqual(["Raining cells", "Mean moisture", "Snow pack", "Deepest low"]);
        const rain = rows[0];
        expect(txt(rain.querySelector(".v"))).toBe("512 / 2772");
        expect(parseFloat((rain.querySelector(".wc-mb i") as HTMLElement).style.width)).toBeCloseTo((512 / 2772) * 100, 1);
        expect(txt(rain.querySelector(".d"))).toBe("▲ 54");
        expect(rain.querySelector(".d")!.classList.contains("up")).toBe(true);
        expect(rows[2].querySelector(".wc-mb")!.classList.contains("snow")).toBe(true);
        expect(txt(rows[3].querySelector(".n"))).toBe("cell 1417 · rain ×1.24");
      });

      it("lists the active influence with its life bar", () => {
        const table = top().querySelector(".wc-sec:nth-of-type(2) table.wc-tbl, .wc-tbl") as HTMLElement;
        expect(Array.from(table.querySelectorAll("th")).map((h) => txt(h))).toEqual(["#", "kind", "source", "strength", "life", "left"]);
        const cells = Array.from(table.querySelectorAll("tr")[1].querySelectorAll("td")).map((c) => txt(c));
        expect(cells).toEqual(["3", "storm", "debug", "1.00", "", "2 wk"]);
        expect(parseFloat((table.querySelector(".wc-life i") as HTMLElement).style.width)).toBeCloseTo(100 / 3, 1);
      });

      it("draws the step cost against the budget with a sparkline and the landing time", () => {
        const step = top().querySelectorAll(".wc-sec")[2] as HTMLElement;
        const cpu = step.querySelectorAll("tr")[0] as HTMLElement;
        expect(txt(cpu.querySelector(".v"))).toBe("7.9 ms");
        expect(parseFloat((cpu.querySelector(".wc-mb .lim") as HTMLElement).style.left)).toBe(100);
        expect(cpu.querySelectorAll(".wc-spark i").length).toBe(8);
        const lands = Array.from(step.querySelectorAll("tr")[1].querySelectorAll("td")).map((c) => txt(c));
        expect(lands).toEqual(["Lands", "on time", "slack 0 days"]);
      });

      it("writes the footer below the drawers", () => {
        expect(txt(foot())).toBe("world coast_range|params file|layers 10|cmds 9");
        const body = card().querySelector(".domain-body") as HTMLElement;
        const order = Array.from(body.children).map((c) => c.getAttribute("data-role") || c.className);
        expect(order.indexOf("wcard")).toBeLessThan(order.indexOf("drawers"));
        expect(order.indexOf("drawers")).toBeLessThan(order.indexOf("wcard-foot"));
      });

      it("does not touch the DOM when the same state is pushed again", () => {
        const before = top().firstChild;
        const statsBefore = card().querySelector('[data-role="stats"]')!.firstChild;
        push(storm());
        expect(top().firstChild === before).toBe(true);
        expect(card().querySelector('[data-role="stats"]')!.firstChild === statsBefore).toBe(true);
      });

      it("does not rewrite a stats-only card when the same stats arrive", () => {
        const s = { _displayName: "Weather", _id: "Weather", drawers: [], stats: { cellCount: 2772 } };
        push(s);
        const first = card().querySelector('[data-role="stats"] table');
        push(s);
        expect(card().querySelector('[data-role="stats"] table') === first).toBe(true);
      });

      it("turns a failing state into a red banner, a red headline and dimmed stale numbers", () => {
        const s = storm();
        s.headline = "● failing: params";
        s.status = { chips: [{ tone: "bad", text: "● failing" }], banner: { tone: "bad", text: "Weather is not stepping", why: "params" } };
        push(s);
        expect(txt(top().querySelector(".wc-banner")!.firstChild as Element)).toBe("Weather is not stepping");
        expect(txt(top().querySelector(".wc-banner .why"))).toBe("params");
        expect(top().querySelector(".wc-stale")).not.toBeNull();
        expect(card().querySelector('[data-role="headline"]')!.classList.contains("hl-bad")).toBe(true);
        expect(card().classList.contains("wc-bad")).toBe(true);
      });

      it("posts a row command on click", () => {
        const s = storm();
        s.sections[0].rows[3].command = { domain: "Weather", name: "select_low", args: { cell: 1417 } };
        push(s);
        const row = top().querySelector("tr.cmd") as HTMLElement;
        expect(row).not.toBeNull();
        p.click(row.querySelector(".k")!);
        const c = p.last("command")!;
        expect(c.slice(1)).toEqual(["Weather", "select_low", '{"cell":1417}']);
      });
    });

    describe("with only stats (every other card)", () => {
      beforeEach(() => push({ _displayName: "Weather", _id: "Weather", drawers: [], stats: { cellCount: 2772, lastStepMs: 7.263, baselineProvider: "table", nested: { maxRadius: 32 } } }));

      it("renders one label and value row per key, keys in words", () => {
        const rows = Array.from(card().querySelectorAll('[data-role="stats"] tr')) as HTMLElement[];
        expect(rows.map((r) => [txt(r.querySelector(".k")), txt(r.querySelector(".v"))])).toEqual([
          ["Cell count", "2772"],
          ["Last step ms", "7.263"],
          ["Baseline provider", "table"],
          ["Nested max radius", "32"],
        ]);
        expect(txt(top())).toBe("");
        expect(card().classList.contains("has-wcard")).toBe(false);
      });

      it("keeps the first stats key as the headline", () => {
        expect(txt(card().querySelector('[data-role="headline"]'))).toBe("cellCount: 2772");
      });
    });

    it("never relies on flex gap alone for the header, drawers and stats spacing", () => {
      const css = Array.from(p.doc.querySelectorAll("style")).map((s) => s.textContent).join("\n");
      expect(css).toMatch(/\.domain-hdr > \.tog \{ margin-right/);
      expect(css).toMatch(/\.drawers > \.dr \{ margin/);
      expect(css).not.toMatch(/\.stats \{[^}]*column-gap/);
    });
  });
}
