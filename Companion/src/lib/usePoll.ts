import { useEffect, useRef } from 'react';

/**
 * Runs `task` at once and then every `ms` while `enabled` (a hidden section
 * passes false) and the browser tab is visible. While the tab is hidden it
 * stops; when it is shown again it runs at once. Runs never overlap.
 */
export function usePoll(task: () => unknown, ms: number, enabled = true): void {
  const latest = useRef(task);
  useEffect(() => {
    latest.current = task;
  });
  useEffect(() => {
    if (!enabled) return;
    let stopped = false;
    let running = false;
    let timer: ReturnType<typeof setTimeout> | null = null;
    const tick = async () => {
      timer = null;
      if (stopped || running || document.visibilityState === 'hidden') return; // resumes on visibilitychange
      running = true;
      try {
        await latest.current();
      } catch {
        /* the task shows its own errors */
      } finally {
        running = false;
      }
      if (!stopped && timer === null) timer = setTimeout(() => void tick(), ms);
    };
    const onVisibility = () => {
      if (document.visibilityState === 'visible' && timer === null && !running) void tick();
    };
    void tick();
    document.addEventListener('visibilitychange', onVisibility);
    return () => {
      stopped = true;
      if (timer) clearTimeout(timer);
      document.removeEventListener('visibilitychange', onVisibility);
    };
  }, [ms, enabled]);
}
