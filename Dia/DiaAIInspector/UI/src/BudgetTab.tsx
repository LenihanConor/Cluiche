import { EmptyState, theme } from '@dia/editor-ui';
import { useAIStore } from './useAIStore';

function Tile({ label, value, testid }: { label: string; value: string; testid: string }) {
    return (
        <div style={{ background: theme.bgPanel, border: `1px solid ${theme.border}`, borderRadius: 4, padding: '6px 12px', minWidth: 110 }}>
            <div style={{ color: theme.textMuted, fontSize: 10, textTransform: 'uppercase' }}>{label}</div>
            <div data-testid={testid} style={{ fontSize: 16, fontFamily: 'monospace' }}>{value}</div>
        </div>
    );
}

export function BudgetTab() {
    const budget = useAIStore((s) => s.budget);
    if (!budget) return <EmptyState message="No budget data" hint="The game has not published ai_budget.state yet." />;

    const pct = budget.budget_us > 0 ? Math.round((budget.used_us / budget.budget_us) * 100) : 0;
    const history = budget.history ?? [];
    const W = 360, H = 70;
    const ceiling = Math.max(budget.budget_us, ...history.map((h) => h.used_us), 1);
    const pts = history.map((h, i) => {
        const x = history.length > 1 ? (i / (history.length - 1)) * W : W / 2;
        return `${x},${H - (h.used_us / ceiling) * H}`;
    });
    const limitY = H - (budget.budget_us / ceiling) * H;

    return (
        <div data-testid="budget-tab" style={{ padding: 10, display: 'flex', flexDirection: 'column', gap: 10 }}>
            <div style={{ display: 'flex', gap: 8, flexWrap: 'wrap' }}>
                <Tile label="Budget" value={`${budget.budget_us} µs`} testid="budget-limit" />
                <Tile label="Used" value={`${budget.used_us} µs (${pct}%)`} testid="budget-used" />
                <Tile label="Systems run" value={String(budget.systems_run)} testid="budget-run" />
                <Tile label="Deferred" value={String(budget.systems_deferred)} testid="budget-deferred" />
            </div>
            <div style={{ color: theme.textMuted, fontSize: 10 }}>Used µs vs budget, last {history.length} frames</div>
            <svg data-testid="budget-sparkline" width={W} height={H} viewBox={`0 0 ${W} ${H}`} style={{ background: theme.bgPanel, border: `1px solid ${theme.border}` }}>
                <line x1={0} x2={W} y1={limitY} y2={limitY} stroke="#f44747" strokeDasharray="4 3" />
                {pts.length > 1 && <polyline data-testid="budget-line" points={pts.join(' ')} fill="none" stroke="#0e639c" strokeWidth={1.5} />}
            </svg>
        </div>
    );
}
