// One error type for everything the website calls: the gateway, the device
// (through the gateway) and the AI adapter. All three use the envelope
// { "error": { "code", "message" } }.

export type ErrorKind =
  | 'auth' // 401: missing or wrong pairing code
  | 'locked' // 429 TooManyAttempts
  | 'notPaired' // 503 NotPaired: the device has no pairing code yet
  | 'notConnected' // the gateway has no device selected
  | 'unreachable' // the device or the gateway cannot be reached
  | 'timeout'
  | 'device' // the device answered with an error
  | 'ai' // the AI adapter answered with an error
  | 'unsupported' // not possible on this transport or browser (e.g. media over Bluetooth)
  | 'bluetooth'; // the Bluetooth link failed (chooser cancelled, pairing failed, connection lost)

export class ApiError extends Error {
  readonly kind: ErrorKind;
  readonly status: number;
  readonly code: string;
  readonly retryAfterS: number | null;

  constructor(kind: ErrorKind, code: string, message: string, status = 0, retryAfterS: number | null = null) {
    super(message);
    this.name = 'ApiError';
    this.kind = kind;
    this.code = code;
    this.status = status;
    this.retryAfterS = retryAfterS;
  }
}

/** Builds an ApiError from a non-2xx response. */
export async function errorFromResponse(res: Response, source: 'device' | 'gateway' | 'ai'): Promise<ApiError> {
  let code = `HTTP${res.status}`;
  let message = `HTTP ${res.status}`;
  try {
    const body = (await res.json()) as { error?: { code?: unknown; message?: unknown } };
    if (typeof body.error?.code === 'string') code = body.error.code;
    if (typeof body.error?.message === 'string') message = body.error.message;
  } catch {
    /* not JSON: keep the status text */
  }
  const retry = Number.parseInt(res.headers.get('retry-after') ?? '', 10);
  return apiErrorFrom(res.status, code, message, Number.isFinite(retry) ? retry : null, source);
}

/**
 * Interprets an error envelope ({status, code, message}) from any transport:
 * HTTP responses here, Bluetooth responses in BLETransport.
 */
export function apiErrorFrom(
  status: number,
  code: string,
  message: string,
  retryAfterS: number | null,
  source: 'device' | 'gateway' | 'ai',
): ApiError {
  const res = { status };
  if (code === 'NotConnected') return new ApiError('notConnected', code, message, res.status);
  if (code === 'DeviceUnreachable') return new ApiError('unreachable', code, message, res.status);
  if (code === 'DeviceTimeout' || code === 'Timeout' || code === 'AiTimeout') return new ApiError('timeout', code, timeoutMessage(code, message), res.status);
  if (source === 'ai') return new ApiError('ai', code, message, res.status, retryAfterS);
  if (res.status === 401) return new ApiError('auth', code, 'The pairing code was not accepted.', 401);
  if (res.status === 429) {
    return new ApiError(
      'locked',
      code,
      `Too many wrong pairing codes. The glasses accept codes again in ${retryAfterS ?? 30} s.`,
      429,
      retryAfterS,
    );
  }
  if (code === 'NotPaired') {
    return new ApiError('notPaired', code, 'The glasses have no pairing code yet. Restart them; the code is created when their web server starts.', res.status);
  }
  return new ApiError(source === 'gateway' && res.status >= 500 ? 'unreachable' : 'device', code, describeDeviceError(code, message), res.status);
}

function timeoutMessage(code: string, message: string): string {
  if (code === 'Timeout') return 'The glasses did not finish in time. The operation may still have completed; refresh to check.';
  return message;
}

/** Friendlier text for the firmware's error codes; the device message is kept as detail. */
export function describeDeviceError(code: string, message: string): string {
  switch (code) {
    case 'Busy':
      return `The glasses are busy. ${message}`;
    case 'Fault':
      return 'The glasses are in a fault state. Press the encoder on the glasses to recover.';
    case 'StorageNotReady':
      return 'The microSD card is not available. Check that the card is inserted.';
    case 'StorageFull':
      return 'The microSD card is full.';
    case 'CaptureFailed':
      return 'The camera could not take the photo.';
    case 'SaveFailed':
      return 'The photo could not be saved to the microSD card. No new photo exists.';
    case 'MediaError':
      return 'The microSD card reported an error. The glasses entered a fault state.';
    case 'ErrorScreenActive':
      return 'The OLED shows a fault screen. Recover the glasses first.';
    case 'TextTooLong':
      return 'The text is longer than the 480 bytes the glasses accept.';
    case 'FramingError':
      return 'The glasses could not reassemble the Bluetooth request (a frame was lost, repeated or out of order). Try again; move closer if it repeats.';
    case 'Starting':
      return 'The glasses are still starting. Try again in a few seconds.';
    case 'PayloadTooLarge':
      return 'The request is larger than the glasses accept.';
    case 'Unavailable':
      return message || 'Not available right now.';
    case 'NotAllowed':
      return message || 'Not possible in the current state.';
    default:
      return message;
  }
}

/**
 * Synchronous classification of a fetch() that produced no HTTP response.
 * It cannot know whether the local server is running; describeNetworkFailure()
 * asks GET /gateway/health to tell "the server is down" from "this transfer
 * broke off". `what` names who did not answer ("The glasses", "The local server").
 */
export function networkError(err: unknown, what: string): ApiError {
  if (err instanceof ApiError) return err;
  if (err instanceof DOMException && err.name === 'TimeoutError') {
    return new ApiError('timeout', 'ClientTimeout', `${what} did not answer in time.`);
  }
  if (err instanceof DOMException && err.name === 'AbortError') {
    return new ApiError('timeout', 'Cancelled', 'The request was cancelled.');
  }
  return new ApiError('unreachable', 'NetworkError', `${what} could not be reached, or the transfer was interrupted.`);
}

export const GATEWAY_DOWN_MESSAGE = 'The website’s local server cannot be reached. Is `npm start` still running?';

/** Whether the local server answers GET /gateway/health (any HTTP answer counts). */
export async function gatewayAnswers(timeoutMs = 2500): Promise<boolean> {
  try {
    await fetch('/gateway/health', { cache: 'no-store', signal: AbortSignal.timeout(timeoutMs) });
    return true;
  } catch {
    return false;
  }
}

/**
 * Honest wording for a failed fetch: timeouts and cancels as such; otherwise
 * the local server is probed, and only when it does not answer is the user
 * told it is not running. `via` is what the request went to: 'device'
 * requests pass through the gateway to the glasses.
 */
export async function describeNetworkFailure(err: unknown, what: string, via: 'device' | 'gateway'): Promise<ApiError> {
  const quick = networkError(err, what);
  if (quick.code !== 'NetworkError') return quick;
  if (!(await gatewayAnswers())) return new ApiError('unreachable', 'GatewayUnreachable', GATEWAY_DOWN_MESSAGE);
  if (via === 'device') {
    return new ApiError(
      'unreachable',
      'TransferInterrupted',
      `${what} stopped answering mid-request (the local server is running; the glasses may have dropped off Wi-Fi or restarted). Try again.`,
    );
  }
  return new ApiError('unreachable', 'TransferInterrupted', `The request to ${what.replace(/^The /, 'the ')} was interrupted, although the local server is running. Try again.`);
}
