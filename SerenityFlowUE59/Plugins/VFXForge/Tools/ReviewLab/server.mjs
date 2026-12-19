import http from 'node:http';
import { promises as fs, createReadStream, createWriteStream } from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { randomUUID, randomBytes } from 'node:crypto';
import { pipeline } from 'node:stream/promises';
import { Transform } from 'node:stream';
import { validateWorkspace, initialWorkspace } from './lib/model.mjs';
import { importFolders, importVideo, newSequenceId, containedPath } from './lib/sequences.mjs';

const appRoot = path.dirname(fileURLToPath(import.meta.url));
const publicRoot = path.join(appRoot, 'public');
const defaultDataRoot = path.resolve(appRoot, '../../../../Saved/ReviewLab');
const projectRoot = path.resolve(appRoot, '../../../..');
const envRoots = (process.env.REVIEW_LAB_IMPORT_ROOTS || '').split(';').map(r => r.trim()).filter(Boolean);
const ffmpegPath = process.env.REVIEW_LAB_FFMPEG || 'ffmpeg';
const ffprobePath = process.env.REVIEW_LAB_FFPROBE || (process.env.REVIEW_LAB_FFMPEG ? path.join(path.dirname(process.env.REVIEW_LAB_FFMPEG), 'ffprobe' + path.extname(process.env.REVIEW_LAB_FFMPEG)) : 'ffprobe');
const maxJson = 2 * 1024 * 1024;
const maxMedia = 150 * 1024 * 1024;
const types = { '.png': 'image/png', '.jpg': 'image/jpeg', '.webp': 'image/webp', '.gif': 'image/gif', '.mp4': 'video/mp4', '.webm': 'video/webm' };
const error = (status, message) => Object.assign(new Error(message), { status });
const exists = async p => { try { await fs.access(p); return true; } catch { return false; } };
async function jsonBody(req) {
  if (!(req.headers['content-type'] || '').startsWith('application/json')) throw error(415, 'JSON required');
  const chunks = []; let size = 0;
  for await (const chunk of req) { size += chunk.length; if (size > maxJson) throw error(413, 'Workspace too large'); chunks.push(chunk); }
  try { return JSON.parse(Buffer.concat(chunks).toString('utf8')); } catch { throw error(400, 'Invalid JSON'); }
}
function validSignature(ext, b) {
  if (ext === '.png') return b.subarray(0, 8).equals(Buffer.from([137,80,78,71,13,10,26,10]));
  if (ext === '.jpg') return b[0] === 255 && b[1] === 216 && b[2] === 255;
  if (ext === '.gif') return ['GIF87a', 'GIF89a'].includes(b.subarray(0, 6).toString());
  if (ext === '.webp') return b.subarray(0, 4).toString() === 'RIFF' && b.subarray(8, 12).toString() === 'WEBP';
  if (ext === '.mp4') return b.subarray(4, 8).toString() === 'ftyp';
  if (ext === '.webm') return b.subarray(0, 4).equals(Buffer.from([26,69,223,163]));
  return false;
}

// The Lab lives inside a UE project's plugin folder; its name comes from that project's .uproject.
async function ueProject(dir) {
  try {
    const file = (await fs.readdir(dir)).find(n => n.toLowerCase().endsWith('.uproject'));
    return file ? { name: path.basename(file, path.extname(file)), path: path.join(dir, file) } : null;
  } catch { return null; }
}

export async function createLabServer({ dataRoot = defaultDataRoot, projectDir = projectRoot, importRoots = [projectDir, ...envRoots] } = {}) {
  const project = await ueProject(projectDir);
  const root = path.resolve(dataRoot); const mediaRoot = path.join(root, 'media');
  const seqRoot = path.join(root, 'sequences'); const archiveRoot = path.join(root, 'archives');
  await fs.mkdir(seqRoot, { recursive: true });
  const stateFile = path.join(root, 'workspace.json');
  await fs.mkdir(mediaRoot, { recursive: true });
  await fs.mkdir(path.join(root, 'history'), { recursive: true });
  let state;
  if (await exists(stateFile)) {
    state = JSON.parse(await fs.readFile(stateFile, 'utf8'));
    validateWorkspace(state.data);
    if (!Number.isSafeInteger(state.revision) || state.revision < 1) throw new Error('Invalid stored revision; restore a history snapshot');
  } else {
    state = { revision: 1, updatedAt: new Date().toISOString(), data: initialWorkspace() };
    await fs.writeFile(stateFile, JSON.stringify(state, null, 2), { flag: 'wx' });
  }
  const token = randomBytes(24).toString('hex');
  let queue = Promise.resolve();
  const serial = fn => { const result = queue.then(fn); queue = result.catch(() => {}); return result; };
  const seqMeta = async id => {
    if (!/^[0-9a-f-]{36}$/.test(id)) throw error(404, 'Sequence not found');
    try { return JSON.parse(await fs.readFile(path.join(seqRoot, id, 'seq.json'), 'utf8')); } catch { throw error(404, 'Sequence not found'); }
  };
  async function checkReferences(data) {
    for (const media of data.media) {
      const mediaPath = path.join(mediaRoot, media.id);
      const stat = await fs.lstat(mediaPath).catch(() => null);
      if (!stat?.isFile() || stat.isSymbolicLink()) throw error(400, 'Referenced media file is missing or not a regular file');
      if (stat.size !== media.size || media.type !== types[path.extname(media.id)]) throw error(400, 'Media metadata does not match stored file');
    }
    for (const e of data.effects) for (const s of e.sequences ?? []) {
      const meta = await seqMeta(s.id).catch(() => null);
      if (!meta) throw error(400, 'Referenced sequence is missing');
      for (const m of (e.marks ?? []).filter(m => m.sequenceId === s.id)) if (m.frame >= meta.frames.length) throw error(400, 'Mark frame outside its sequence');
    }
  }
  async function persist(data) {
    const next = { revision: state.revision + 1, updatedAt: new Date().toISOString(), data };
    const temporary = stateFile + '.' + randomUUID() + '.tmp';
    await fs.writeFile(path.join(root, 'history', `${state.revision}-${Date.now()}.json`), JSON.stringify(state, null, 2), { flag: 'wx' });
    try { await fs.writeFile(temporary, JSON.stringify(next, null, 2), { flag: 'wx' }); await fs.rename(temporary, stateFile); } finally { await fs.rm(temporary, { force: true }); }
    state = next;
  }
  const server = http.createServer(async (req, res) => {
    res.setHeader('X-Content-Type-Options', 'nosniff');
    res.setHeader('Referrer-Policy', 'no-referrer');
    res.setHeader('Cache-Control', 'no-store');
    res.setHeader('Content-Security-Policy', "default-src 'self'; script-src 'self'; style-src 'self' 'unsafe-inline'; img-src 'self' blob:; media-src 'self' blob:; connect-src 'self'; frame-ancestors 'none'; base-uri 'none'; form-action 'self'");
    const send = (status, value) => { res.writeHead(status, { 'Content-Type': 'application/json; charset=utf-8' }); res.end(JSON.stringify(value)); };
    try {
      const port = server.address()?.port;
      if (![`127.0.0.1:${port}`, `localhost:${port}`].includes(req.headers.host)) throw error(403, 'Invalid host');
      if (req.headers.origin && ![`http://127.0.0.1:${port}`, `http://localhost:${port}`].includes(req.headers.origin)) throw error(403, 'Cross-origin request refused');
      const url = new URL(req.url, `http://127.0.0.1:${port}`);
      if (url.pathname === '/favicon.ico' && req.method === 'GET') { res.writeHead(204); return res.end(); }
      if (req.method === 'POST') {
        if (req.headers['x-review-token'] !== token) throw error(403, 'Session token required');
      } else if (!['GET', 'HEAD'].includes(req.method)) throw error(405, 'Method not supported');
      if (url.pathname === '/api/config' && req.method === 'GET') return send(200, { token, dataRoot: root, projectRoot: projectDir, ueProject: project, importRoots, uploadLimit: maxMedia, liveBridge: false });
      if (url.pathname === '/api/workspace' && req.method === 'GET') return send(200, state);
      if (url.pathname === '/api/workspace' && req.method === 'POST') {
        const body = await jsonBody(req);
        if (!body || typeof body !== 'object' || Array.isArray(body)) throw error(400, 'Workspace envelope required');
        validateWorkspace(body.data);
        return await serial(async () => {
          if (body.revision !== state.revision) throw error(409, 'Workspace changed in another window. Reload before saving; your form is still available.');
          await checkReferences(body.data);
          await persist(body.data);
          return send(200, state);
        });
      }
      if (url.pathname === '/api/sequences/import' && req.method === 'POST') {
        const body = await jsonBody(req);
        const name = typeof body?.name === 'string' ? body.name.trim().slice(0, 200) : '';
        if (!name) throw error(400, 'Sequence name required');
        const id = newSequenceId(); const dest = path.join(seqRoot, id);
        try {
          let result, source;
          if (typeof body.video === 'string') {
            const file = await containedPath(body.video, importRoots);
            const num = v => (Number.isFinite(v) && v >= 0 && v < 86400 ? v : 0);
            result = await importVideo({ file, dest, startSeconds: num(body.startSeconds), durationSeconds: num(body.durationSeconds), ffmpeg: ffmpegPath, ffprobe: ffprobePath });
            source = { video: file };
          } else {
            if (!Array.isArray(body.folders) || !body.folders.length || body.folders.length > 20) throw error(400, 'folders[] or video required');
            const folders = [];
            for (const folder of body.folders) folders.push(await containedPath(folder, importRoots));
            const fps = Number(body.fps);
            result = await importFolders({ folders, fps: Number.isFinite(fps) && fps > 0 && fps <= 1000 ? fps : 0, dest });
            source = { folders };
          }
          const meta = { id, name, source, width: result.width, height: result.height, frames: result.frames, createdAt: new Date().toISOString() };
          await fs.writeFile(path.join(dest, 'seq.json'), JSON.stringify(meta, null, 2), { flag: 'wx' });
          return send(201, meta);
        } catch (e) { await fs.rm(dest, { recursive: true, force: true }); throw e; }
      }
      if (url.pathname === '/api/archive' && req.method === 'POST') {
        const body = await jsonBody(req);
        return await serial(async () => {
          if (body?.revision !== state.revision) throw error(409, 'Workspace changed in another window. Reload before archiving.');
          const effect = state.data.effects.find(e => e.id === body.effectId);
          if (!effect) throw error(404, 'Effect not found');
          const mode = body.mode === 'all' ? 'all' : 'marked';
          const sequences = effect.sequences ?? []; const marks = effect.marks ?? [];
          const metas = new Map(); for (const s of sequences) metas.set(s.id, await seqMeta(s.id));
          const stamp = new Date().toISOString().replace(/[:.]/g, '-').slice(0, 19);
          const slug = effect.name.normalize('NFKD').replace(/[^\w-]+/g, '_').replace(/^_+|_+$/g, '').slice(0, 60) || 'effect';
          const dest = path.join(archiveRoot, `${stamp}_${slug}`);
          await fs.mkdir(archiveRoot, { recursive: true }); await fs.mkdir(dest);
          // Copy first, save the workspace, and only then remove working frames.
          const finalRender = sequences.filter(s => s.role === 'render').at(-1);
          const kept = mode === 'all' ? sequences : sequences.filter(s => s === finalRender);
          for (const s of kept) await fs.cp(path.join(seqRoot, s.id), path.join(dest, 'sequences', s.id), { recursive: true });
          if (marks.length) await fs.mkdir(path.join(dest, 'frames'), { recursive: true });
          for (const m of marks) {
            const frame = metas.get(m.sequenceId)?.frames[m.frame]; if (!frame) continue;
            const label = (sequences.find(s => s.id === m.sequenceId)?.name || 'seq').replace(/[^\w-]+/g, '_').slice(0, 40);
            await fs.copyFile(path.join(seqRoot, m.sequenceId, frame.file), path.join(dest, 'frames', `${label}_f${String(m.frame).padStart(4, '0')}_${m.id.slice(0, 8)}.png`));
          }
          const used = [effect.referenceMediaId, ...effect.versions.map(v => v.mediaId), ...effect.notes.flatMap(n => [n.frameMediaId, n.sourceMediaId])];
          const effectMedia = state.data.media.filter(m => used.includes(m.id));
          await fs.writeFile(path.join(dest, 'effect.json'), JSON.stringify({ archivedAt: new Date().toISOString(), projectName: state.data.projectName, mode, finalRenderId: finalRender?.id ?? null, effect, sequences: [...metas.values()], media: effectMedia }, null, 2), { flag: 'wx' });
          const data = structuredClone(state.data); data.effects = data.effects.filter(e => e.id !== effect.id);
          validateWorkspace(data);
          await persist(data);
          const stillUsed = new Set(data.effects.flatMap(e => (e.sequences ?? []).map(s => s.id)));
          for (const s of sequences) if (!stillUsed.has(s.id)) await fs.rm(path.join(seqRoot, s.id), { recursive: true, force: true });
          return send(200, { state, archivePath: dest });
        });
      }
      if (url.pathname === '/api/media' && req.method === 'POST') {
        let name; try { name = decodeURIComponent(req.headers['x-file-name'] || ''); } catch { throw error(400, 'Invalid filename'); }
        name = name.replaceAll('\\', '/').split('/').pop();
        if (!name || name.length > 300) throw error(400, 'Filename required');
        let ext = path.extname(name).toLowerCase(); if (ext === '.jpeg') ext = '.jpg';
        if (!types[ext]) throw error(415, 'Use PNG, JPEG, WebP, GIF, MP4 or WebM');
        if (Number(req.headers['content-length']) > maxMedia) throw error(413, 'Media exceeds 150 MB');
        const id = randomUUID() + ext; const dest = path.join(mediaRoot, id);
        let size = 0; let prefix = Buffer.alloc(0);
        const meter = new Transform({ transform(chunk, enc, callback) { size += chunk.length; if (prefix.length < 32) prefix = Buffer.concat([prefix, chunk.subarray(0, 32 - prefix.length)]); callback(size > maxMedia ? error(413, 'Media exceeds 150 MB') : null, chunk); } });
        try { await pipeline(req, meter, createWriteStream(dest, { flags: 'wx' })); if (!validSignature(ext, prefix)) throw error(415, 'File signature does not match supported media type'); }
        catch (e) { await fs.rm(dest, { force: true }); throw e; }
        return send(201, { id, name, type: types[ext], size, createdAt: new Date().toISOString() });
      }
      const seqMatch = /^\/api\/sequences\/([0-9a-f-]{36})(?:\/(\d{6}\.png))?$/.exec(url.pathname);
      if (seqMatch && ['GET', 'HEAD'].includes(req.method)) {
        const meta = await seqMeta(seqMatch[1]);
        if (!seqMatch[2]) return send(200, meta);
        if (!meta.frames.some(f => f.file === seqMatch[2])) throw error(404, 'Frame not found');
        const bytes = await fs.readFile(path.join(seqRoot, seqMatch[1], seqMatch[2]));
        res.writeHead(200, { 'Content-Type': 'image/png', 'Content-Length': bytes.length, 'Cache-Control': 'private, max-age=31536000, immutable' });
        return res.end(req.method === 'HEAD' ? undefined : bytes);
      }
      if (url.pathname.startsWith('/api/')) {
        if (req.method !== 'GET' && req.method !== 'HEAD') throw error(404, 'Endpoint not found');
        const mediaMatch = /^\/api\/media\/([0-9a-f-]{36}\.(?:png|jpg|webp|gif|mp4|webm))$/.exec(url.pathname);
        if (!mediaMatch || !state.data.media.some(m => m.id === mediaMatch[1])) throw error(404, 'Media not found');
        const filename = path.join(mediaRoot, mediaMatch[1]); const stat = await fs.lstat(filename);
        if (!stat.isFile() || stat.isSymbolicLink()) throw error(404, 'Media is not a regular file');
        let start = 0; let end = stat.size - 1; let status = 200;
        if (req.headers.range) {
          const match = /^bytes=(\d*)-(\d*)$/.exec(req.headers.range);
          if (!match || (!match[1] && !match[2])) throw error(416, 'Invalid range');
          if (match[1]) { start = Number(match[1]); if (match[2]) end = Math.min(Number(match[2]), end); }
          else start = Math.max(0, stat.size - Number(match[2]));
          if (!Number.isSafeInteger(start) || !Number.isSafeInteger(end) || start > end || start >= stat.size) { res.setHeader('Content-Range', `bytes */${stat.size}`); throw error(416, 'Range outside media'); }
          status = 206; res.setHeader('Content-Range', `bytes ${start}-${end}/${stat.size}`);
        }
        res.writeHead(status, { 'Content-Type': types[path.extname(filename)], 'Accept-Ranges': 'bytes', 'Content-Length': end - start + 1 });
        if (req.method === 'HEAD') return res.end();
        await pipeline(createReadStream(filename, { start, end }), res); return;
      }
      if (req.method === 'POST') throw error(404, 'Endpoint not found');
      const staticFiles = { '/': ['index.html', 'text/html'], '/app.js': ['app.js', 'text/javascript'], '/review-controls.mjs': ['review-controls.mjs', 'text/javascript'], '/work-brief.mjs': ['work-brief.mjs', 'text/javascript'], '/inspector.mjs': ['inspector.mjs', 'text/javascript'], '/icons.mjs': ['icons.mjs', 'text/javascript'], '/favicon.svg': ['favicon.svg', 'image/svg+xml'], '/styles.css': ['styles.css', 'text/css'] };
      const entry = staticFiles[url.pathname];
      if (!entry) throw error(404, 'Page not found');
      const bytes = await fs.readFile(path.join(publicRoot, entry[0]));
      res.writeHead(200, { 'Content-Type': `${entry[1]}; charset=utf-8`, 'Cache-Control': 'no-cache' }); res.end(req.method === 'HEAD' ? undefined : bytes);
    } catch (e) {
      if (res.headersSent || res.destroyed) return;
      const status = e.status || (e.code === 'ENOENT' ? 404 : 500);
      if (status === 500) console.error(e);
      send(status, { error: status === 500 ? 'Local storage error; previous workspace retained' : e.message });
    }
  });
  server.requestTimeout = 120000;
  return server;
}

if (process.argv[1] && path.resolve(process.argv[1]) === fileURLToPath(import.meta.url)) {
  const port = Number(process.env.REVIEW_LAB_PORT || 4318);
  if (!Number.isInteger(port) || port < 1024 || port > 65535) throw new Error('Invalid REVIEW_LAB_PORT');
  const dataRoot = process.env.REVIEW_LAB_DATA_DIR || defaultDataRoot;
  const server = await createLabServer({ dataRoot });
  server.on('error', e => { console.error(e.code === 'EADDRINUSE' ? `Port ${port} already in use. Choose REVIEW_LAB_PORT; no existing process was stopped.` : e); process.exitCode = 1; });
  server.listen(port, '127.0.0.1', () => console.log(`VFX Review Lab: http://127.0.0.1:${port}\nData: ${path.resolve(dataRoot)}\nForge bridge: not connected (manual workflow)`));
}
