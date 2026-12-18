import { theme } from '@dia/editor-ui';
import { entityLabel } from './useAIStore';

export interface EntitySelectProps {
    entities: { id: number; name?: string }[];
    selectedId: number | null;
    onSelect: (id: number) => void;
}

/** Entity picker shared by the Utility / Rules / HTN tabs. Falls back to the first entity when nothing is selected. */
export function EntitySelect({ entities, selectedId, onSelect }: EntitySelectProps) {
    const value = entities.some((e) => e.id === selectedId) ? selectedId : entities[0]?.id;
    return (
        <select
            data-testid="entity-select"
            value={value ?? ''}
            onChange={(e) => onSelect(Number(e.target.value))}
            style={{
                background: theme.bgPanel, color: theme.text, border: `1px solid ${theme.border}`,
                borderRadius: 3, padding: '2px 6px', fontSize: 11, margin: 6,
            }}
        >
            {entities.map((e) => (
                <option key={e.id} value={e.id}>{entityLabel(e)}</option>
            ))}
        </select>
    );
}

/** Resolve the selected entity (first one when the stored id is stale or null). */
export function resolveSelected<T extends { id: number }>(entities: T[], selectedId: number | null): T | undefined {
    return entities.find((e) => e.id === selectedId) ?? entities[0];
}
