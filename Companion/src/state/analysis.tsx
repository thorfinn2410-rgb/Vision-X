// AI state shared by the sections: the gateway's AI status (model, key set
// or not, statuses, media defaults), the job AI History shows, the library
// item Media Library opens, and the first-request warnings already given.

import { createContext, useCallback, useContext, useEffect, useMemo, useState, type ReactNode } from 'react';
import { getAiStatus, type AiStatus, type ProviderId } from '../api/ai';
import { useConnection } from './connection';

interface AnalysisContextValue {
  ai: AiStatus | null;
  aiError: string | null;
  refreshAi(): Promise<void>;
  /** Takes a status the gateway returned after a settings or key change. */
  applyAi(status: AiStatus): void;
  /** The job shown in AI History (set when a run starts elsewhere, e.g. Media Library → Analyze now). */
  focusJobId: string | null;
  setFocusJobId(id: string | null): void;
  /** The library item Media Library opens (set by a media link in AI History). */
  focusMediaKey: string | null;
  setFocusMediaKey(key: string | null): void;
  /**
   * Providers the user was already warned about in this tab (the warning
   * before the first external request). Memory only: a reload warns again.
   */
  acknowledged: Set<ProviderId>;
}

const AnalysisContext = createContext<AnalysisContextValue | null>(null);

export function AnalysisProvider({ children }: { children: ReactNode }) {
  const conn = useConnection();
  const [ai, setAi] = useState<AiStatus | null>(null);
  const [aiError, setAiError] = useState<string | null>(null);
  const [focusJobId, setFocusJobId] = useState<string | null>(null);
  const [focusMediaKey, setFocusMediaKey] = useState<string | null>(null);
  const [acknowledged] = useState(() => new Set<ProviderId>());

  const refreshAi = useCallback(async () => {
    try {
      setAi(await getAiStatus());
      setAiError(null);
    } catch (err) {
      setAiError(err instanceof Error ? err.message : 'The AI status is unknown.');
    }
  }, []);
  const applyAi = useCallback((status: AiStatus) => {
    setAi(status);
    setAiError(null);
  }, []);
  useEffect(() => {
    void refreshAi();
  }, [refreshAi]);

  // A phone gets /ai/status only with the pairing code: load it again once paired.
  const onWifi = conn.phase === 'connected' && conn.transport === 'wifi';
  useEffect(() => {
    if (onWifi) void refreshAi();
  }, [onWifi, refreshAi]);

  const value = useMemo(
    () => ({ ai, aiError, refreshAi, applyAi, focusJobId, setFocusJobId, focusMediaKey, setFocusMediaKey, acknowledged }),
    [ai, aiError, refreshAi, applyAi, focusJobId, focusMediaKey, acknowledged],
  );
  return <AnalysisContext.Provider value={value}>{children}</AnalysisContext.Provider>;
}

export function useAnalysis(): AnalysisContextValue {
  const value = useContext(AnalysisContext);
  if (!value) throw new Error('AnalysisProvider is missing');
  return value;
}
