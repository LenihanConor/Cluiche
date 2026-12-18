import { useState } from 'react';
import { EmptyState, theme } from '@dia/editor-ui';
import { useAIStore, idLabel } from './useAIStore';
import { EntitySelect, resolveSelected } from './EntitySelect';

export function HTNTab() {
    const entities = useAIStore((s) => s.htn);
    const [selectedId, setSelectedId] = useState<number | null>(null);
    const [historyOpen, setHistoryOpen] = useState(false);

    if (entities.length === 0) return <EmptyState message="No HTN entities" hint="No entity with an HTNPlannerComponent was published." />;

    const entity = resolveSelected(entities, selectedId)!;
    const history = entity.plan_history ?? [];
    const current = entity.current_task_index;

    return (
        <div data-testid="htn-tab">
            <EntitySelect entities={entities} selectedId={selectedId} onSelect={setSelectedId} />
            {entity.diverged && (
                <div data-testid="htn-diverged" style={{ background: '#5a3a00', color: '#ffd37a', padding: '4px 10px', margin: '0 6px 6px' }}>
                    ⚠ Plan diverged from world state
                </div>
            )}
            {!entity.has_plan ? (
                <EmptyState message="No active plan" />
            ) : (
                <div style={{ padding: '0 10px', fontFamily: 'monospace' }}>
                    {entity.current_task !== undefined && (
                        <div data-testid="htn-current" style={{ marginBottom: 6 }}>
                            current: <span style={{ color: '#4ec9b0' }}>{idLabel(entity.current_task)}</span>
                            {entity.task_count !== undefined && ` (${entity.task_count} tasks)`}
                            {entity.is_complete && ' — complete'}
                        </div>
                    )}
                    {(entity.tasks ?? []).map((t) => {
                        const isCurrent = t.index === current && !t.done;
                        return (
                            <div key={t.index} data-testid="htn-task" data-done={t.done} data-current={isCurrent}
                                 style={{ opacity: t.done ? 0.45 : 1, color: isCurrent ? '#4ec9b0' : theme.text, fontWeight: isCurrent ? 600 : 400 }}>
                                {t.index + 1}. {idLabel(t.operator)}{t.params && t.params.length > 0 ? ` (${t.params.join(', ')})` : ''}
                            </div>
                        );
                    })}
                </div>
            )}
            <div style={{ padding: '6px 10px', borderTop: `1px solid ${theme.border}`, marginTop: 8 }}>
                <div data-testid="htn-history-toggle" onClick={() => setHistoryOpen((o) => !o)} style={{ cursor: 'pointer', color: theme.textMuted, fontSize: 10, textTransform: 'uppercase' }}>
                    {historyOpen ? '▾' : '▸'} Plan history ({history.length})
                </div>
                {historyOpen && history.map((h) => (
                    <div key={h.plan_index} data-testid="htn-history-entry" style={{ fontFamily: 'monospace', marginTop: 4 }}>
                        #{h.plan_index} f{h.start_frame}–{h.end_frame < 0 ? 'now' : `f${h.end_frame}`} [{h.reason}] {h.tasks.map(idLabel).join(' → ')}
                    </div>
                ))}
            </div>
        </div>
    );
}
