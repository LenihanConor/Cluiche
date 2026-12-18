import { create } from 'zustand';

// ---------------------------------------------------------------------------
// Payload types (docs: diaaiinspector spec, "JSON payload schemas").
// Every field the engine may not supply is optional; ids can be a name or a raw CRC number.
// ---------------------------------------------------------------------------

export type AIId = string | number;

export interface BudgetFrame {
    frame: number;
    used_us: number;
    systems_run: number;
    systems_deferred: number;
}

export interface BudgetState {
    frame: number;
    budget_us: number;
    used_us: number;
    systems_run: number;
    systems_deferred: number;
    history?: BudgetFrame[];
}

export interface UtilityAction {
    id: AIId;
    score: number;
    eligible?: boolean;
    cooldown_remaining?: number;
}

export interface UtilityEntity {
    id: number;
    name?: string;
    winner?: AIId;
    actions: UtilityAction[];
}

export interface RuleEntry {
    id: AIId;
    fired: boolean;
    actions: AIId[];
}

export interface RulesEntity {
    id: number;
    name?: string;
    rules_fired?: number;
    rules: RuleEntry[];
}

export interface HTNTask {
    index: number;
    operator: AIId;
    params?: string[];
    done: boolean;
}

export interface PlanHistoryEntry {
    plan_index: number;
    start_frame: number;
    end_frame: number;
    reason: string;
    task_count: number;
    tasks: AIId[];
}

export interface HTNEntity {
    id: number;
    name?: string;
    has_plan: boolean;
    diverged?: boolean;
    current_task?: AIId;
    current_task_index?: number;
    task_count?: number;
    is_complete?: boolean;
    tasks?: HTNTask[];
    plan_history?: PlanHistoryEntry[];
}

/** One winner change on one entity (client-side history). */
export interface WinnerChange { frame: number; winner: string; score: number }
/** Per-rule fire counters since the inspector opened (client-side history). */
export interface RuleStat { fired: number; seen: number }

export const MAX_WINNER_HISTORY = 20;

export function idLabel(id: AIId | undefined): string {
    if (id === undefined || id === null) return '';
    if (typeof id === 'number') return `0x${(id >>> 0).toString(16).toUpperCase().padStart(8, '0')}`;
    return id;
}

export function entityLabel(e: { id: number; name?: string }): string {
    return e.name ? `${e.name} (#${e.id})` : `#${e.id}`;
}

export function pickWinner(e: UtilityEntity): UtilityAction | undefined {
    if (e.winner !== undefined) {
        const w = e.actions.find((a) => a.id === e.winner);
        if (w) return w;
    }
    let best: UtilityAction | undefined;
    for (const a of e.actions) if (a.eligible !== false && (!best || a.score > best.score)) best = a;
    return best;
}

interface AIStore {
    budget: BudgetState | null;
    utility: UtilityEntity[];
    rules: RulesEntity[];
    htn: HTNEntity[];
    rulesDebugOnly: boolean;
    frame: number;
    winnerHistory: Record<number, WinnerChange[]>;
    ruleStats: Record<number, Record<string, RuleStat>>;
    lastWinner: Record<number, string>;

    setBudget(b: BudgetState): void;
    setUtility(frame: number, entities: UtilityEntity[]): void;
    setRules(frame: number, entities: RulesEntity[], debugOnly: boolean): void;
    setHTN(entities: HTNEntity[]): void;
    clearAll(): void;
}

const empty = {
    budget: null, utility: [], rules: [], htn: [], rulesDebugOnly: false, frame: 0,
    winnerHistory: {}, ruleStats: {}, lastWinner: {},
};

export const useAIStore = create<AIStore>((set) => ({
    ...empty,

    setBudget: (budget) => set({ budget }),

    setUtility: (frame, entities) => set((s) => {
        const winnerHistory = { ...s.winnerHistory };
        const lastWinner = { ...s.lastWinner };
        for (const e of entities) {
            const w = pickWinner(e);
            if (!w) continue;
            const label = idLabel(w.id);
            if (lastWinner[e.id] === label) continue;
            lastWinner[e.id] = label;
            const next = [...(winnerHistory[e.id] ?? []), { frame, winner: label, score: w.score }];
            winnerHistory[e.id] = next.slice(-MAX_WINNER_HISTORY);
        }
        return { utility: entities, frame, winnerHistory, lastWinner };
    }),

    setRules: (frame, entities, debugOnly) => set((s) => {
        const ruleStats = { ...s.ruleStats };
        for (const e of entities) {
            const per = { ...(ruleStats[e.id] ?? {}) };
            for (const r of e.rules) {
                const key = idLabel(r.id);
                const prev = per[key] ?? { fired: 0, seen: 0 };
                per[key] = { fired: prev.fired + (r.fired ? 1 : 0), seen: prev.seen + 1 };
            }
            ruleStats[e.id] = per;
        }
        return { rules: entities, rulesDebugOnly: debugOnly, frame, ruleStats };
    }),

    setHTN: (htn) => set({ htn }),

    clearAll: () => set({ ...empty }),
}));
