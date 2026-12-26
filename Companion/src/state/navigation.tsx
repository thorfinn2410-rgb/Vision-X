import { createContext, useContext, type ReactNode } from 'react';

export const SECTIONS = [
  { id: 'overview', label: 'Overview' },
  { id: 'media', label: 'Media Library' },
  { id: 'prompt', label: 'Prompt Studio' },
  { id: 'settings', label: 'Connection & AI Settings' },
  { id: 'history', label: 'AI History' },
] as const;

export type SectionId = (typeof SECTIONS)[number]['id'];

/** Where a link points: a section, and optionally a panel in it (its element id). */
export interface Target {
  section: SectionId;
  anchor: string | null;
}

/**
 * Old section links still open the matching section: the four aliases from
 * 1.0, and the sections that became panels (Camera, Display, Diagnostics).
 */
const ALIASES: Record<string, Target> = {
  device: { section: 'overview', anchor: null },
  camera: { section: 'overview', anchor: 'quick' },
  library: { section: 'media', anchor: null },
  studio: { section: 'prompt', anchor: null },
  jobs: { section: 'history', anchor: null },
  display: { section: 'settings', anchor: 'oled' },
  diagnostics: { section: 'settings', anchor: 'diagnostics' },
};

export function targetFromHash(hash: string): Target {
  const id = hash.replace(/^#/, '');
  const section = SECTIONS.find((s) => s.id === id)?.id;
  if (section) return { section, anchor: null };
  return ALIASES[id] ?? { section: 'overview', anchor: null };
}

export function sectionFromHash(hash: string): SectionId {
  return targetFromHash(hash).section;
}

const NavigationContext = createContext<(id: SectionId, anchor?: string) => void>(() => {});
const ActiveContext = createContext<boolean>(true);
const CurrentContext = createContext<SectionId>('overview');

export function NavigationProvider({ go, current, children }: { go: (id: SectionId, anchor?: string) => void; current: SectionId; children: ReactNode }) {
  return (
    <NavigationContext.Provider value={go}>
      <CurrentContext.Provider value={current}>{children}</CurrentContext.Provider>
    </NavigationContext.Provider>
  );
}

/** Wraps one section: whether it is the one shown (hidden sections stop polling). */
export function SectionActive({ active, children }: { active: boolean; children: ReactNode }) {
  return <ActiveContext.Provider value={active}>{children}</ActiveContext.Provider>;
}

/** Opens another section, optionally scrolled to one of its panels (e.g. "pair in Settings"). */
export function useNavigate(): (id: SectionId, anchor?: string) => void {
  return useContext(NavigationContext);
}

/** Whether the section this component is in is the one shown. */
export function useSectionActive(): boolean {
  return useContext(ActiveContext);
}

/** The section shown now. */
export function useCurrentSection(): SectionId {
  return useContext(CurrentContext);
}
