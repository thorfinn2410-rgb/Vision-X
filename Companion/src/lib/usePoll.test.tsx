import { act, renderHook } from '@testing-library/react';
import { afterEach, beforeEach, describe, expect, it, vi } from 'vitest';
import { usePoll } from './usePoll';

let visibility: DocumentVisibilityState = 'visible';

function setVisibility(v: DocumentVisibilityState) {
  visibility = v;
  document.dispatchEvent(new Event('visibilitychange'));
}

beforeEach(() => {
  vi.useFakeTimers();
  visibility = 'visible';
  Object.defineProperty(document, 'visibilityState', { configurable: true, get: () => visibility });
});
afterEach(() => {
  vi.useRealTimers();
});

describe('usePoll', () => {
  it('runs at once, then every interval, and stops when its section is hidden', async () => {
    const task = vi.fn(async () => {});
    const { rerender, unmount } = renderHook(({ enabled }) => usePoll(task, 1000, enabled), { initialProps: { enabled: true } });
    await act(async () => {});
    expect(task).toHaveBeenCalledTimes(1);
    await act(async () => {
      await vi.advanceTimersByTimeAsync(3000);
    });
    expect(task).toHaveBeenCalledTimes(4);
    rerender({ enabled: false }); // the section was hidden
    await act(async () => {
      await vi.advanceTimersByTimeAsync(5000);
    });
    expect(task).toHaveBeenCalledTimes(4);
    rerender({ enabled: true }); // shown again: at once
    await act(async () => {});
    expect(task).toHaveBeenCalledTimes(5);
    unmount();
    await act(async () => {
      await vi.advanceTimersByTimeAsync(5000);
    });
    expect(task).toHaveBeenCalledTimes(5);
  });

  it('pauses while the browser tab is hidden and runs at once when it is shown', async () => {
    const task = vi.fn(async () => {});
    renderHook(() => usePoll(task, 1000));
    await act(async () => {});
    expect(task).toHaveBeenCalledTimes(1);
    act(() => setVisibility('hidden'));
    await act(async () => {
      await vi.advanceTimersByTimeAsync(10_000);
    });
    expect(task).toHaveBeenCalledTimes(1); // the pending tick found the tab hidden and stopped
    act(() => setVisibility('visible'));
    await act(async () => {});
    expect(task).toHaveBeenCalledTimes(2);
  });

  it('never overlaps a slow run', async () => {
    let finish: () => void = () => {};
    const task = vi.fn(() => new Promise<void>((r) => (finish = r)));
    renderHook(() => usePoll(task, 1000));
    await act(async () => {
      await vi.advanceTimersByTimeAsync(5000);
    });
    expect(task).toHaveBeenCalledTimes(1);
    await act(async () => {
      finish();
      await vi.advanceTimersByTimeAsync(1000);
    });
    expect(task).toHaveBeenCalledTimes(2);
  });
});
