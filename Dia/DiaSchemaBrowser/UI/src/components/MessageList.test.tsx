import { describe, it, expect, vi } from 'vitest';
import { render, screen, fireEvent } from '@testing-library/react';
import { MessageList } from './MessageList';
import type { Message } from '../model';

// data-testid contract for the F7 smoke journey: sb-msg-list, sb-msg-<index> with data-message-id + aria-selected.
function msg(id: string): Message {
    return { id, router: 'broadcast', pass: 'primary', consumers: [], dupes: [] } as unknown as Message;
}

describe('MessageList test-id contract', () => {
    it('exposes the list root and one indexed row per message with its id', () => {
        render(<MessageList messages={[msg('A'), msg('B')]} selected="A" onSelect={vi.fn()} />);
        expect(screen.getByTestId('sb-msg-list')).toBeInTheDocument();
        expect(screen.getByTestId('sb-msg-0')).toHaveAttribute('data-message-id', 'A');
        expect(screen.getByTestId('sb-msg-1')).toHaveAttribute('data-message-id', 'B');
    });

    it('marks only the selected row with aria-selected=true', () => {
        render(<MessageList messages={[msg('A'), msg('B')]} selected="A" onSelect={vi.fn()} />);
        expect(screen.getByTestId('sb-msg-0')).toHaveAttribute('aria-selected', 'true');
        expect(screen.getByTestId('sb-msg-1')).toHaveAttribute('aria-selected', 'false');
    });

    it('selects a row on click', () => {
        const onSelect = vi.fn();
        render(<MessageList messages={[msg('A'), msg('B')]} selected="A" onSelect={onSelect} />);
        fireEvent.click(screen.getByTestId('sb-msg-1'));
        expect(onSelect).toHaveBeenCalledWith('B');
    });
});
