import { act } from 'react';
import { useAIStore, idLabel, pickWinner, MAX_WINNER_HISTORY } from './useAIStore';
import type { UtilityEntity } from './useAIStore';

beforeEach(() => act(() => useAIStore.getState().clearAll()));

const ent = (winnerScore: number, otherScore: number): UtilityEntity => ({
    id: 7, name: 'Soldier',
    actions: [{ id: 'Attack', score: winnerScore }, { id: 'Flee', score: otherScore }],
});

describe('idLabel', () => {
    it('keeps string ids and renders numeric CRCs as padded hex', () => {
        expect(idLabel('Attack')).toBe('Attack');
        expect(idLabel(255)).toBe('0x000000FF');
        expect(idLabel(undefined)).toBe('');
    });
});

describe('pickWinner', () => {
    it('prefers the explicit winner field', () => {
        const e = { ...ent(0.2, 0.9), winner: 'Attack' };
        expect(pickWinner(e)?.id).toBe('Attack');
    });
    it('falls back to the highest eligible score', () => {
        const e: UtilityEntity = { id: 1, actions: [{ id: 'A', score: 0.9, eligible: false }, { id: 'B', score: 0.3 }] };
        expect(pickWinner(e)?.id).toBe('B');
    });
    it('returns undefined with no actions', () => {
        expect(pickWinner({ id: 1, actions: [] })).toBeUndefined();
    });
});

describe('winner history', () => {
    it('appends only when the winner changes', () => {
        const s = useAIStore.getState();
        act(() => s.setUtility(1, [ent(0.8, 0.1)]));
        act(() => useAIStore.getState().setUtility(2, [ent(0.7, 0.1)]));
        act(() => useAIStore.getState().setUtility(3, [ent(0.1, 0.9)]));
        const h = useAIStore.getState().winnerHistory[7];
        expect(h.map((c) => c.winner)).toEqual(['Attack', 'Flee']);
        expect(h[1].frame).toBe(3);
    });
    it('caps the history length', () => {
        for (let i = 0; i < MAX_WINNER_HISTORY + 5; i++) {
            const e = i % 2 ? ent(0.1, 0.9) : ent(0.9, 0.1);
            act(() => useAIStore.getState().setUtility(i, [e]));
        }
        expect(useAIStore.getState().winnerHistory[7]).toHaveLength(MAX_WINNER_HISTORY);
    });
    it('clearAll resets history', () => {
        act(() => useAIStore.getState().setUtility(1, [ent(0.8, 0.1)]));
        act(() => useAIStore.getState().clearAll());
        expect(useAIStore.getState().winnerHistory).toEqual({});
        expect(useAIStore.getState().utility).toEqual([]);
    });
});

describe('rule fire stats', () => {
    it('accumulates fired/seen per rule', () => {
        const mk = (fired: boolean) => [{ id: 7, rules: [{ id: 'r1', fired, actions: [] }] }];
        act(() => useAIStore.getState().setRules(1, mk(true), true));
        act(() => useAIStore.getState().setRules(2, mk(false), true));
        act(() => useAIStore.getState().setRules(3, mk(true), true));
        expect(useAIStore.getState().ruleStats[7].r1).toEqual({ fired: 2, seen: 3 });
    });
});
