// The light global status poll: the gateway's health and its overview
// (GET /gateway/health, GET /gateway/overview). Every 3 s while Overview is
// shown, every 15 s otherwise, nothing while the browser tab is hidden.

import { createContext, useCallback, useContext, useMemo, useState, type ReactNode } from 'react';
import { getHealth, getOverview, type GatewayHealth, type Overview } from '../api/companion';
import { ApiError } from '../api/errors';
import { usePoll } from '../lib/usePoll';
import { useDeviceEvents } from './connection';
import { useCurrentSection } from './navigation';

export interface GatewayStatus {
  /** False until the first check finished. */
  checked: boolean;
  /** null: the local server did not answer. */
  health: GatewayHealth | null;
  overview: Overview | null;
  overviewError: string | null;
  /** When the overview was read (this browser's clock). */
  at: number | null;
  refresh(): Promise<void>;
}

const StatusContext = createContext<GatewayStatus | null>(null);

export const FAST_MS = 3_000;
export const SLOW_MS = 15_000;

export function GatewayStatusProvider({ children }: { children: ReactNode }) {
  const section = useCurrentSection();
  const [checked, setChecked] = useState(false);
  const [health, setHealth] = useState<GatewayHealth | null>(null);
  const [overview, setOverview] = useState<Overview | null>(null);
  const [overviewError, setOverviewError] = useState<string | null>(null);
  const [at, setAt] = useState<number | null>(null);

  const refresh = useCallback(async () => {
    const h = await getHealth();
    setHealth(h);
    if (h) {
      try {
        setOverview(await getOverview());
        setOverviewError(null);
        setAt(Date.now());
      } catch (err) {
        setOverviewError(err instanceof ApiError ? err.message : 'The overview could not be read.');
      }
    } else {
      setOverview(null);
    }
    setChecked(true);
  }, []);

  usePoll(refresh, section === 'overview' ? FAST_MS : SLOW_MS);
  useDeviceEvents((e) => {
    if (e.event === 'ANALYZE_MEDIA' || e.event === 'CAPTURE_COMPLETE' || e.event === 'VIDEO_COMPLETE') void refresh();
  });

  const value = useMemo(() => ({ checked, health, overview, overviewError, at, refresh }), [checked, health, overview, overviewError, at, refresh]);
  return <StatusContext.Provider value={value}>{children}</StatusContext.Provider>;
}

export function useGatewayStatus(): GatewayStatus {
  const value = useContext(StatusContext);
  if (!value) throw new Error('GatewayStatusProvider is missing');
  return value;
}
