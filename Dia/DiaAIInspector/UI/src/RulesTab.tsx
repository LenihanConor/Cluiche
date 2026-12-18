import { useState } from 'react';
import { EmptyState, theme } from '@dia/editor-ui';
import { useAIStore, idLabel } from './useAIStore';
import { EntitySelect, resolveSelected } from './EntitySelect';

export function RulesTab() {
    const entities = useAIStore((s) => s.rules);
    const debugOnly = useAIStore((s) => s.rulesDebugOnly);
    const stats = useAIStore((s) => s.ruleStats);
    const [selectedId, setSelectedId] = useState<number | null>(null);

    if (entities.length === 0) {
        return (
            <EmptyState
                message="No rule data"
                hint={debugOnly ? 'No entity with a RuleSetComponent fired this frame (fire data is Debug-only: unavailable in Release).' : 'No entity with a RuleSetComponent was published.'}
            />
        );
    }

    const entity = resolveSelected(entities, selectedId)!;
    const per = stats[entity.id] ?? {};

    return (
        <div data-testid="rules-tab">
            <EntitySelect entities={entities} selectedId={selectedId} onSelect={setSelectedId} />
            <table style={{ width: '100%', borderCollapse: 'collapse', fontFamily: 'monospace' }}>
                <thead>
                    <tr style={{ color: theme.textMuted, textAlign: 'left' }}><th style={{ padding: '2px 10px' }}>Rule</th><th>Fired</th><th>Actions</th></tr>
                </thead>
                <tbody>
                    {entity.rules.map((r) => (
                        <tr key={String(r.id)} data-testid="rule-row" data-fired={r.fired}
                            style={{ background: r.fired ? '#1e3a1e' : 'transparent', opacity: r.fired ? 1 : 0.5 }}>
                            <td style={{ padding: '2px 10px' }}>{idLabel(r.id)}</td>
                            <td>{r.fired ? '●' : '○'}</td>
                            <td>{r.actions.map(idLabel).join(', ') || '—'}</td>
                        </tr>
                    ))}
                </tbody>
            </table>
            <div style={{ padding: '6px 10px', borderTop: `1px solid ${theme.border}`, marginTop: 8 }}>
                <div style={{ color: theme.textMuted, fontSize: 10, textTransform: 'uppercase' }}>Fire rate since opened</div>
                {Object.entries(per).map(([id, s]) => (
                    <div key={id} data-testid="rule-rate" style={{ fontFamily: 'monospace' }}>
                        {id}: {s.fired}/{s.seen} ({s.seen > 0 ? Math.round((s.fired / s.seen) * 100) : 0}%)
                    </div>
                ))}
            </div>
        </div>
    );
}
