import { useState } from 'react';
import { TabBar, ConnectionStatus, EmptyState, useBridgeSubscribe, theme } from '@dia/editor-ui';
import type { Tab } from '@dia/editor-ui';
import { bridgeRequest } from './bridge';
import { useLiveConnection } from './useLiveConnection';
import { useAIStore } from './useAIStore';
import type { BudgetState, UtilityEntity, RulesEntity, HTNEntity } from './useAIStore';
import { BudgetTab } from './BudgetTab';
import { UtilityTab } from './UtilityTab';
import { RulesTab } from './RulesTab';
import { HTNTab } from './HTNTab';

type AITab = 'budget' | 'utility' | 'rules' | 'htn';

const AI_TABS: Tab[] = [
    { id: 'budget',  label: 'Budget' },
    { id: 'utility', label: 'UtilityAI' },
    { id: 'rules',   label: 'Rules' },
    { id: 'htn',     label: 'HTN' },
];

interface EntitiesPayload<T> { frame?: number; debug_only?: boolean; entities?: T[] }

export default function AIInspector() {
    const [activeTab, setActiveTab] = useState<AITab>('budget');
    const connectionState = useLiveConnection('ai_inspector', bridgeRequest);
    const isConnected = connectionState === 'connected';

    const setBudget  = useAIStore((s) => s.setBudget);
    const setUtility = useAIStore((s) => s.setUtility);
    const setRules   = useAIStore((s) => s.setRules);
    const setHTN     = useAIStore((s) => s.setHTN);
    const clearAll   = useAIStore((s) => s.clearAll);

    useBridgeSubscribe([
        { topic: 'ai_inspector.budget', handler: (d) => setBudget(d as BudgetState) },
        {
            topic: 'ai_inspector.utility_ai',
            handler: (d) => {
                const p = d as EntitiesPayload<UtilityEntity>;
                setUtility(p.frame ?? 0, p.entities ?? []);
            },
        },
        {
            topic: 'ai_inspector.rules',
            handler: (d) => {
                const p = d as EntitiesPayload<RulesEntity>;
                setRules(p.frame ?? 0, p.entities ?? [], p.debug_only === true);
            },
        },
        { topic: 'ai_inspector.htn', handler: (d) => setHTN((d as EntitiesPayload<HTNEntity>).entities ?? []) },
        {
            topic: 'ai_inspector.connection_state',
            handler: (d) => { if (!(d as { connected?: boolean })?.connected) clearAll(); },
        },
    ]);

    return (
        <div
            data-testid="ai-inspector"
            style={{
                fontFamily: "'Segoe UI', system-ui, sans-serif", background: theme.bg, color: theme.text,
                height: '100%', display: 'flex', flexDirection: 'column', fontSize: 12,
            }}
        >
            <div
                style={{
                    display: 'flex', alignItems: 'center', gap: 8, padding: '5px 10px',
                    background: theme.bgPanel, borderBottom: `1px solid ${theme.border}`,
                    flexShrink: 0, userSelect: 'none',
                }}
            >
                <ConnectionStatus state={isConnected ? 'connected' : 'disconnected'} compact />
                <span style={{ fontWeight: 600 }}>AI Inspector</span>
                <span style={{ color: theme.textMuted, fontSize: 10, marginLeft: 4 }}>DiaAIInspectorPlugin v1.0</span>
            </div>

            {!isConnected ? (
                <EmptyState message="No game connected" hint="Use the Game Connection panel in the toolbar to connect." />
            ) : (
                <>
                    <TabBar tabs={AI_TABS} activeTab={activeTab} onTabChange={(id) => setActiveTab(id as AITab)} />
                    <div data-testid="connected-content" style={{ flex: 1, overflow: 'auto', display: 'flex', flexDirection: 'column' }}>
                        {activeTab === 'budget'  && <div data-testid="tab-content-budget"  style={{ flex: 1 }}><BudgetTab /></div>}
                        {activeTab === 'utility' && <div data-testid="tab-content-utility" style={{ flex: 1 }}><UtilityTab /></div>}
                        {activeTab === 'rules'   && <div data-testid="tab-content-rules"   style={{ flex: 1 }}><RulesTab /></div>}
                        {activeTab === 'htn'     && <div data-testid="tab-content-htn"     style={{ flex: 1 }}><HTNTab /></div>}
                    </div>
                </>
            )}
        </div>
    );
}
