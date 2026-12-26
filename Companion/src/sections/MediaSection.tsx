import { useCallback, useEffect, useRef, useState } from 'react';
import {
  clearSelection,
  createJob,
  deleteLocalCopy,
  fetchLibraryFile,
  getLibraryItem,
  getLibraryStatus,
  getSelection,
  getVideoFrames,
  libraryThumbUrl,
  listLibrary,
  retryItem,
  setSelection,
  syncLibrary,
  type LibraryItem,
  type LibraryQuery,
  type LibraryStatus,
  type LibraryStatusName,
  type Selection,
  type VideoFrame,
} from '../api/companion';
import { ApiError } from '../api/errors';
import { formatTime } from '../components/JobView';
import { Dialog, Field, Fields, Notice, Panel, type Tone } from '../components/ui';
import { downloadBlob } from '../lib/download';
import { ago, formatBytes, formatSeconds } from '../lib/format';
import { usePoll } from '../lib/usePoll';
import { useAnalysis } from '../state/analysis';
import { useConnection, useDeviceEvents } from '../state/connection';
import { useNavigate, useSectionActive } from '../state/navigation';

const PAGE = 48;
const STATUS_POLL_MS = 5_000;

const STATUS_LABEL: Record<LibraryStatusName, string> = {
  pending: 'Waiting to download',
  downloading: 'Downloading',
  verifying: 'Checking the copy',
  synced: 'On this Mac',
  failed: 'Download failed',
  removed: 'Mac copy deleted',
};
const STATUS_TONE: Record<LibraryStatusName, Tone> = { pending: 'info', downloading: 'info', verifying: 'info', synced: 'ok', failed: 'bad', removed: 'muted' };

/** Why the card's own file is damaged (server/library/library.js and the AVI reader's codes). */
const DAMAGE_LABEL: Record<string, string> = {
  NotJpeg: 'not a JPEG',
  NoJpegEoi: 'JPEG cut short',
  Truncated: 'video cut short',
  NotAvi: 'not an AVI video',
  NotMjpeg: 'not an MJPEG video',
  NoFrameData: 'no video frames',
  NoValidFrames: 'no readable frames',
  TooFewValidFrames: 'too few readable frames',
};
export const damageLabel = (reason: string | null | undefined) => (reason ? (DAMAGE_LABEL[reason] ?? reason) : 'damaged');

export function SyncBadge({ status }: { status: LibraryStatusName }) {
  return <span className={`badge badge-${STATUS_TONE[status]}`}>{STATUS_LABEL[status] ?? status}</span>;
}

/** On this computer the gateway lets image requests in without the code; elsewhere (phones) they need the Authorization header. */
const LOOPBACK_PAGE = typeof location !== 'undefined' && ['localhost', '127.0.0.1', '[::1]', '::1'].includes(location.hostname);

/**
 * Media Library: the Mac's copy of the photos and videos on the glasses'
 * microSD card, kept in sync by the gateway. The card stays the original;
 * nothing here deletes from it.
 */
export function MediaSection() {
  const active = useSectionActive();
  const conn = useConnection();
  const { ai, focusMediaKey, setFocusMediaKey, setFocusJobId } = useAnalysis();
  const navigate = useNavigate();
  const [status, setStatus] = useState<LibraryStatus | null>(null);
  const [statusError, setStatusError] = useState<string | null>(null);
  const [kind, setKind] = useState<'' | 'photo' | 'video'>('');
  const [state, setState] = useState<'' | LibraryStatusName>('');
  const [damagedOnly, setDamagedOnly] = useState(false);
  const [order, setOrder] = useState<'newest' | 'oldest'>('newest');
  const [search, setSearch] = useState('');
  const [q, setQ] = useState('');
  const [items, setItems] = useState<LibraryItem[]>([]);
  const [cursor, setCursor] = useState<string | null>(null);
  const [loading, setLoading] = useState(false);
  const [listError, setListError] = useState<string | null>(null);
  const [open, setOpen] = useState<LibraryItem | null>(null);
  const [syncing, setSyncing] = useState(false);
  const [picked, setPicked] = useState<string[]>([]);
  const generation = useRef(0);
  const sentinel = useRef<HTMLDivElement>(null);

  // The search box applies after a short pause in typing.
  useEffect(() => {
    const t = setTimeout(() => setQ(search), 300);
    return () => clearTimeout(t);
  }, [search]);

  const query = useCallback(
    (before: string | null = null): LibraryQuery => ({
      kind: kind || undefined,
      status: state || undefined,
      integrity: damagedOnly ? 'damaged' : undefined,
      q,
      order,
      before,
      limit: PAGE,
    }),
    [kind, state, damagedOnly, q, order],
  );

  const loadFirst = useCallback(async () => {
    const gen = ++generation.current;
    setLoading(true);
    try {
      const r = await listLibrary(query());
      if (gen !== generation.current) return;
      setItems(r.items);
      setCursor(r.nextCursor);
      setListError(null);
    } catch (err) {
      if (gen !== generation.current) return;
      setListError(err instanceof ApiError ? err.message : 'The library could not be read.');
    } finally {
      if (gen === generation.current) setLoading(false);
    }
  }, [query]);

  // Read while shown only: opening the section (again) shows the current first page.
  useEffect(() => {
    if (active) void loadFirst();
  }, [loadFirst, conn.syncGeneration, active]);

  const loadMore = useCallback(async () => {
    if (!cursor || loading) return;
    const gen = generation.current;
    setLoading(true);
    try {
      const r = await listLibrary(query(cursor));
      if (gen !== generation.current) return;
      setItems((list) => [...list, ...r.items.filter((i) => !list.some((x) => x.key === i.key))]);
      setCursor(r.nextCursor);
    } catch (err) {
      if (gen === generation.current) setListError(err instanceof ApiError ? err.message : 'More items could not be read.');
    } finally {
      if (gen === generation.current) setLoading(false);
    }
  }, [cursor, loading, query]);

  // The next page loads when the end of the grid scrolls into view.
  useEffect(() => {
    const el = sentinel.current;
    if (!el || !cursor || !active || typeof IntersectionObserver === 'undefined') return;
    const io = new IntersectionObserver((entries) => {
      if (entries.some((e) => e.isIntersecting)) void loadMore();
    });
    io.observe(el);
    return () => io.disconnect();
  }, [cursor, loadMore, active]);

  const refreshStatus = useCallback(async () => {
    try {
      setStatus(await getLibraryStatus());
      setStatusError(null);
    } catch (err) {
      setStatusError(err instanceof ApiError ? err.message : 'The library status is unknown.');
    }
  }, []);
  usePoll(refreshStatus, STATUS_POLL_MS, active);

  // New files or finished downloads: the first page refreshes.
  const counts = status ? `${status.photos}/${status.videos}/${status.pending}/${status.failed}/${status.transfer?.key ?? ''}` : '';
  const lastCounts = useRef(counts);
  useEffect(() => {
    if (counts && lastCounts.current && counts !== lastCounts.current && active) void loadFirst();
    lastCounts.current = counts;
  }, [counts, active, loadFirst]);

  useDeviceEvents((event) => {
    if (active && (event.event === 'CAPTURE_COMPLETE' || event.event === 'VIDEO_COMPLETE')) void refreshStatus();
  });

  // A media link in AI History opens that item.
  useEffect(() => {
    if (!focusMediaKey) return;
    let stopped = false;
    void getLibraryItem(focusMediaKey)
      .then((item) => {
        if (!stopped) setOpen(item);
      })
      .catch(() => {})
      .finally(() => setFocusMediaKey(null));
    return () => {
      stopped = true;
    };
  }, [focusMediaKey, setFocusMediaKey]);

  const replace = (item: LibraryItem) => {
    setItems((list) => list.map((x) => (x.key === item.key ? item : x)));
    setOpen((o) => (o && o.key === item.key ? item : o));
    if (item.status !== 'synced') setPicked((p) => p.filter((k) => k !== item.key));
    void refreshStatus();
  };

  const syncNow = async () => {
    setSyncing(true);
    try {
      setStatus(await syncLibrary());
      setStatusError(null);
      void loadFirst();
    } catch (err) {
      setStatusError(err instanceof ApiError ? err.message : 'Sync could not be started.');
    } finally {
      setSyncing(false);
    }
  };

  const toggle = (key: string) => setPicked((p) => (p.includes(key) ? p.filter((k) => k !== key) : [...p, key]));
  const filtered = Boolean(q || kind || state || damagedOnly);

  return (
    <div className="section-stack">
      <Panel
        title="Media Library"
        id="library"
        actions={
          <button type="button" className="btn" onClick={() => void syncNow()} disabled={syncing}>
            {syncing ? 'Checking the card…' : 'Sync now'}
          </button>
        }
      >
        <p className="hint">
          A copy on this Mac of every photo and video on the glasses’ microSD card, downloaded while the glasses are connected. The card stays the
          original: nothing here deletes from it.
        </p>
        {statusError ? <Notice tone="bad">{statusError}</Notice> : null}
        {status ? <LibraryStatusLine status={status} /> : null}

        <form className="row wrap filters" role="search" aria-label="Filter the library" onSubmit={(e) => e.preventDefault()}>
          <label className="inline-label">
            Search
            <input className="input" type="search" value={search} placeholder="File name" onChange={(e) => setSearch(e.target.value)} />
          </label>
          <label className="inline-label">
            Kind
            <select className="input" value={kind} onChange={(e) => setKind(e.target.value as typeof kind)}>
              <option value="">Photos and videos</option>
              <option value="photo">Photos</option>
              <option value="video">Videos</option>
            </select>
          </label>
          <label className="inline-label">
            Status
            <select className="input" value={state} onChange={(e) => setState(e.target.value as typeof state)}>
              <option value="">Any</option>
              {(Object.keys(STATUS_LABEL) as LibraryStatusName[]).map((s) => (
                <option key={s} value={s}>
                  {STATUS_LABEL[s]}
                </option>
              ))}
            </select>
          </label>
          <label className="inline-label">
            Sort
            <select className="input" value={order} onChange={(e) => setOrder(e.target.value as typeof order)}>
              <option value="newest">Newest first</option>
              <option value="oldest">Oldest first</option>
            </select>
          </label>
          <label className="check">
            <input type="checkbox" checked={damagedOnly} onChange={(e) => setDamagedOnly(e.target.checked)} />
            Damaged only
          </label>
        </form>

        <SelectionBar
          picked={picked}
          onClear={() => setPicked([])}
          aiConfigured={!!ai?.configured}
          onStarted={(jobId) => {
            setPicked([]);
            setFocusJobId(jobId);
            navigate('history');
          }}
        />

        {listError ? <Notice tone="bad">{listError}</Notice> : null}
        {!loading && !listError && items.length === 0 ? (
          <p className="hint">{filtered ? 'Nothing matches these filters.' : 'The library is empty. Connect the glasses over Wi-Fi and take a photo, or press Sync now.'}</p>
        ) : null}

        <ul className="gallery library-grid" aria-label={`Library items, ${order} first`}>
          {items.map((item) => {
            const on = picked.includes(item.key);
            return (
              <li key={item.key} className={on ? 'tile tile-on' : 'tile'}>
                <button type="button" className={`thumb${on ? ' thumb-on' : ''}`} onClick={() => setOpen(item)} aria-label={`Open ${item.name}`}>
                  <span className="thumb-image library-thumb" aria-hidden="true">
                    <Thumb item={item} />
                  </span>
                  <span className="thumb-meta">
                    <SyncBadge status={item.status} />
                    <span>{item.video ? formatSeconds(item.video.durationMs) : formatBytes(item.sizeBytes)}</span>
                  </span>
                  {item.integrity === 'damaged' ? (
                    <span className="badge badge-warn" title={item.damagedDetail ?? undefined}>
                      Damaged: {damageLabel(item.damagedReason)}
                    </span>
                  ) : null}
                  <span className="thumb-name mono">{item.name}</span>
                </button>
                {item.status === 'synced' ? (
                  <label className="tile-pick">
                    <input type="checkbox" checked={on} onChange={() => toggle(item.key)} aria-label={`Select ${item.name}`} />
                    <span aria-hidden="true">Select</span>
                  </label>
                ) : null}
              </li>
            );
          })}
        </ul>
        <div ref={sentinel} aria-hidden="true" />
        {cursor ? (
          <button type="button" className="btn" disabled={loading} onClick={() => void loadMore()}>
            {loading ? 'Loading…' : 'Load more'}
          </button>
        ) : loading ? (
          <p className="hint">Loading…</p>
        ) : null}

        <ItemViewer item={open} picked={open ? picked.includes(open.key) : false} onPick={toggle} onClose={() => setOpen(null)} onChanged={replace} />
      </Panel>
    </div>
  );
}

/**
 * Multi-select → the one-use manual selection (PUT /ai/selection). "Analyze
 * now" then starts a website job, which takes the selection; "Use for the
 * next request" leaves it for the next long press on the glasses.
 */
function SelectionBar({ picked, onClear, onStarted, aiConfigured }: { picked: string[]; onClear: () => void; onStarted: (jobId: string) => void; aiConfigured: boolean }) {
  const active = useSectionActive();
  const conn = useConnection();
  const [saved, setSaved] = useState<Selection | null>(null);
  const [deliver, setDeliver] = useState(true);
  const [busy, setBusy] = useState<'analyze' | 'set' | 'clear' | null>(null);
  const [message, setMessage] = useState<{ tone: Tone; text: string } | null>(null);
  const onWifi = conn.phase === 'connected' && conn.transport === 'wifi';

  const load = useCallback(async () => {
    try {
      setSaved(await getSelection());
    } catch {
      setSaved(null);
    }
  }, []);
  usePoll(load, 10_000, active);

  const run = async (what: NonNullable<typeof busy>, work: () => Promise<void>) => {
    setBusy(what);
    setMessage(null);
    try {
      await work();
    } catch (err) {
      setMessage({ tone: 'bad', text: err instanceof ApiError ? err.message : 'That did not work.' });
      void load();
    } finally {
      setBusy(null);
    }
  };

  const max = saved?.max ?? 16;
  const tooMany = picked.length > max;
  return (
    <div className="selection-bar stack" role="region" aria-label="Selection">
      {picked.length ? (
        <div className="row wrap">
          <strong>{picked.length} selected</strong>
          <label className="check">
            <input type="checkbox" checked={deliver && onWifi} disabled={!onWifi} onChange={(e) => setDeliver(e.target.checked)} />
            Show the answer on the glasses
          </label>
          <button
            type="button"
            className="btn btn-primary"
            disabled={busy !== null || tooMany || !aiConfigured}
            title={aiConfigured ? undefined : 'No Google Gemini API key (Connection & AI Settings)'}
            onClick={() =>
              void run('analyze', async () => {
                await setSelection(picked);
                const job = await createJob({ deliverToGlasses: deliver && onWifi });
                await load();
                onStarted(job.id);
              })
            }
          >
            {busy === 'analyze' ? 'Starting…' : 'Analyze now'}
          </button>
          <button
            type="button"
            className="btn"
            disabled={busy !== null || tooMany}
            onClick={() =>
              void run('set', async () => {
                setSaved(await setSelection(picked));
                onClear();
                setMessage({ tone: 'ok', text: 'The next AI request (a long press on the glasses, or a run here) uses exactly these items, once.' });
              })
            }
          >
            Use for the next request
          </button>
          <button type="button" className="btn btn-ghost" onClick={onClear} disabled={busy !== null}>
            Clear
          </button>
        </div>
      ) : (
        <p className="hint">Select photos or videos to analyze exactly those (up to {max}) instead of the prompt’s latest media.</p>
      )}
      {!aiConfigured && picked.length ? <p className="hint">Analyze now needs a Google Gemini API key (Connection &amp; AI Settings).</p> : null}
      {tooMany ? <Notice tone="warn">At most {max} items can be selected for one request.</Notice> : null}
      {saved && saved.keys.length ? (
        <div className="row wrap">
          <span className="sub">
            {saved.keys.length} item{saved.keys.length === 1 ? '' : 's'} set for the next AI request{saved.setAt ? `, ${ago(Date.now(), saved.setAt)}` : ''} (used once).
          </span>
          <button type="button" className="btn btn-small btn-ghost" disabled={busy !== null} onClick={() => void run('clear', async () => setSaved(await clearSelection()))}>
            Clear it
          </button>
        </div>
      ) : null}
      {message ? <Notice tone={message.tone}>{message.text}</Notice> : null}
    </div>
  );
}

function LibraryStatusLine({ status }: { status: LibraryStatus }) {
  return (
    <div className="stack">
      <p className="sub" aria-live="polite">
        {status.photos} photos · {status.videos} videos on this Mac
        {status.pending ? ` · ${status.pending} waiting` : ''}
        {status.failed ? ` · ${status.failed} failed` : ''}
        {status.damaged ? ` · ${status.damaged} damaged on the card` : ''}
        {status.transfer
          ? ` · ${status.transfer.state === 'verifying' ? 'verifying' : 'downloading'} ${status.transfer.name} (${Math.round((100 * status.transfer.bytes) / Math.max(1, status.transfer.totalBytes))} %${status.transfer.resumedFrom ? ', resumed' : ''})`
          : status.syncing
            ? ' · checking the card'
            : ''}
        {status.paused === 'recording' ? ' · paused while the glasses record' : ''}
        {status.lastSyncAt ? ` · last checked ${formatTime(status.lastSyncAt)}` : ''}
        {status.freeBytes !== null ? ` · ${formatBytes(status.freeBytes)} free on the Mac` : ''}
      </p>
      {status.lowSpace ? (
        <Notice tone="bad">
          This Mac has less than {formatBytes(status.minFreeBytes)} free, so downloads have stopped. Free some space; the files stay on the microSD card
          meanwhile.
        </Notice>
      ) : null}
      {status.lastError && !status.lowSpace ? <Notice tone="warn">Last sync problem: {status.lastError}</Notice> : null}
      {status.warning ? <Notice tone="warn">{status.warning}</Notice> : null}
    </div>
  );
}

/**
 * The grid tile image: the gateway's small thumbnail (a video's poster, a
 * scaled photo), never the full file, loaded lazily. On this computer it is
 * a plain lazy <img>; a phone fetches it with the pairing code once the tile
 * scrolls into view.
 */
function Thumb({ item }: { item: LibraryItem }) {
  const [failed, setFailed] = useState(false);
  useEffect(() => setFailed(false), [item.key, item.status]);
  if (item.status !== 'synced' || failed) {
    return <span className="thumb-placeholder">{item.kind === 'video' ? '▶ Video' : 'Photo'}</span>;
  }
  if (LOOPBACK_PAGE) return <img src={libraryThumbUrl(item.key)} alt="" loading="lazy" decoding="async" onError={() => setFailed(true)} />;
  return <AuthorizedThumb itemKey={item.key} onFail={() => setFailed(true)} />;
}

function AuthorizedThumb({ itemKey, onFail }: { itemKey: string; onFail: () => void }) {
  const ref = useRef<HTMLSpanElement>(null);
  const [visible, setVisible] = useState(typeof IntersectionObserver === 'undefined');
  const [url, setUrl] = useState<string | null>(null);
  const fail = useRef(onFail);
  useEffect(() => {
    fail.current = onFail;
  });
  useEffect(() => {
    const el = ref.current;
    if (visible || !el || typeof IntersectionObserver === 'undefined') return;
    const io = new IntersectionObserver((entries) => {
      if (entries.some((e) => e.isIntersecting)) setVisible(true);
    });
    io.observe(el);
    return () => io.disconnect();
  }, [visible]);
  useEffect(() => {
    if (!visible) return;
    const ctrl = new AbortController();
    let made: string | null = null;
    fetchLibraryFile(itemKey, ctrl.signal, true)
      .then((blob) => {
        if (ctrl.signal.aborted) return;
        made = URL.createObjectURL(blob);
        setUrl(made);
      })
      .catch(() => {
        if (!ctrl.signal.aborted) fail.current();
      });
    return () => {
      ctrl.abort();
      if (made) URL.revokeObjectURL(made);
    };
  }, [itemKey, visible]);
  return <span ref={ref}>{url ? <img src={url} alt="" loading="lazy" decoding="async" /> : <span className="thumb-placeholder">…</span>}</span>;
}

function useLibraryBlobUrl(key: string | null): string | null {
  const [url, setUrl] = useState<string | null>(null);
  useEffect(() => {
    if (!key) {
      setUrl(null);
      return;
    }
    const ctrl = new AbortController();
    let made: string | null = null;
    fetchLibraryFile(key, ctrl.signal)
      .then((blob) => {
        if (ctrl.signal.aborted || typeof URL.createObjectURL !== 'function') return;
        made = URL.createObjectURL(blob);
        setUrl(made);
      })
      .catch(() => setUrl(null));
    return () => {
      ctrl.abort();
      if (made && typeof URL.revokeObjectURL === 'function') URL.revokeObjectURL(made);
    };
  }, [key]);
  return url;
}

function ItemViewer({
  item,
  picked,
  onPick,
  onClose,
  onChanged,
}: {
  item: LibraryItem | null;
  picked: boolean;
  onPick: (key: string) => void;
  onClose: () => void;
  onChanged: (item: LibraryItem) => void;
}) {
  const [busy, setBusy] = useState<string | null>(null);
  const [error, setError] = useState<string | null>(null);
  const [confirmDelete, setConfirmDelete] = useState(false);
  useEffect(() => {
    setError(null);
    setConfirmDelete(false);
  }, [item?.key]);
  const synced = item?.status === 'synced';

  const act = async (what: string, work: () => Promise<void>) => {
    setBusy(what);
    setError(null);
    try {
      await work();
    } catch (err) {
      setError(err instanceof ApiError ? err.message : 'That did not work.');
    } finally {
      setBusy(null);
    }
  };

  return (
    <Dialog open={item !== null} onClose={onClose} title={item?.name ?? 'Item'} wide>
      {item ? (
        <div className="viewer stack">
          {synced ? (
            item.kind === 'photo' ? (
              <PhotoView item={item} />
            ) : (
              <FramesView item={item} />
            )
          ) : (
            <Notice tone={item.status === 'failed' ? 'bad' : 'info'}>
              {item.status === 'removed'
                ? 'The Mac copy was deleted. The original is still on the microSD card; Download again brings it back.'
                : item.status === 'failed'
                  ? `The download failed${item.error ? `: ${item.error}` : ''}. The original is still on the microSD card.`
                  : 'Not on this Mac yet: it downloads while the glasses are connected.'}
            </Notice>
          )}
          {synced && item.integrity === 'damaged' ? (
            <Notice tone="warn">
              The file on the microSD card is itself damaged ({damageLabel(item.damagedReason)}){item.damagedDetail ? `: ${item.damagedDetail}` : '.'} This Mac copy is
              identical to it (CRC-32 checked). AI requests skip it.
            </Notice>
          ) : null}
          <ItemDetails item={item} />
          <div className="row wrap">
            {synced ? (
              <>
                <button type="button" className="btn" aria-pressed={picked} onClick={() => onPick(item.key)}>
                  {picked ? 'Selected for analysis' : 'Select for analysis'}
                </button>
                <button
                  type="button"
                  className="btn"
                  disabled={busy !== null}
                  onClick={() =>
                    void act('download', async () => {
                      downloadBlob(await fetchLibraryFile(item.key), item.name);
                    })
                  }
                >
                  Download
                </button>
                <button type="button" className="btn btn-ghost" disabled={busy !== null} onClick={() => setConfirmDelete(true)}>
                  Remove Mac copy…
                </button>
              </>
            ) : item.status === 'failed' || item.status === 'removed' ? (
              <button type="button" className="btn btn-primary" disabled={busy !== null} onClick={() => void act('retry', async () => onChanged(await retryItem(item.key)))}>
                {busy === 'retry' ? 'Queueing…' : item.status === 'removed' ? 'Download again' : 'Retry download'}
              </button>
            ) : null}
          </div>
          {confirmDelete ? (
            <div className="confirm-box stack" role="group" aria-label="Confirm removing the Mac copy">
              <p>
                <strong>Remove the copy on this Mac?</strong> The original stays on the glasses’ microSD card and is not touched. The item is marked as
                removed so it is not downloaded again automatically; Download again brings it back.
              </p>
              <div className="row wrap">
                <button
                  type="button"
                  className="btn btn-danger"
                  disabled={busy !== null}
                  onClick={() =>
                    void act('delete', async () => {
                      onChanged(await deleteLocalCopy(item.key));
                      setConfirmDelete(false);
                    })
                  }
                >
                  {busy === 'delete' ? 'Removing…' : 'Remove Mac copy'}
                </button>
                <button type="button" className="btn" onClick={() => setConfirmDelete(false)}>
                  Keep it
                </button>
              </div>
            </div>
          ) : null}
          {error ? <Notice tone="bad">{error}</Notice> : null}
        </div>
      ) : null}
    </Dialog>
  );
}

/** The metadata the gateway keeps for an item. */
function ItemDetails({ item }: { item: LibraryItem }) {
  return (
    <section aria-label="Details" className="stack">
      <Fields>
        <Field label="Status">
          <SyncBadge status={item.status} />
          {item.integrity === 'damaged' ? <span className="sub tone-warn"> · damaged on the card: {damageLabel(item.damagedReason)}</span> : null}
          {item.attempts > 1 ? <span className="sub"> · {item.attempts} attempts</span> : null}
        </Field>
        <Field label="Kind">
          {item.kind === 'photo' ? 'Photo' : 'Video'}
          {item.video ? (
            <span className="sub">
              {' '}
              · {formatSeconds(item.video.durationMs)}, {item.video.width}×{item.video.height}, {item.video.frames} frames, no sound
            </span>
          ) : null}
        </Field>
        <Field label="Size">
          {formatBytes(item.sizeBytes)} <span className="sub mono">({item.sizeBytes.toLocaleString()} bytes)</span>
        </Field>
        <Field label="CRC-32">{item.crc32 ? <span className="mono">{item.crc32}</span> : <span className="tone-muted">not reported (firmware before 1.5)</span>}</Field>
        <Field label="Captured">
          {item.capturedAt ? formatTime(item.capturedAt) : 'unknown'}
          {item.capturedAt ? (
            <span className={`sub${item.timeValid === false ? ' tone-warn' : ''}`}>
              {' '}
              · {item.timeValid === false ? 'the glasses’ clock was not set (time not reliable)' : item.timeValid ? 'clock set over Wi-Fi' : 'clock state unknown'}
            </span>
          ) : null}
        </Field>
        <Field label="Card ID">{item.cardId ? <span className="mono">{item.cardId}</span> : <span className="tone-muted">not reported</span>}</Field>
        <Field label="Source">
          {item.glassesId ? <span className="mono">{item.glassesId}</span> : item.device}
          <span className="sub">
            {' '}
            · file #{item.deviceId} on the card{item.glassesId ? ` · via ${item.device}` : ''}
          </span>
        </Field>
        <Field label="First seen">{formatTime(item.firstSeenAt)}</Field>
        <Field label="Copied to this Mac">{formatTime(item.syncedAt)}</Field>
        {item.sha256 ? (
          <Field label="SHA-256">
            <span className="mono break">{item.sha256}</span>
          </Field>
        ) : null}
      </Fields>
    </section>
  );
}

function PhotoView({ item }: { item: LibraryItem }) {
  const url = useLibraryBlobUrl(item.key);
  return url ? <img className="viewer-image" src={url} alt={item.name} /> : <p className="hint">Loading the photo…</p>;
}

/** Video preview: frames picked evenly by the gateway (browsers cannot play MJPEG AVI). */
function FramesView({ item }: { item: LibraryItem }) {
  const [frames, setFrames] = useState<VideoFrame[] | null>(null);
  const [error, setError] = useState<string | null>(null);
  const [index, setIndex] = useState(0);
  const [playing, setPlaying] = useState(false);
  useEffect(() => {
    let stopped = false;
    setFrames(null);
    setError(null);
    setIndex(0);
    getVideoFrames(item.key, 12)
      .then((r) => !stopped && setFrames(r.frames))
      .catch((err) => !stopped && setError(err instanceof ApiError ? err.message : 'The frames could not be read.'));
    return () => {
      stopped = true;
    };
  }, [item.key]);
  useEffect(() => {
    if (!playing || !frames?.length) return;
    const t = setInterval(() => setIndex((i) => (i + 1) % frames.length), 500);
    return () => clearInterval(t);
  }, [playing, frames]);
  if (error) return <Notice tone="bad">{error}</Notice>;
  if (!frames) return <p className="hint">Reading the video frames…</p>;
  if (!frames.length) return <p className="hint">This video has no frames.</p>;
  const f = frames[Math.min(index, frames.length - 1)];
  return (
    <div className="stack">
      <img className="viewer-image" src={f.dataUrl} alt={`${item.name}, frame at ${(f.timeMs / 1000).toFixed(1)} s`} />
      <div className="row wrap">
        <button type="button" className="btn btn-small" onClick={() => setPlaying((p) => !p)} aria-pressed={playing}>
          {playing ? 'Pause' : 'Play frames'}
        </button>
        <input
          type="range"
          min={0}
          max={frames.length - 1}
          value={index}
          aria-label="Frame"
          onChange={(e) => {
            setPlaying(false);
            setIndex(Number(e.target.value));
          }}
        />
        <span className="sub">
          Frame {index + 1} of {frames.length} · {(f.timeMs / 1000).toFixed(1)} s
        </span>
      </div>
      <p className="hint">{frames.length} frames taken evenly across the clip. Download the file to watch it in full (it plays in VLC).</p>
    </div>
  );
}
