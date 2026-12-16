import { describe, it, expect, vi, beforeAll } from 'vitest';
import { render, screen, fireEvent, waitFor } from '@testing-library/react';

const request = vi.fn(async () => ({ data: { stdout: '2\n', stderr: '' } }));
vi.mock('@dia/editor-ui', async (importOriginal) => {
    const actual = await importOriginal<Record<string, unknown>>();
    return { ...actual, useBridgeRequest: () => request };
});

import { App } from './App';

// data-testid contract for the F7 smoke journey: pc-root, pc-input, pc-run, pc-output, pc-line-<kind>.
describe('Python console test-id contract', () => {
    beforeAll(() => { window.HTMLElement.prototype.scrollIntoView = vi.fn(); });

    it('exposes root, input, run, output and clear', () => {
        render(<App />);
        for (const id of ['pc-root', 'pc-input', 'pc-run', 'pc-output', 'pc-clear', 'pc-run-file']) {
            expect(screen.getByTestId(id)).toBeInTheDocument();
        }
    });

    it('runs the typed code and shows stdout under pc-line-stdout', async () => {
        render(<App />);
        fireEvent.change(screen.getByTestId('pc-input'), { target: { value: '1+1' } });
        fireEvent.click(screen.getByTestId('pc-run'));
        await waitFor(() => expect(screen.getByTestId('pc-line-stdout')).toHaveTextContent('2'));
        expect(request).toHaveBeenCalledWith('python_console.execute', { code: '1+1' });
        expect(screen.getByTestId('pc-line-echo')).toHaveTextContent('>>> 1+1');
    });
});
