import { createContext, useContext, useEffect, useRef, useSyncExternalStore, type ReactNode } from 'react';
import { setCompanionAuth } from '../api/companion';
import type { DeviceEvent } from '../api/types';
import { BLETransport } from '../transport/BLETransport';
import { ConnectionManager, type ConnectionState } from '../transport/ConnectionManager';
import { WiFiTransport } from '../transport/WiFiTransport';

const ConnectionContext = createContext<ConnectionManager | null>(null);

function safeStorage(kind: 'sessionStorage' | 'localStorage'): Storage | null {
  try {
    return window[kind];
  } catch {
    return null; // blocked (privacy settings)
  }
}

export function createDefaultManager(): ConnectionManager {
  return new ConnectionManager({
    transports: { wifi: new WiFiTransport(), ble: new BLETransport() },
    storage: safeStorage('sessionStorage'),
    preferences: safeStorage('localStorage'),
  });
}

export function ConnectionProvider({ manager, children }: { manager: ConnectionManager; children: ReactNode }) {
  useEffect(() => {
    setCompanionAuth(() => manager.gatewayAuthHeader());
    void manager.start();
    const detach = manager.attachBrowserEvents();
    return () => {
      detach();
      manager.dispose();
    };
  }, [manager]);

  return <ConnectionContext.Provider value={manager}>{children}</ConnectionContext.Provider>;
}

export function useManager(): ConnectionManager {
  const manager = useContext(ConnectionContext);
  if (!manager) throw new Error('ConnectionProvider is missing');
  return manager;
}

export function useConnection(): ConnectionState {
  const manager = useManager();
  return useSyncExternalStore(manager.subscribe, manager.getState);
}

/** Calls `handler` for each device event; the latest handler is always used. */
export function useDeviceEvents(handler: (event: DeviceEvent) => void): void {
  const manager = useManager();
  const ref = useRef(handler);
  ref.current = handler;
  useEffect(() => manager.onEvent((event) => ref.current(event)), [manager]);
}
