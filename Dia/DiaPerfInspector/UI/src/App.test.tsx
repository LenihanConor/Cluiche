import { describe, it, expect, beforeEach, vi } from 'vitest';
import { render, screen, act } from '@testing-library/react';
import userEvent from '@testing-library/user-event';
import App from './App';
import { subscribePerfTiming, usePerfTimingStore } from './usePerfTimingStore';

function postDia(topic: string, data: unknown) {
    window.dispatchEvent(new MessageEvent('message', { data: { __dia: true, topic, data } }));
}

beforeEach(() => {
    usePerfTimingStore.getState().clear();
    vi.spyOn(window.parent, 'postMessage').mockImplementation(() => {});
});

describe('perf.timing store', () => {
    it('applies a perf.timing push', () => {
        const off = subscribePerfTiming();
        postDia('perf_inspector.timing', {
            scale: 1, windowSec: 10, unavailable: [],
            units: [{ unit: 'Main', hz: 60, samples: 600, tick: [1, 2], modules: ['A'], ewma: [0.5], p95: [0.9] }],
        });
        const t = usePerfTimingStore.getState().timing;
        expect(t?.units[0].unit).toBe('Main');
        expect(t?.units[0].tick[1]).toBe(2);
        off();
    });
});

describe('App shell UI contract (EditorAutomation F7)', () => {
    it('renders the root and toggles tabs through pi-tab-* ids', async () => {
        const user = userEvent.setup();
        render(<App />);
        expect(screen.getByTestId('pi-root')).toBeInTheDocument();
        expect(screen.getByTestId('pi-tab-frames')).toHaveAttribute('aria-selected', 'true');
        await user.click(screen.getByTestId('pi-tab-workers'));
        expect(screen.getByTestId('pi-tab-workers')).toHaveAttribute('aria-selected', 'true');
        expect(screen.getByTestId('pi-tab-frames')).toHaveAttribute('aria-selected', 'false');
    });
});

describe('App shell', () => {
    it('renders the disconnected banner and lanes area with no lane rows', () => {
        render(<App />);
        expect(screen.getByTestId('connection-banner')).toHaveAttribute('data-state', 'disconnected');
        expect(screen.getByTestId('lanes')).toBeInTheDocument();
        expect(screen.queryAllByTestId('lane-row')).toHaveLength(0);
    });

    it('renders the connected banner after a connection_state push', async () => {
        render(<App />);
        await act(async () => { postDia('perf_inspector.connection_state', { connected: true }); });
        expect(screen.getByTestId('connection-banner')).toHaveAttribute('data-state', 'connected');
        expect(usePerfTimingStore.getState().connectionState).toBe('connected');
    });
});

describe('App tabs', () => {
    it('opens on Frames and keeps the Frames content', () => {
        render(<App />);
        expect(screen.getByRole('tab', { name: 'Frames' })).toHaveAttribute('aria-selected', 'true');
        expect(screen.getByTestId('lanes')).toBeInTheDocument();
        expect(screen.queryByTestId('workers-view')).toBeNull();
    });

    it('switches to Workers and back without losing the connection banner', async () => {
        render(<App />);
        await userEvent.click(screen.getByRole('tab', { name: 'Workers' }));
        expect(screen.getByTestId('workers-view')).toBeInTheDocument();
        expect(screen.queryByTestId('lanes')).toBeNull();
        expect(screen.getByTestId('connection-banner')).toBeInTheDocument();
        expect(screen.getByRole('tab', { name: 'Workers' })).toHaveAttribute('aria-selected', 'true');
        await userEvent.click(screen.getByRole('tab', { name: 'Frames' }));
        expect(screen.getByTestId('lanes')).toBeInTheDocument();
        expect(screen.queryByTestId('workers-view')).toBeNull();
    });
});
