// Response shapes of the VisionX V1 firmware HTTP API (v1; firmware
// 1.4.0), from lib/ApiFormat/ApiJson.cpp and lib/HttpApi/HttpApi.cpp. The
// Bluetooth session returns the same JSON (lib/BleLink/BleSession.cpp).
// Fields the website reads are typed; `null` means "unknown" in the
// firmware's JSON.

export interface DeviceInfo {
  name: string;
  apiVersion: number;
  firmware: string;
  authRequired: boolean;
  pairingCodeExists: boolean;
  /** Bluetooth session info only: "ble", the JSON request protocol and the framing version. */
  transport?: string;
  protocol?: number;
  framing?: number;
}

export type OperatingState = 'Booting' | 'Idle' | 'Capturing' | 'Saving' | 'Transferring' | 'Recording' | 'Fault' | string;

export interface RecordingStatus {
  active: boolean;
  /** 1.4.0: a stop was requested (second 3 s hold); the file is being finalized. */
  stopping?: boolean;
  frames: number;
  elapsedMs: number;
  durationMs: number;
}

export interface WifiStatus {
  state: string;
  connected: boolean;
  ssid: string;
  ipv4: string;
  rssiDbm: number | null;
  channel: number | null;
  connectedForMs: number | null;
  reconnectCount: number;
  lastError: string;
}

export interface SelectionStatus {
  mode: NetworkMode;
  manualSlot: number | null;
  policyState: string;
  savedCount: number;
  currentSlot: number | null;
  scanCount: number;
  waitRemainingMs: number;
}

export interface GatewayQuality {
  known: boolean;
  latencyMs: number | null;
  lossPercent: number | null;
  ageMs: number | null;
}

export interface InternetStatus {
  state: 'Unknown' | 'Testing' | 'Reachable' | 'Unreachable' | string;
  ageMs: number | null;
}

export interface SetupStatus {
  phase: 'Off' | 'Scanning' | 'Starting' | 'Active' | 'Failed' | string;
  ssid: string;
}

export interface NetworkStatus {
  wifi: WifiStatus;
  selection: SelectionStatus;
  gateway: GatewayQuality;
  internet: InternetStatus;
  mdns: { active: boolean; hostname: string };
  setup?: SetupStatus;
  /** Clients of the glasses: WebSocket count, last HTTP request, authenticated Bluetooth client (1.3). */
  clients?: { webSocket: number; lastRequestAgeMs: number | null; bluetooth?: number };
}

export interface ErrorRecord {
  sequence: number;
  timeMs: number;
  source: string;
  severity: string;
  event: string;
  code: number;
  codeName: string;
}

export interface DeviceStatus {
  apiVersion: number;
  device: {
    state: OperatingState;
    uptimeMs: number;
    firmware: string;
    fault: string;
    photosSaved: number;
    captureFailures: number;
    saveFailures: number;
    requestsRejected: number;
    lastPhotoId: number | null;
    /** 1.4.0: the last video saved in this boot (null = none). */
    lastVideoId?: number | null;
    recording?: RecordingStatus;
  };
  camera: { state: string; lastError: string; captureFailures: number; sensorPid: number };
  storage: {
    state: string;
    lastResult: string;
    cardType: string;
    totalBytes: number | null;
    freeBytes: number | null;
    imageCount: number | null;
    lastSavedName: string;
    videoCount?: number | null;
    /** Protocol v2. */
    cardId?: string | null;
    metadataReady?: boolean;
    metadataErrors?: number;
  };
  display: {
    state: string;
    lastError: string;
    panelFound: boolean;
    address: number | null;
    framesPresented: number;
    renderFailures: number;
    textPaged: boolean;
    imageShown?: boolean;
    /** 1.4.0: the AI answer window on the OLED (whole-answer page, 0-based), or null. */
    answer?: { id: number; page: number; pages: number } | null;
    width?: number;
    height?: number;
    /** Protocol v2: panel recovery after I2C faults. */
    initFailures?: number;
    recoveryAttempts?: number;
    recoveries?: number;
    retryDelayMs?: number;
  };
  input?: {
    touch: {
      state: string;
      lastError: string;
      polarityProvisional: boolean;
      gestures: string;
      /** Protocol v2: edges replayed from the interrupt queue, and its overflows. */
      edgesReplayed?: number;
      edgeOverflows?: number;
      droppedEvents?: number;
      rejectedGlitches?: number;
    };
    encoder: { position: number; pressed: boolean };
  };
  network?: NetworkStatus;
  errors: { warnings: number; errors: number; criticals: number; recent: ErrorRecord[] };
  /** Protocol v2: the glasses' clock (valid once set over Wi-Fi). */
  time?: { valid: boolean; epochMs: number | null };
  /** Protocol v2: encoder long presses. */
  analysis?: { inFlight: boolean; requests: number; ignoredWhileInFlight: number };
  /** Protocol v2 (PROTOCOL.md): memory, task stacks and main-loop health. */
  diagnostics?: DeviceDiagnostics;
}

export interface DeviceDiagnostics {
  internalHeapFreeBytes: number;
  internalHeapMinFreeBytes: number;
  internalLargestFreeBlockBytes: number;
  /** null until the first read. */
  psramFreeBytes: number | null;
  /** Bytes never used per task; null when the task does not run. */
  stackFreeBytes: { loop: number | null; http: number | null; ble: number | null };
  loopMaxMs: number;
  loopStalls: number;
  loopStallThresholdMs: number;
  loopWatchdog: boolean;
}

export type NetworkMode = 'automatic' | 'phonePriority' | 'manual';

export interface SavedNetwork {
  slot: number;
  ssid: string;
  phoneHotspot: boolean;
  open: boolean;
  successes: number;
  current: boolean;
  gateway?: { latencyMs: number; lossPercent: number } | null;
  score?: number | null;
}

export interface ScannedNetwork {
  ssid: string;
  rssiDbm: number;
  channel: number;
  secured: boolean;
  saved: boolean;
}

export interface NetworkDetails extends NetworkStatus {
  mode: NetworkMode;
  manualSlot: number | null;
  saved: SavedNetwork[];
  scan: { id: number; networks: ScannedNetwork[] } | null;
}

export interface PhotoInfo {
  id: number;
  name: string;
  sizeBytes: number;
}

export interface DisplayTextResult {
  ok: boolean;
  cleared: boolean;
  /** Paged OLED pages (3 lines + indicator): 0 when the text fits one screen or was cleared (PROTOCOL.md 6.6). */
  pages: number;
  truncatedOnDisplay: boolean;
}

/**
 * The screens the OLED shows for a text reply or a DISPLAY_UPDATE event. The
 * firmware's `pages` counts paged pages only, so text that fits one screen
 * reports 0: screens = max(pages, 1) for non-empty text, 0 when cleared.
 */
export function textScreens(r: { pages?: unknown; cleared?: unknown }): number {
  if (r.cleared === true) return 0;
  return Math.max(Number(r.pages) || 0, 1);
}

/**
 * One WebSocket event. Every event has `event`, `timeMs` and `source`.
 * Firmware 1.4.0 adds ANALYZE_MEDIA {photoId|null, videoId|null, requestId}
 * (encoder long press), DISPLAY_PAGE_REQUEST {answerId, page, direction}
 * (scrolled past an answer window) and VIDEO_STOPPING {elapsedMs} (second
 * 3 s hold; the video is being finalized). There is no standby any more.
 */
export interface DeviceEvent {
  event: string;
  timeMs?: number;
  source?: string;
  [field: string]: unknown;
}

/** Firmware limits (API.md, HttpApi.cpp). */
export const LIMITS = {
  displayTextBytes: 480,
  displayDurationMaxMs: 600_000,
  bitmapPagesMax: 8,
  bitmapPageBytes: 1024,
  videoMinMs: 1_000,
  videoMaxMs: 30_000,
  videoDefaultMs: 10_000,
} as const;
