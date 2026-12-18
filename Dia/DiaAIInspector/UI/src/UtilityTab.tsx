import { useState } from 'react';
import { EmptyState, theme } from '@dia/editor-ui';
import { useAIStore, idLabel, pickWinner } from './useAIStore';
import { EntitySelect, resolveSelected } from './EntitySelect';

export function UtilityTab() {
    const entities = useAIStore((s) => s.utility);
    const history = useAIStore((s) => s.winnerHistory);
    const [selectedId, setSelectedId] = useState<number | null>(null);

    if (entities.length === 0) return <EmptyState message="No UtilityAI entities" hint="No entity with a UtilitySetComponent was published." />;

    const entity = resolveSelected(entities, selectedId)!;
    const winner = pickWinner(entity);
    const changes = history[entity.id] ?? [];

    return (
        <div data-testid="utility-tab">
            <EntitySelect entities={entities} selectedId={selectedId} onSelect={setSelectedId} />
            <div style={{ padding: '0 10px' }}>
                {entity.actions.map((a) => {
                    const isWinner = winner !== undefined && a.id === winner.id;
                    const eligible = a.eligible !== false;
                    const cooldown = a.cooldown_remaining ?? 0;
                    return (
                        <div key={String(a.id)} data-testid="utility-row" data-winner={isWinner} data-eligible={eligible}
                             style={{ marginBottom: 6, opacity: eligible ? 1 : 0.45 }}>
                            <div style={{ display: 'flex', justifyContent: 'space-between', fontFamily: 'monospace' }}>
                                <span style={{ color: isWinner ? '#4ec9b0' : theme.text }}>{idLabel(a.id)}{isWinner ? '  ◀ winner' : ''}</span>
                                <span>{a.score.toFixed(2)}</span>
                            </div>
                            <div style={{ background: theme.bgPanel, height: 8, borderRadius: 2 }}>
                                <div data-testid="utility-bar" style={{
                                    width: `${Math.max(0, Math.min(1, a.score)) * 100}%`, height: 8, borderRadius: 2,
                                    background: isWinner ? '#4ec9b0' : '#0e639c',
                                }} />
                            </div>
                            {cooldown > 0 && <div data-testid="utility-cooldown" style={{ color: '#ce9178', fontSize: 10 }}>cooldown {cooldown.toFixed(1)}s</div>}
                        </div>
                    );
                })}
            </div>
            <div style={{ padding: '6px 10px', borderTop: `1px solid ${theme.border}` }}>
                <div style={{ color: theme.textMuted, fontSize: 10, textTransform: 'uppercase' }}>Winner history</div>
                {changes.length === 0 ? <div style={{ color: theme.textMuted }}>none yet</div> : (
                    <div data-testid="winner-history" style={{ fontFamily: 'monospace' }}>
                        {[...changes].reverse().map((c, i) => (
                            <div key={i} data-testid="winner-change">f{c.frame} → {c.winner} ({c.score.toFixed(2)})</div>
                        ))}
                    </div>
                )}
            </div>
        </div>
    );
}
