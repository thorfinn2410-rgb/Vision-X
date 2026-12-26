// @ts-check
// /library/*: the Mac media library (docs/V1_RELEASE_API.md).
//
//   GET    /library/status
//   GET    /library/items?kind=&status=&integrity=&q=&order=newest|oldest&before=&limit=
//   GET    /library/items/:key
//   GET    /library/items/:key/file[?download=1]     bytes, Range supported
//   GET    /library/items/:key/frames?count=8        video frames for previews
//   GET    /library/items/:key/poster                a video's first valid frame (JPEG, cached on disk)
//   GET    /library/items/:key/thumb                 a small JPEG for grids: the poster, or the photo scaled down (cached)
//   DELETE /library/items/:key                       the Mac copy only (never the microSD card)
//   POST   /library/items/:key/retry
//   POST   /library/sync

import express from 'express';
import { errorBody } from '../security.js';
import { AviError, extractFramesFromFile } from '../media/avi.js';
import { LibraryError } from './library.js';

/**
 * @param {{ library: import('./library.js').MediaLibrary, access: import('express').RequestHandler }} options
 */
export function libraryRoutes({ library, access }) {
  const router = express.Router();
  router.use(access);
  router.use((_req, res, next) => {
    res.setHeader('Cache-Control', 'no-store');
    next();
  });

  /** @param {import('express').Response} res @param {unknown} err */
  const fail = (res, err) => {
    if (err instanceof LibraryError) res.status(err.status).json(errorBody(err.code, err.message));
    else res.status(500).json(errorBody('LibraryError', err instanceof Error ? err.message : 'Library error.'));
  };

  router.get('/status', (_req, res) => {
    res.json(library.status());
  });

  router.get('/items', (req, res) => {
    const q = req.query;
    const kind = q.kind === 'photo' || q.kind === 'video' ? q.kind : undefined;
    const status = typeof q.status === 'string' && ['pending', 'downloading', 'verifying', 'synced', 'failed', 'removed'].includes(q.status) ? q.status : undefined;
    res.json(
      library.list({
        kind,
        status,
        integrity: q.integrity === 'ok' || q.integrity === 'damaged' ? q.integrity : undefined,
        q: typeof q.q === 'string' ? q.q.slice(0, 80) : undefined,
        before: typeof q.before === 'string' ? q.before : undefined,
        limit: typeof q.limit === 'string' ? Number.parseInt(q.limit, 10) : undefined,
        order: q.order === 'oldest' ? 'oldest' : 'newest',
      }),
    );
  });

  router.get('/items/:key', (req, res) => {
    const item = library.get(req.params.key);
    if (!item) return void res.status(404).json(errorBody('NotFound', 'No such item in the library.'));
    res.json(item);
  });

  router.get('/items/:key/file', (req, res) => {
    const item = library.get(req.params.key);
    if (!item) return void res.status(404).json(errorBody('NotFound', 'No such item in the library.'));
    const file = library.filePath(req.params.key);
    if (!file) return void res.status(404).json(errorBody('NotSynced', `${item.name} is not on this Mac (${item.status}).`));
    res.setHeader('Cache-Control', 'private, max-age=3600');
    if (req.query.download === '1') res.setHeader('Content-Disposition', `attachment; filename="${item.name}"`);
    res.type(item.kind === 'photo' ? 'image/jpeg' : 'video/x-msvideo');
    res.sendFile(file, { acceptRanges: true, dotfiles: 'allow' }, (err) => {
      if (err && !res.headersSent) fail(res, err);
    });
  });

  router.get('/items/:key/frames', async (req, res) => {
    const item = library.get(req.params.key);
    if (!item || item.kind !== 'video') return void res.status(404).json(errorBody('NotFound', 'No such video in the library.'));
    const file = library.filePath(req.params.key);
    if (!file) return void res.status(404).json(errorBody('NotSynced', `${item.name} is not on this Mac (${item.status}).`));
    const count = Math.max(1, Math.min(12, Number.parseInt(String(req.query.count ?? '8'), 10) || 8));
    try {
      // One AVI read at a time across the gateway (each holds up to 64 MB).
      const x = await extractFramesFromFile(file, count);
      res.json({
        durationMs: x.durationMs,
        totalFrames: x.video.totalFrames,
        skippedFrames: x.skipped,
        width: x.video.width,
        height: x.video.height,
        frames: x.frames.map((f) => ({ index: f.index, timeMs: f.timeMs, dataUrl: `data:image/jpeg;base64,${f.jpeg.toString('base64')}` })),
      });
    } catch (err) {
      if (err instanceof AviError) res.status(422).json(errorBody('CorruptVideo', err.message));
      else fail(res, err);
    }
  });

  router.get('/items/:key/poster', async (req, res) => {
    try {
      const file = await library.poster(req.params.key);
      res.setHeader('Cache-Control', 'private, max-age=3600');
      res.type('image/jpeg');
      res.sendFile(file, { dotfiles: 'allow' }, (err) => {
        if (err && !res.headersSent) fail(res, err);
      });
    } catch (err) {
      if (err instanceof AviError) res.status(422).json(errorBody('CorruptVideo', err.message));
      else fail(res, err);
    }
  });

  router.get('/items/:key/thumb', async (req, res) => {
    try {
      const file = await library.thumbnail(req.params.key);
      res.setHeader('Cache-Control', 'private, max-age=3600');
      res.type('image/jpeg');
      res.sendFile(file, { dotfiles: 'allow' }, (err) => {
        if (err && !res.headersSent) fail(res, err);
      });
    } catch (err) {
      if (err instanceof AviError) res.status(422).json(errorBody('CorruptVideo', err.message));
      else fail(res, err);
    }
  });

  router.delete('/items/:key', (req, res) => {
    try {
      res.json(library.removeLocal(req.params.key));
    } catch (err) {
      fail(res, err);
    }
  });

  router.post('/items/:key/retry', (req, res) => {
    try {
      res.json(library.retry(req.params.key));
    } catch (err) {
      fail(res, err);
    }
  });

  router.post('/sync', async (_req, res) => {
    res.json(await library.reconcile());
  });

  return router;
}
