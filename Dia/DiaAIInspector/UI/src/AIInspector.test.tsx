import { render, screen, fireEvent } from '@testing-library/react';
import { act } from 'react';
import { vi } from 'vitest';
import AIInspector from './AIInspector';
import { useAIStore } from './useAIStore';

let connState = 'connected';
vi.mock('./useLiveConnection', () => ({ useLiveConnection: () => connState }));

beforeEach(() => {
    connState = 'connected';
    act(() => useAIStore.getState().clearAll());
});

const tab = (name: string) => fireEvent.click(screen.getByRole('tab', { name }));

describe('AIInspector shell', () => {
    it('shows the no-game empty state when disconnected', () => {
        connState = 'disconnected';
        render(<AIInspector />);
        expect(screen.queryByTestId('connected-content')).toBeNull();
        expect(screen.getByText('No game connected')).toBeInTheDocument();
    });

    it('shows four tabs when connected and switches content', () => {
        render(<AIInspector />);
        expect(screen.getByTestId('tab-content-budget')).toBeInTheDocument();
        tab('UtilityAI'); expect(screen.getByTestId('tab-content-utility')).toBeInTheDocument();
        tab('Rules');     expect(screen.getByTestId('tab-content-rules')).toBeInTheDocument();
        tab('HTN');       expect(screen.getByTestId('tab-content-htn')).toBeInTheDocument();
    });

    it('routes a bridge utility message into the store', () => {
        render(<AIInspector />);
        act(() => {
            window.dispatchEvent(new MessageEvent('message', { data: {
                __dia: true, topic: 'ai_inspector.utility_ai',
                data: { frame: 5, entities: [{ id: 1, actions: [{ id: 'Flee', score: 0.9 }] }] },
            } }));
        });
        expect(useAIStore.getState().utility).toHaveLength(1);
    });

    it('clears the store on a disconnect notification', () => {
        render(<AIInspector />);
        act(() => useAIStore.getState().setHTN([{ id: 1, has_plan: false }]));
        act(() => {
            window.dispatchEvent(new MessageEvent('message', { data: {
                __dia: true, topic: 'ai_inspector.connection_state', data: { connected: false },
            } }));
        });
        expect(useAIStore.getState().htn).toEqual([]);
    });
});

describe('BudgetTab', () => {
    it('shows empty state without data', () => {
        render(<AIInspector />);
        expect(screen.getByText('No budget data')).toBeInTheDocument();
    });
    it('shows tiles, percentage and sparkline', () => {
        act(() => useAIStore.getState().setBudget({
            frame: 3, budget_us: 1000, used_us: 250, systems_run: 4, systems_deferred: 1,
            history: [{ frame: 1, used_us: 100, systems_run: 4, systems_deferred: 0 }, { frame: 2, used_us: 250, systems_run: 4, systems_deferred: 1 }],
        }));
        render(<AIInspector />);
        expect(screen.getByTestId('budget-used').textContent).toContain('25%');
        expect(screen.getByTestId('budget-deferred').textContent).toBe('1');
        expect(screen.getByTestId('budget-line')).toBeInTheDocument();
    });
    it('handles zero budget without dividing by zero', () => {
        act(() => useAIStore.getState().setBudget({ frame: 0, budget_us: 0, used_us: 0, systems_run: 0, systems_deferred: 0 }));
        render(<AIInspector />);
        expect(screen.getByTestId('budget-used').textContent).toContain('0%');
    });
});

describe('UtilityTab', () => {
    const seed = () => act(() => useAIStore.getState().setUtility(10, [{
        id: 7, name: 'Soldier', winner: 'Flee',
        actions: [
            { id: 'Attack', score: 0.2, eligible: false, cooldown_remaining: 0.3 },
            { id: 'Flee', score: 0.9, eligible: true },
        ],
    }]));
    it('marks the winner, greys ineligible and shows cooldown', () => {
        seed(); render(<AIInspector />); tab('UtilityAI');
        const rows = screen.getAllByTestId('utility-row');
        expect(rows.find((r) => r.getAttribute('data-winner') === 'true')?.textContent).toContain('Flee');
        expect(rows.find((r) => r.getAttribute('data-eligible') === 'false')).toBeDefined();
        expect(screen.getByTestId('utility-cooldown').textContent).toContain('0.3');
    });
    it('records the winner in history', () => {
        seed(); render(<AIInspector />); tab('UtilityAI');
        expect(screen.getAllByTestId('winner-change')).toHaveLength(1);
    });
    it('shows empty state with no entities', () => {
        render(<AIInspector />); tab('UtilityAI');
        expect(screen.getByText('No UtilityAI entities')).toBeInTheDocument();
    });
    it('clamps out-of-range scores in the bar', () => {
        act(() => useAIStore.getState().setUtility(1, [{ id: 1, actions: [{ id: 'X', score: 3 }] }]));
        render(<AIInspector />); tab('UtilityAI');
        expect(screen.getByTestId('utility-bar').style.width).toBe('100%');
    });
});

describe('RulesTab', () => {
    it('highlights fired rules and shows fire rate', () => {
        const rules = [{ id: 7, name: 'S', rules: [{ id: 'help', fired: true, actions: ['CallForHelp'] }, { id: 'idle', fired: false, actions: [] }] }];
        act(() => useAIStore.getState().setRules(1, rules, true));
        render(<AIInspector />); tab('Rules');
        const rows = screen.getAllByTestId('rule-row');
        expect(rows.map((r) => r.getAttribute('data-fired'))).toEqual(['true', 'false']);
        expect(screen.getAllByTestId('rule-rate')[0].textContent).toContain('1/1 (100%)');
    });
    it('explains empty Debug-only data', () => {
        act(() => useAIStore.getState().setRules(1, [], true));
        render(<AIInspector />); tab('Rules');
        expect(screen.getByText(/Debug-only/)).toBeInTheDocument();
    });
});

describe('HTNTab', () => {
    it('shows diverged banner, current task and dims done tasks', () => {
        act(() => useAIStore.getState().setHTN([{
            id: 7, has_plan: true, diverged: true, current_task: 'AttackTarget', current_task_index: 1, task_count: 2,
            tasks: [{ index: 0, operator: 'Move', done: true }, { index: 1, operator: 'AttackTarget', params: ['base'], done: false }],
        }]));
        render(<AIInspector />); tab('HTN');
        expect(screen.getByTestId('htn-diverged')).toBeInTheDocument();
        const tasks = screen.getAllByTestId('htn-task');
        expect(tasks[0].getAttribute('data-done')).toBe('true');
        expect(tasks[1].getAttribute('data-current')).toBe('true');
        expect(tasks[1].textContent).toContain('base');
    });
    it('shows "No active plan" without a plan', () => {
        act(() => useAIStore.getState().setHTN([{ id: 7, has_plan: false }]));
        render(<AIInspector />); tab('HTN');
        expect(screen.getByText('No active plan')).toBeInTheDocument();
    });
    it('plan history is collapsed until toggled', () => {
        act(() => useAIStore.getState().setHTN([{
            id: 7, has_plan: false,
            plan_history: [{ plan_index: 0, start_frame: 1, end_frame: -1, reason: 'initial', task_count: 1, tasks: [4096] }],
        }]));
        render(<AIInspector />); tab('HTN');
        expect(screen.queryByTestId('htn-history-entry')).toBeNull();
        fireEvent.click(screen.getByTestId('htn-history-toggle'));
        expect(screen.getByTestId('htn-history-entry').textContent).toContain('0x00001000');
    });
});
