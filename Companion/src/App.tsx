import { useCallback, useEffect, useRef, useState, type KeyboardEvent } from 'react';
import { ConnectionPill } from './components/ConnectionPill';
import { HistorySection } from './sections/HistorySection';
import { MediaSection } from './sections/MediaSection';
import { OverviewSection } from './sections/OverviewSection';
import { PromptSection } from './sections/PromptSection';
import { SettingsSection } from './sections/SettingsSection';
import { useConnection, useManager } from './state/connection';
import { NavigationProvider, SECTIONS, SectionActive, targetFromHash, type SectionId, type Target } from './state/navigation';
import { GatewayStatusProvider } from './state/status';

export const TABS = SECTIONS;
export type TabId = SectionId;

function initialTarget(): Target {
  return targetFromHash(typeof location !== 'undefined' ? location.hash : '');
}

/** The glasses' status: every 3 s where it is shown (Overview, Settings → Diagnostics), else every 15 s (events refresh it too). */
const DEVICE_POLL_MS: Record<TabId, number> = { overview: 3_000, settings: 3_000, media: 15_000, prompt: 15_000, history: 15_000 };

/** Whether a CSS media query matches (false where matchMedia is missing, e.g. tests). */
function useMediaQuery(query: string): boolean {
  const get = () => typeof window !== 'undefined' && typeof window.matchMedia === 'function' && window.matchMedia(query).matches;
  const [matches, setMatches] = useState(get);
  useEffect(() => {
    if (typeof window.matchMedia !== 'function') return;
    const list = window.matchMedia(query);
    const onChange = () => setMatches(list.matches);
    list.addEventListener('change', onChange);
    return () => list.removeEventListener('change', onChange);
  }, [query]);
  return matches;
}

const PREV_KEYS = new Set(['ArrowLeft', 'ArrowUp']);
const NEXT_KEYS = new Set(['ArrowRight', 'ArrowDown']);

export function App() {
  const conn = useConnection();
  const manager = useManager();
  const [tab, setTab] = useState<TabId>(() => initialTarget().section);
  // Sections stay mounted once visited, so their state survives tab switches (hidden ones stop polling).
  const [visited, setVisited] = useState<Set<TabId>>(() => new Set([initialTarget().section]));
  // A panel to scroll to once its section has rendered (old #display, #diagnostics links).
  const [anchor, setAnchor] = useState<string | null>(() => initialTarget().anchor);
  const tabRefs = useRef<Record<string, HTMLButtonElement | null>>({});

  const current = useRef<TabId>(tab);
  const go = useCallback((id: TabId, to: string | null = null, focus = false) => {
    if (id !== current.current && !to) window.scrollTo({ top: 0 }); // a section opens at its top
    current.current = id;
    setTab(id);
    setAnchor(to);
    setVisited((v) => (v.has(id) ? v : new Set(v).add(id)));
    history.replaceState(null, '', `#${id}`);
    const button = tabRefs.current[id];
    if (focus) button?.focus();
    // Phone tab strip: bring the chosen tab into view sideways (never scrolls the page).
    const strip = button?.parentElement;
    if (button && strip && strip.scrollWidth > strip.clientWidth) {
      const left = button.offsetLeft - strip.offsetLeft;
      if (left < strip.scrollLeft || left + button.offsetWidth > strip.scrollLeft + strip.clientWidth) strip.scrollLeft = Math.max(0, left - 16);
    }
  }, []);

  useEffect(() => {
    const onHash = () => {
      const t = initialTarget();
      go(t.section, t.anchor);
    };
    window.addEventListener('hashchange', onHash);
    return () => window.removeEventListener('hashchange', onHash);
  }, [go]);
  // An old link (#camera, #display, #diagnostics) shows its new section's address.
  useEffect(() => {
    if (location.hash.replace(/^#/, '') !== current.current) history.replaceState(null, '', `#${current.current}`);
  }, []);

  useEffect(() => {
    if (!anchor) return;
    const timer = setTimeout(() => {
      document.getElementById(`${anchor}-title`)?.scrollIntoView?.({ block: 'start' });
      setAnchor(null);
    }, 0);
    return () => clearTimeout(timer);
  }, [anchor, tab]);

  useEffect(() => {
    manager.setPollMs(DEVICE_POLL_MS[tab]);
  }, [manager, tab]);

  const onTabKey = (e: KeyboardEvent<HTMLButtonElement>, index: number) => {
    const next = NEXT_KEYS.has(e.key) ? index + 1 : PREV_KEYS.has(e.key) ? index - 1 : e.key === 'Home' ? 0 : e.key === 'End' ? TABS.length - 1 : null;
    if (next === null) return;
    e.preventDefault();
    go(TABS[(next + TABS.length) % TABS.length].id, null, true);
  };

  const connected = conn.phase === 'connected';
  const sidebar = useMediaQuery('(min-width: 900px)');

  return (
    <NavigationProvider go={go} current={tab}>
      <GatewayStatusProvider>
      <div className="app">
        <header className="topbar">
          <div className="brand">
            <span className="brand-mark" aria-hidden="true" />
            <span className="brand-name">VisionX</span>
            <span className="brand-model">V1</span>
            {conn.info ? <span className="brand-sub">{conn.address}</span> : null}
          </div>
          <div className="topbar-status">
            {connected ? <span className="transport-tag">{conn.transport === 'wifi' ? 'Wi-Fi' : 'Bluetooth'}</span> : null}
            <ConnectionPill state={conn} />
          </div>
        </header>

        <div className="shell">
          <nav className="tabs" role="tablist" aria-label="Sections" aria-orientation={sidebar ? 'vertical' : 'horizontal'}>
            {TABS.map((t, i) => (
              <button
                key={t.id}
                ref={(el) => {
                  tabRefs.current[t.id] = el;
                }}
                id={`tab-${t.id}`}
                role="tab"
                type="button"
                className="tab"
                aria-selected={tab === t.id}
                aria-controls={`panel-${t.id}`}
                tabIndex={tab === t.id ? 0 : -1}
                onClick={() => go(t.id)}
                onKeyDown={(e) => onTabKey(e, i)}
              >
                {t.label}
              </button>
            ))}
          </nav>

          <main className="main">
            {TABS.map((t) =>
              visited.has(t.id) ? (
                <div key={t.id} id={`panel-${t.id}`} role="tabpanel" aria-labelledby={`tab-${t.id}`} hidden={tab !== t.id} className="tabpanel">
                  <SectionActive active={tab === t.id}>
                    {t.id === 'overview' ? <OverviewSection /> : null}
                    {t.id === 'media' ? <MediaSection /> : null}
                    {t.id === 'prompt' ? <PromptSection /> : null}
                    {t.id === 'settings' ? <SettingsSection /> : null}
                    {t.id === 'history' ? <HistorySection /> : null}
                  </SectionActive>
                </div>
              ) : null,
            )}
          </main>
        </div>
      </div>
      </GatewayStatusProvider>
    </NavigationProvider>
  );
}
