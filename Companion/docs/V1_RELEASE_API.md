# Companion gateway API, V1 release (firmware 1.4.0 and 1.5.0 / device protocol v2)

This is the contract between the Node gateway (`server/`) and the React website (`src/`). All JSON. Errors use `{ "error": { "code", "message", ...extra } }`.

State-changing requests need `X-VisionX-Request: 1` (CSRF header, existing rule) and same-origin.

**Access** (`localOrPaired`): a request is allowed when either
- it comes from this computer (loopback), or
- it carries `Authorization: Bearer <pairing code>` that matches the gateway's session or stored credential.

Phones in LAN mode therefore send the code. Library files are fetched with `fetch()` (headers), not `<img src>`, when the code is needed. Loopback pages may use plain URLs. Cross-site loads are refused through `Sec-Fetch-Site` checks.

`localOrPaired` also guards `POST /gateway/connect` and `POST /gateway/disconnect`: a phone cannot choose or drop the glasses without the code. `GET /gateway/overview` stays open, but to a request that is neither local nor paired it returns `answerPreview: null` in `ai.lastJob` and `jobs.running`, and `device.status: null`.

AI keys, AI settings and the key test stay **this-computer-only** (see AI below).

## Device protocol v2 (firmware 1.5.0)

The gateway accepts `GET /api/info` with `apiVersion` 1 or 2 and records `deviceId`, `cardId`, `bootId`, `displayWindowPages`, `features` and `time`.

- **v2** (`apiVersion: 2` with a valid `deviceId`): library keys `deviceId~cardId~kind~id`, `after=` discovery, Range resume, CRC-32 verification.
- **v1** (`apiVersion: 1`): reduced mode. `info.mode: "v1"` and `info.warning` (shown in the overview and library status): address-based keys, no CRC, no resume.
- **Identity check:** before every connection attempt the session re-resolves the address and reads `/api/info` (public, no code). When the pairing is bound to a deviceId (learned with the pairing, or on the first live session of an older pairing) and the glasses report another one, the code is not sent: the session state is `wrongDevice`, `/device/api/*` requests that carry a code get 409 `WrongDevice`, and library sync pauses. It keeps checking with back-off.

## Connection layers (what the website shows)

| Layer | Source | Meaning |
|---|---|---|
| website | the page itself | the page loaded |
| gateway | `GET /gateway/health` | the Node server answers (if it fails, it is "the local server is not running") |
| device | `overview.device` | a VisionX is selected and answered `/api/info` (reachable) |
| deviceAuth | `overview.deviceAuth` | the gateway's event session state (`live`, `retrying`, `authFailed`, ...) |
| aiConfig | `overview.ai.configured` | provider and model chosen, key saved |
| aiConnectivity | `overview.ai.test` | last key/model test result for the active provider and model |
| aiExecution | `overview.ai.lastJob` | last job's state and error stage |

## Gateway

- `GET /gateway/health` returns `{ ok: true, version, startedAt, uptimeMs }`. There is no auth and no device access.
- `GET /gateway/overview` returns the following. There is no auth and it contains no secrets.
  ```
  { serverTime,
    gateway: { ok: true, version, access: 'local'|'lan', https },
    device: { selected: boolean, host|null, address|null, firmware|null, reachable: boolean|null, lastCheckedAt|null, error|null,
              apiVersion|null, protocol: 'v2'|'v1'|null, warning|null, deviceId|null, cardId|null, bootId|null,
              displayWindowPages|null, features: string[], time: {valid, epochMs}|null,
              wrongDevice: { expected, found|null, at }|null, recording: boolean,
              status: StatusCache|null },          // null for unpaired phones
    deviceAuth: { state, paired, remembered, background, lastLiveAt|null, lastError|null, reconnects },
    library: { photos, videos, pending, failed, damaged, syncing, lastSyncAt|null, lastError|null, freeBytes|null, lowSpace: boolean,
               lastSuccessAt|null, mode: 'v2'|'v1'|null, warning|null, paused: Pause|null, queue: QueueCounts, transfer: Transfer|null },
    ai: { provider, providerLabel, model, configured, keyError, test: Test|null, lastJob: JobSummary|null, notices, statuses: { internet, provider, auth, job }, media, timeouts },
    jobs: { running: JobSummary|null, waiting } }
  ```
  - `deviceAuth.state` adds `wrongDevice` (other glasses at the paired address).
  - `StatusCache`: the glasses' `GET /api/status`, polled by the gateway every 10 s while the session is live (skipped while another gateway request to the glasses is in flight): `{ at, ageMs, live, apiVersion, state, firmware, fault, uptimeMs, bootId, lastPhotoId, lastVideoId, counters, recording, camera, storage, display, wifi, mdns, internet, time, diagnostics, errors }`. The sections are the firmware's own objects; `live: false` means it is the last known state.
  - `recording` comes from `VIDEO_STARTED` / `VIDEO_COMPLETE` / `VIDEO_FAILED` and the status cache. Media downloads pause while it is true.
- `POST /gateway/connect {host?}` (localOrPaired): without `host`, `VISIONX_DEVICE` or `visionx.local`. When background operation is on and the new address answers with the remembered deviceId (the same glasses under their IP or `visionx.local`), the remembered pairing follows the new address instead of being dropped.
- `POST /gateway/pair/request {host?}` makes the glasses show their pairing code on the OLED for 60 s (`POST /api/pair/show`, protocol v2; the code never travels over the network). This computer (or a paired device) may pass `host` (default `visionx.local`) to choose the glasses first; another device may only ask the glasses already selected. Results:
  - 202 `{ shown: true, shownForMs, device: {host, address}, info }`;
  - 409 `DeviceBusy` while recording; 503 `NotPaired` when the glasses have no code yet; 429 `TooSoon` with `Retry-After` and `retryAfterS` (within 15 s of the last one);
  - 501 `NotSupported` for firmware without the endpoint (API version 1); 502/504 when unreachable.

  The user then types the code as before (the website checks it with `GET /device/api/status`); with "Remember on this computer" on, `POST /gateway/background {enabled: true}` stores it.
- `POST /gateway/pairing/restore` is loopback only. Body `{}`. It returns `{ remembered: false }` or `{ remembered: true, device, code }`.
  - If other glasses answer at the remembered address, it returns `{ remembered: true, device, reachable: true, wrongDevice: true }` without the code.
  - This lets the website on this computer reuse the remembered pairing after a reload or a restart, so the code does not have to be typed again.
  - If the gateway has no device selected, it connects to the remembered one first.
  - If that device is unreachable, it answers `{ remembered: true, device, code, reachable: false }`.
- The existing routes are unchanged:
  - `POST /gateway/background {enabled}` stores the credential ("remember this pairing on this computer") and keeps the session running with no browser open. The code goes to the macOS Keychain (service `VisionX Companion AI`, account `visionx-pairing`; `pairing.json` keeps the address and deviceId), or to `credential.json` (0600) where there is no Keychain or with `VISIONX_CREDENTIAL_STORE=file`. A 1.0 `credential.json` is moved into the Keychain after a successful read-back.
  - The website calls it automatically after a successful pairing, unless the user turned "Remember on this computer" off in Connection & AI Settings → Pairing (`localStorage visionx.rememberPairing = "0"`).
  - The `GET /gateway/state` response adds `remembered: boolean`.

## Media library (`/library`, localOrPaired)

The microSD card stays the authoritative copy. The library is a second copy on the Mac, in `VISIONX_LIBRARY_DIR` (default `<state folder>/Media`). It holds `photos/`, `videos/` and `library.json`. Nothing here ever deletes from the card.

The Item object:
```
{ key: string,                // v2: "vx-a1b2c3d4e5f6~0123456789abcdef~photo~41"; v1: "<deviceSlug>~photo~IMG_000041.jpg~<size>"
                              // (opaque; use encodeURIComponent). A migrated item's old key still resolves.
  kind: 'photo' | 'video',
  device: string,             // device host label when first seen
  deviceId: number,           // the file's sequence number on the card (IMG_nnnnnn)
  glassesId: string | null,   // v2: the glasses' deviceId; null for v1 entries
  cardId: string | null,      // v2: the microSD card's id
  name: string,               // IMG_000041.jpg / VID_000003.avi
  sizeBytes: number,
  status: 'pending' | 'downloading' | 'verifying' | 'synced' | 'failed' | 'removed',
  firstSeenAt: number,        // ms epoch when the gateway first saw it on the card
  capturedAt: number | null,  // v2: capture time from the glasses (null when their clock was not set)
  timeValid: boolean | null,
  crc32: string | null,       // v2: CRC-32 of [crcOffset, end), as listed by the glasses
  crcOffset: number | null,
  syncedAt: number | null,
  sha256: string | null,
  attempts: number,
  nextRetryAt: number | null, // when a failed download is tried again
  partBytes: number,          // bytes of an interrupted download kept for resuming
  legacyKey: string | null,   // the 1.0 key of a migrated entry
  integrity: 'ok' | 'damaged' | null,  // after the copy; null = not copied yet, or copied by 1.0
  damagedReason: string | null,  // NotJpeg, NoJpegEoi, NotAvi, Truncated, NotMjpeg, NoFrameData, NoValidFrames, TooFewValidFrames
  damagedDetail: string | null,  // the same in words
  error: string | null,       // last sync error (human text)
  video: { durationMs, frames, width, height } | null }
```

| Route | Result |
|---|---|
| `GET /library/status` | `{ root, photos, videos, pending, failed, removed, syncing, active: Item\|null, waiting, lastSyncAt, lastSuccessAt, lastError, freeBytes, minFreeBytes, lowSpace, mode, warning, paused, queue, queueItems, transfer }` (below) |
| `GET /library/items?kind=&status=&integrity=&q=&order=&before=&limit=` | `{ items: Item[], nextCursor: string\|null }`, newest first (`order=oldest`: oldest first). `integrity` is `ok` or `damaged`; `q` matches the name; `before` is the previous `nextCursor` (same filters and order); `limit` 1-200, default 60 |
| `GET /library/items/:key` | `Item` |
| `GET /library/items/:key/file[?download=1]` | the bytes (`image/jpeg` or `video/x-msvideo`), with Range support. 404 `NotSynced` while the item is not synced |
| `GET /library/items/:key/frames?count=8` | `{ durationMs, totalFrames, skippedFrames, width, height, frames: [{ index, timeMs, dataUrl }] }` for a video (server-side AVI parsing, in time order, damaged frames skipped), or 422 `CorruptVideo` with the exact reason |
| `GET /library/items/:key/poster` | the video's first valid frame (`image/jpeg`), made once and cached in `posters/` of the library folder; 404 `NotSynced` / 422 `CorruptVideo` |
| `GET /library/items/:key/thumb` | a small JPEG for grids: a video's poster, or a photo scaled to at most 256 px with macOS's `sips` (cached in `thumbs/`; a photo already that small is copied). Never the full photo: 501 `NoThumbnail` where `sips` is missing, 422 `NoThumbnail` when the photo cannot be read, 404 `NotSynced`. Deleting the Mac copy removes the thumbnail |
| `DELETE /library/items/:key` | removes the **Mac copy** only; the status becomes `removed` (a tombstone, so it is not downloaded again). Returns the Item |
| `POST /library/items/:key/retry` | queues a download again (also for `removed`). Returns the Item |
| `POST /library/sync` | lists the card now and queues what is missing. Returns the status |

Library status fields added in v2:
- `lastSyncAt`: the last card listing; `lastSuccessAt`: the last file copied and verified.
- `damaged`: synced exact copies of files the card itself holds damaged (`GET /library/items?integrity=damaged` lists them).
- `mode`: `v2`, `v1` (reduced, with `warning`) or null (no glasses).
- `paused`: `null` (running), `recording`, `lowSpace`, `wrongDevice` or `notConnected`.
- `queue`: `{ pending, downloading, verifying, failed, total }`.
- `queueItems`: the first 10 entries `{ key, kind, name, state, attempts, nextRetryAt|null, partBytes, sizeBytes, error }` (the current transfer first, then those a job waits for).
- `transfer`: `{ key, name, kind, state, bytes, totalBytes, resumedFrom, startedAt } | null`.

The gateway syncs automatically:
- on `CAPTURE_COMPLETE` and `VIDEO_COMPLETE`;
- after every (re)connect of the event session, and every 60 s while live: v2 lists `?after=<highest id seen>` (oldest first) per kind; a full newest-first listing runs at the first connect after a start, every 10 minutes, and when the status cache reports another `cardId`;
- v1: the newest-first listing of 1.0.

Transfers (one at a time; paused while the glasses record):
1. Streamed to `.<hash>.part` next to the final file. Content-Length is not used.
2. v2 resume: after an interruption the `.part` is kept and the next attempt sends `Range: bytes=<part length>-`. Only a `206` whose `Content-Range` starts at the part length and has the listed total is appended; a `200` restarts from 0 with that response; anything else (416, another range) restarts from 0.
3. Verify: the size must equal `sizeBytes`; then CRC-32 over `[crcOffset, end)` must equal `crc32` (v2, when listed); then JPEG SOI/EOI or the AVI structure. A CRC mismatch discards the `.part` and retries with back-off.
   - Structure error with a matching CRC: the bytes equal the card's original, so the card file itself is damaged. The copy is committed (`synced`) with `integrity: 'damaged'`, `damagedReason` and `damagedDetail`.
   - Structure error without a CRC (v1, or none listed): a transfer error cannot be told apart, so the `.part` is discarded and the download retried from 0, at most 3 attempts, then `failed` with the reason.
4. Commit: fsync, a hard link to a free name (never replaces a file, so a verified original is never overwritten), the index written atomically (temp file, fsync, rename), and only then `synced`.
5. Retry back-off 5 s, 30 s, 2 min, 10 min, 30 min; failed after 5 attempts until the next reconnect or `retry`.
6. If the Mac's free space falls below the limit, sync stops with an error.

The queue (status, attempts, `nextRetryAt`, the `.part` and its length) is part of `library.json` (version 2) and survives restarts; a download interrupted by a restart resumes. `library.json` from 1.0 is copied to `library.json.bak` before it is rewritten.

Migration from 1.0: the first v2 listing of a file adopts the 1.0 entry with the same kind, name and size (preferring the same address, then a synced entry): the key becomes the v2 key, `legacyKey` keeps the old one (which still resolves), and the stored file path is unchanged. Nothing is moved, downloaded again or deleted.

AVI files: the parser walks the RIFF chunks to find `LIST movi` and `idx1`, uses the index when every entry matches a chunk (else walks the `00dc` chunks), requires each frame to start with a JPEG SOI and end with an EOI (invalid frames are skipped and counted; a file with fewer than half valid is rejected), rejects a finalized file that is cut short and files over 64 MB. Reads run one at a time across the gateway (`/frames`, posters, sync verification).

## AI (`/ai`): Google Gemini only

Every `/ai` route is **localOrPaired**. These routes are **this-computer-only** (`403 LocalOnly` from any other device, even with the code): `POST /ai/settings`, `POST|DELETE /ai/keys/gemini`, `POST /ai/test`. The API key is kept in the macOS Keychain (service `VisionX Companion AI`, account `gemini`) or in `ai-credentials.json` (0600). It is never returned, logged, put in a job record or sent over the WebSocket. It goes to Google in the `x-goog-api-key` header only. Setup: [GEMINI_SETUP.md](GEMINI_SETUP.md).

OpenAI and Anthropic were removed in 1.1. A saved 1.0 setting that named one of them becomes Gemini with a `notices` entry (shown until `DELETE /ai/notices`). Their Keychain entries (accounts `openai`, `anthropic`) are left in place, unused. `ANTHROPIC_API_KEY` in `.env` is ignored, with a notice.

### Settings and statuses

`ai-settings.json` (version 2): `{ provider: 'gemini', model, media: { photos, video, frames }, timeouts: { analysisS, mediaWaitS }, notices, statuses }`.

| Route | Result |
|---|---|
| `GET /ai/status` | `{ provider: 'gemini', providerLabel, model, configured, providers: [one Gemini entry: models, keySource, test], storage, media, timeouts, limits, statuses, catalogChecked, notices }` |
| `POST /ai/settings {model?, media?, timeouts?}` | the status. Models come from the catalog (`server/ai/catalog.js`); `media.photos` 0-6, `media.frames` 1-12, at least one photo or the video; `timeouts.analysisS` 30-180 (default 90), `timeouts.mediaWaitS` 10-300 (default 90). `provider` other than `gemini` → 400 |
| `POST /ai/keys/gemini {apiKey}` / `DELETE /ai/keys/gemini` | the status (the key itself is never in it). Saving starts the auth check |
| `POST /ai/test {model?}` | `{ ok: true, provider, model }`, or the mapped error. It sends `GET models/{model}`, a lookup that generates and bills nothing |
| `POST /ai/statuses/refresh` | runs the internet and auth checks now; returns `statuses` |
| `DELETE /ai/notices` | the status, with `notices: []` |

`statuses` keeps four layers apart. A gateway or glasses problem never shows as a Gemini failure:
- `internet: { state: unknown|ok|down, at, httpStatus, error }`: a keyless `HEAD https://generativelanguage.googleapis.com/` every 60 s and on demand; any HTTP answer (even 404) means reachable.
- `provider: { state: unknown|ok|unavailable|unreachable, at, httpStatus, error }`: from the last real Gemini answer. 5xx → `unavailable`, no answer → `unreachable`, any other HTTP status → `ok`.
- `auth: { state: unknown|noKey|checking|ok|failed|error, at, model, code, message }`: `GET models/{model}` at startup, on demand, after a key or model change and after any auth error in a job. `failed` = key rejected, no permission or the model is not available to the key; `error` = the check could not be made.
- `job`: in `GET /gateway/overview` only: the running job (a `JobSummary`) or null.

The overview's `ai` block: `{ provider, providerLabel, model, configured, keyError, test, lastJob, notices, statuses: { internet, provider, auth, job }, media, timeouts }`.

### Gemini requests

- `POST /v1beta/models/{model}:generateContent` with `systemInstruction`, one user turn (for each image a text label, then `inlineData {mimeType, data}`, then the prompt) and `generationConfig { maxOutputTokens: 8192, thinkingConfig: { thinkingLevel: 'LOW' } }`.
- The whole request is at most 18 MB, checked before sending (`AiTooLarge`). At most 18 images (6 photos + 12 frames).
- The analysis timeout and Cancel abort the HTTP request (AbortSignal).
- At most one retry: only after 503 or 504 (1 s), or 429 rate limiting with `Retry-After` (or `RetryInfo`) of 10 s or less, and only if it fits before the deadline. Auth, permission, quota and invalid requests are never retried.
- Outcomes are kept apart: `finishReason: MAX_TOKENS` with text → the answer with `cutOff: true` and a job note; without text → `AiCutOff`; `SAFETY`, `IMAGE_SAFETY`, `RECITATION`, `PROHIBITED_CONTENT`, `IMAGE_PROHIBITED_CONTENT`, `SPII`, `BLOCKLIST` or a `promptFeedback.blockReason` → `AiBlocked` (with the `category`); no text after `OTHER`, `LANGUAGE` or `IMAGE_OTHER` → `AiBlocked` too; otherwise no text → `AiEmpty`. Thought parts are never part of the answer.

| HTTP | API status / detail | Code | OLED text |
|---|---|---|---|
| 400 | `INVALID_ARGUMENT`, `FAILED_PRECONDITION` | `AiBadRequest` | AI error: request failed |
| 400, 401 | `ErrorInfo.reason: API_KEY_INVALID`, `UNAUTHENTICATED` | `AiAuthFailed` | AI error: key rejected |
| 403 | `PERMISSION_DENIED` | `AiPermissionDenied` | AI error: access denied |
| 404 | `NOT_FOUND` | `AiModelNotFound` | AI error: model not available |
| 429 | `QuotaFailure` violation with a per-day quota, or `quota_exceeded` / `QUOTA_EXCEEDED`; 402 | `AiQuotaExceeded` | AI error: quota used up |
| 429 | any other `RESOURCE_EXHAUSTED` | `AiRateLimited` (`Retry-After` header passed on) | AI error: rate limited, try later |
| 500 | `INTERNAL` | `AiServerError` | AI error: service unavailable |
| 502, 503 | `UNAVAILABLE` | `AiUnavailable` | AI error: service unavailable |
| 504 | `DEADLINE_EXCEEDED` | `AiProviderTimeout` | AI error: no answer in time |
| none | network error | `AiUnreachable` | AI error: no internet on computer |
| none | our deadline | `AiTimeout` | AI error: no answer in time |

No message from Google is quoted to the user (it can contain the key).

### Summary

The instructions ask for a first line `SUMMARY: <one sentence, at most 120 characters>`, a blank line, then the full answer. `summarySource` is `model` when that line is valid; otherwise the summary is `derived` from the answer's first sentence, cut at a word boundary to 120 characters. Characters are counted as code points, not bytes. The job keeps the full answer, untruncated and without the SUMMARY line.

## Prompt Studio (`/ai/prompts`)

The Prompt object:
```
{ id: string, name: string, text: string,   // text: 1-4000 characters (the one prompt limit)
  photos: number|null,   // 0-6 latest photos; null = the global default
  video: boolean|null,   // the latest video; null = the global default
  frames: number|null,   // 1-12 sampled video frames; null = the global default
  builtIn: boolean, createdAt, updatedAt }
```

| Route | Result |
|---|---|
| `GET /ai/prompts` | `{ prompts, activeId, defaultId, deletedBuiltIns, restorable: [{ id, name }] }` (`restorable`: the deleted built-ins by name; `POST /ai/prompts/:id/reset` brings one back) |
| `POST /ai/prompts {name, text, photos?, video?, frames?}` | 201, the new Prompt |
| `PUT /ai/prompts/:id {...}` | the Prompt |
| `DELETE /ai/prompts/:id` | the list. Deleting the active prompt makes the default active. The default and the last prompt cannot be deleted (409). A deleted built-in is remembered in `deletedBuiltIns` (a tombstone) and does not come back at the next start |
| `POST /ai/prompts/:id/duplicate` | 201, the copy |
| `POST /ai/prompts/:id/reset` | built-in only: the seed text and media; brings back a deleted built-in |
| `POST /ai/prompts/active {id}` / `POST /ai/prompts/default {id}` | the list. The **active** prompt is used by the encoder long press |
| `GET /ai/prompts/:id/preview` | `{ system, user, mediaRule, selectionSource, media, problems }`: what would be sent now. It peeks at the manual selection without using it up |

Built-ins: General Scene Description, Object Identification, Product Analysis, Accessibility Assistant and Custom Prompt use the global default. Read Text in the Image is photos only (`video: false`). Video Scene Summary is the video only (`photos: 0, video: true`). A 1.0 `prompts.json` is migrated: unchanged built-ins get these media settings; edited and user prompts keep their explicit values (`maxFrames` → `frames`). The 1.0 `settings.json` prompt is kept as the Custom Prompt. `POST /gateway/background/settings` no longer takes `prompt` (400).

## Media selection (`/ai/selection`)

Which media a job sends, first match wins:
1. **manual**: `selection.json`, set by the website, up to 16 library keys. It is used by the next job (glasses or website), then cleared.
2. **request**: `mediaKeys` of `POST /ai/jobs`.
3. **profile**: the prompt's non-null overrides over the global default.
4. **default**: `media` of `ai-settings.json`, `{ photos: 3, video: true, frames: 8 }`.

Only synced items are used, and items marked damaged are skipped, with a note in the job. Wanted items that are still downloading get priority. The glasses' `photoId`/`videoId` and explicit keys are waited for, up to `mediaWaitS`; Cancel stops the wait. If the newest photo the glasses named is damaged, the job fails with `MediaDamaged`. A video gives at most `frames` valid frames, spread evenly in time order. They are labelled "Video NAME (S s, no audio): N still frames sampled in time order. Frame k of N, at t s", and the instructions say there is no sound. Files are read asynchronously; frame sampling uses the library's AVI limiter.

| Route | Result |
|---|---|
| `GET /ai/selection` | `{ keys, setAt, max: 16 }` |
| `PUT /ai/selection {keys}` | the same; 400 for more than 16 or bad keys, 404 for keys not in the library |
| `DELETE /ai/selection` | `{ keys: [], ... }` |

## Jobs (`/ai/jobs`)

States (persisted in `jobs.json`, version 2; the newest 200 are kept):
`queued` → `waitingMedia` → `running` → `delivering` → `done`, or `failed`, `cancelled`, `deliveryFailed`. A job without OLED delivery skips `delivering`. A job that was active when the gateway stopped becomes `failed` (`Interrupted`); one that was `delivering` with an answer becomes `deliveryFailed`. 1.0 records are converted (for example `ANALYZING` → `running`, `COMPLETED` → `done`).

The Job object:
```
{ id, trigger: 'glasses' | 'website' | 'rerun' | 'upload' (1.0 records), rerunOf, requestId, dedupeKey,
  state, history: [{ state, at }], errorStage: preflight|media|ai|delivery|null, errorCode, errorMessage,
  provider: 'gemini', providerLabel, model, modelUsed,
  promptId, promptName, promptText,                     // the snapshot
  mediaRule: { photos, video, frames }, selectionSource: manual|request|profile|default|rerun,
  requestedKeys, media: [{ key, kind, name, sizeBytes, frames?: [{ index, timeMs }], totalFrames? }], skipped: [{ key, name, reason }],
  createdAt, startedAt, mediaReadyAt, aiStartedAt, aiFinishedAt, finishedAt, durationMs, aiMs,
  answer, summary, summarySource: model|derived|null, cutOff, finishReason, attempts, requestBytes,
  delivery: { requested, state: none|pending|delivered|failed, answerId, totalPages, summaryPages, windowPages, attempts, deliveredAt, error },
  notes: string[] }
```
`JobSummary` (lists, the overview) omits `answer` and `promptText` and adds `answerPreview` (160 characters). To a caller that is neither local nor paired, the overview shows `answerPreview` and `summary` as null.

| Route | Result |
|---|---|
| `GET /ai/jobs?before=&limit=&promptId=&state=&trigger=&from=&to=` | `{ jobs: JobSummary[], nextCursor }`, newest first. `state` and `trigger` (`glasses`, `website`, `rerun`, `upload`) take comma-separated lists (unknown values are ignored); `from`/`to` bound `createdAt` (ms, inclusive). `before` pages within the same filters |
| `GET /ai/jobs/:id` | `Job` |
| `POST /ai/jobs {mediaKeys?, promptId?, promptText?, model?, deliverToGlasses?}` | 202 `JobSummary` |
| `POST /ai/jobs/:id/cancel` | `Job`. Aborts the media wait or the Gemini request |
| `POST /ai/jobs/:id/rerun {model?, deliverToGlasses?}` | 202 new `JobSummary`: the same media and prompt snapshot |
| `POST /ai/jobs/:id/resend` | `Job`: shows a finished answer on the glasses again (`deliveryFailed` → `done`). 409 while running, without an answer or with the glasses not connected |

`/ai/analyze` (upload and analyze) was removed in 1.1.

**Glasses requests.** An encoder long press sends `ANALYZE_MEDIA {photoId, videoId, requestId}`. Its dedupe key is `deviceId:bootId:requestId`, and a repeat is ignored. While a glasses job is queued or running, a new request gets the OLED note "Already analysing", carrying the new `requestId`. Every display the gateway sends for a job carries the job's `requestId`. With firmware 1.5 the matching id clears the glasses' "Already analysing" guard, so even a failure sends a short note, for example "AI error: key rejected" or "AI request cancelled". At most 5 jobs wait.

**OLED delivery.** The page stream is "Summary" plus the summary pages, then "Full answer" on a new page plus the answer pages; an empty answer is "No answer received". It is folded to the OLED font, wrapped to 21 columns and 3 lines per page, and sent in windows of `displayWindowPages` pages (v2 `/api/info`) or 6, at most 7 (the 480-byte text limit). `DISPLAY_PAGE_REQUEST {answerId, page, direction}` gets the window from that page forward (or ending at it, going back), across the whole stream, and the stream is rebuilt from `jobs.json` after a restart. A failed delivery (after 3 tries on `409 Busy`) makes the job `deliveryFailed`, and the full answer is kept for `resend`.
