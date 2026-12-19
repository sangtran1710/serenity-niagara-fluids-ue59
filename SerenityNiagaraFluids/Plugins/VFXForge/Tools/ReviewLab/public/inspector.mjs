// Frame inspector: frame-exact comparison of image sequences with pixel zoom,
// exposure, channel isolation and region marks. Frames are decoded PNGs, so
// stepping is by real frame index, not browser video time.
import { icon } from './icons.mjs';
const esc = value => String(value ?? '').replace(/[&<>"']/g, c => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;', "'": '&#39;' }[c]));
const clamp = (v, lo, hi) => Math.max(lo, Math.min(hi, v));
const statusLabels = { open: 'Needs Fix', fixed: 'In Review', accepted: 'Accepted' };
const statusColors = { open: '#f39c12', fixed: '#3498db', accepted: '#2ecc71' };
const roleLabels = { reference: 'Reference', render: 'Render' };
const channels = [['rgb', 'RGB'], ['r', 'R'], ['g', 'G'], ['b', 'B'], ['a', 'Alpha'], ['luma', 'Luma']];
const modes = [
  ['side', 'Side', 'Side-by-side comparison (1)'],
  ['wipe', 'Wipe', 'Wipe split screen (2)'],
  ['diff', 'Diff', 'A−B Difference highlight (3)'],
  ['flip', 'Flip', 'Flip between A and B (4)']
];

// Marks side panel is collapsible; closed by default so the viewer gets the full width.
let marksOpen = (() => { try { return localStorage.getItem('review-lab-marks-open') === 'true'; } catch { return false; } })();
function setMarksOpen(open) {
  marksOpen = open;
  try { localStorage.setItem('review-lab-marks-open', String(open)); } catch { /* view pref only */ }
  mounted?.root.classList.toggle('marks-closed', !open);
  renderBar(); draw();
}
const view = {
  key: null, aId: '', bId: '', frame: 0, mode: 'side', zoom: 1, cx: .5, cy: .5, ev: 0, channel: 'rgb', clip: false, wipe: .5, playing: false, speed: 1,
  markMode: false, filter: 'open', selected: null, showA: false, draft: null, labels: true,
  filmstrip: (() => { try { const v = localStorage.getItem('review-lab-filmstrip'); return v === null ? true : v === 'true'; } catch { return true; } })()
};
const metas = new Map();
const pending = new Map();
const rawCache = new Map();
const procCache = new Map();
let ctx = null, mounted = null;

function remember(map, key, value, limit) { map.delete(key); map.set(key, value); while (map.size > limit) map.delete(map.keys().next().value); return value; }
function saveView() {
  try { localStorage.setItem(`review-lab-inspect:${view.key}`, JSON.stringify({ aId: view.aId, bId: view.bId, mode: view.mode, ev: view.ev, channel: view.channel, clip: view.clip, filter: view.filter, frame: view.frame })); } catch { /* view prefs only */ }
}
function loadView(effect) {
  Object.assign(view, { key: effect.id, aId: '', bId: '', frame: 0, mode: 'side', zoom: 1, cx: .5, cy: .5, ev: 0, channel: 'rgb', clip: false, playing: false, markMode: false, filter: 'open', selected: null, draft: null });
  try { Object.assign(view, JSON.parse(localStorage.getItem(`review-lab-inspect:${effect.id}`) || '{}')); } catch { /* ignore */ }
}

// ---------- sequence helpers ----------
const sequences = () => ctx.effect.sequences ?? [];
const marks = () => ctx.effect.marks ?? [];
const entry = id => sequences().find(s => s.id === id);
const meta = id => metas.get(id);
function seqA() { return entry(view.aId); }
function seqB() { return entry(view.bId); }
function master() {
  const sa = seqA() && meta(view.aId) ? seqA() : null;
  const sb = seqB() && meta(view.bId) ? seqB() : null;
  if (view.masterChoice === 'a' && sa) return sa;
  if (view.masterChoice === 'b' && sb) return sb;
  if (sa && sb) {
    const ca = meta(sa.id).frames.length;
    const cb = meta(sb.id).frames.length;
    if (ca > cb * 1.5) return sa;
    return sb;
  }
  return sb || sa;
}
function tRel(s, i) { const m = meta(s.id); return m.frames[clamp(i, 0, m.frames.length - 1)].t - s.onset; }
function nearest(s, t) {
  const frames = meta(s.id).frames; let lo = 0, hi = frames.length - 1; const target = t + s.onset;
  while (hi - lo > 1) { const mid = (lo + hi) >> 1; if (frames[mid].t < target) lo = mid; else hi = mid; }
  return Math.abs(frames[lo].t - target) <= Math.abs(frames[hi].t - target) ? lo : hi;
}
function current() {
  const m = master(); if (!m) return null;
  const count = meta(m.id).frames.length; view.frame = clamp(view.frame, 0, count - 1);
  const t = tRel(m, view.frame);
  const a = seqA() && meta(view.aId) ? seqA() : null, b = seqB() && meta(view.bId) ? seqB() : null;
  return { m, count, t, a, b, ai: a ? (a === m ? view.frame : nearest(a, t)) : null, bi: b ? (b === m ? view.frame : nearest(b, t)) : null };
}
const frameUrl = (id, i) => `/api/sequences/${id}/${meta(id).frames[i].file}`;

async function ensureMetas() {
  const missing = sequences().filter(s => !metas.has(s.id));
  await Promise.all(missing.map(async s => { try { metas.set(s.id, await ctx.api(`/api/sequences/${s.id}`)); } catch (e) { ctx.toast(e.message, true); } }));
  if (!entry(view.aId)) view.aId = sequences().find(s => s.role === 'reference')?.id || '';
  if (!entry(view.bId)) view.bId = sequences().filter(s => s.role === 'render').at(-1)?.id || '';
  return missing.length > 0;
}

const RAW_CACHE_LIMIT = 200;
const PROC_CACHE_LIMIT = 64;

// ---------- pixels ----------
function loadRaw(id, i) {
  const key = `${id}:${i}`;
  if (rawCache.has(key)) return Promise.resolve(remember(rawCache, key, rawCache.get(key), RAW_CACHE_LIMIT));
  if (pending.has(key)) return pending.get(key);
  const job = new Promise((resolve, reject) => {
    const img = new Image();
    img.onload = () => {
      const c = document.createElement('canvas'); c.width = img.naturalWidth; c.height = img.naturalHeight;
      const g = c.getContext('2d', { willReadFrequently: true }); g.drawImage(img, 0, 0);
      let _data = null;
      const item = {
        width: img.naturalWidth,
        height: img.naturalHeight,
        canvas: c,
        img,
        get data() {
          if (!_data) _data = g.getImageData(0, 0, c.width, c.height).data;
          return _data;
        }
      };
      resolve(remember(rawCache, key, item, RAW_CACHE_LIMIT));
    };
    img.onerror = () => reject(new Error('Không tải được frame'));
    img.src = frameUrl(id, i);
  }).finally(() => pending.delete(key));
  pending.set(key, job); return job;
}
const toLinear = new Float32Array(256).map((_, v) => { const c = v / 255; return c <= .04045 ? c / 12.92 : ((c + .055) / 1.055) ** 2.4; });
let lutEv = null, lut = null;
function exposureLut(ev) {
  if (lutEv === ev) return lut;
  const k = 2 ** ev; lut = new Uint8ClampedArray(256);
  for (let v = 0; v < 256; v++) { const l = Math.min(1, toLinear[v] * k); lut[v] = Math.round(255 * (l <= .0031308 ? 12.92 * l : 1.055 * l ** (1 / 2.4) - .055)); }
  lutEv = ev; return lut;
}
function toCanvas(data) { const c = document.createElement('canvas'); c.width = data.width; c.height = data.height; c.getContext('2d').putImageData(data, 0, 0); return c; }
function processed(id, i, raw) {
  if (view.ev === 0 && view.channel === 'rgb' && !view.clip) {
    return raw.canvas || raw.img;
  }
  const key = `${id}:${i}:${view.ev}:${view.channel}:${view.clip}`;
  if (procCache.has(key)) return remember(procCache, key, procCache.get(key), PROC_CACHE_LIMIT);
  const L = exposureLut(view.ev), s = raw.data, out = new ImageData(raw.width, raw.height), d = out.data, ch = view.channel;
  for (let p = 0; p < s.length; p += 4) {
    const r = s[p], g = s[p + 1], b = s[p + 2];
    let R, G, B;
    if (ch === 'rgb') { R = L[r]; G = L[g]; B = L[b]; }
    else if (ch === 'a') { R = G = B = s[p + 3]; }
    else { const v = ch === 'r' ? r : ch === 'g' ? g : ch === 'b' ? b : (r * 54 + g * 183 + b * 19) >> 8; R = G = B = L[v]; }
    if (view.clip && ch !== 'a' && (r >= 254 || g >= 254 || b >= 254)) { R = 255; G = 0; B = 255; }
    d[p] = R; d[p + 1] = G; d[p + 2] = B; d[p + 3] = 255;
  }
  return remember(procCache, key, toCanvas(out), PROC_CACHE_LIMIT);
}
function difference(a, b) {
  const key = `diff:${view.aId}:${a.i}:${view.bId}:${b.i}:${view.ev}`;
  if (procCache.has(key)) return remember(procCache, key, procCache.get(key), PROC_CACHE_LIMIT);
  const k = 2 ** view.ev, out = new ImageData(a.raw.width, a.raw.height), d = out.data, x = a.raw.data, y = b.raw.data;
  for (let p = 0; p < x.length; p += 4) { d[p] = Math.abs(x[p] - y[p]) * k; d[p + 1] = Math.abs(x[p + 1] - y[p + 1]) * k; d[p + 2] = Math.abs(x[p + 2] - y[p + 2]) * k; d[p + 3] = 255; }
  return remember(procCache, key, toCanvas(out), PROC_CACHE_LIMIT);
}

// ---------- layout ----------
function viewports(c, W, H) {
  const pad = 8;
  const one = { x: pad, y: pad, w: W - 2 * pad, h: H - 2 * pad };
  if (view.mode === 'side' && c.a && c.b) {
    // Pick the split (left/right or top/bottom) that shows both images larger.
    const ma = meta(c.a.id), mb = meta(c.b.id);
    const area = (m, w, h) => Math.min(w / m.width, h / m.height) ** 2 * m.width * m.height;
    const fitIn = (w, h) => Math.min(area(ma, w, h), area(mb, w, h));
    const cw = (W - 3 * pad) / 2, ch = (H - 3 * pad) / 2;
    if (fitIn(one.w, ch) > fitIn(cw, one.h)) return [{ ...one, h: ch, side: 'A' }, { ...one, y: 2 * pad + ch, h: ch, side: 'B' }];
    return [{ ...one, w: cw, side: 'A' }, { ...one, x: 2 * pad + cw, w: cw, side: 'B' }];
  }
  if (view.mode === 'side') return [{ ...one, side: c.b ? 'B' : 'A' }];
  if (view.mode === 'flip') return [{ ...one, side: view.showA || !c.b ? 'A' : 'B' }];
  return [{ ...one, side: 'AB' }];
}
function placement(r, w, h) {
  const fit = Math.min(r.w / w, r.h / h), scale = fit * view.zoom;
  return { scale, fit, ox: r.x + r.w / 2 - view.cx * w * scale, oy: r.y + r.h / 2 - view.cy * h * scale };
}
function sideInfo(c, side) {
  if (side === 'A' && c.a) return { s: c.a, i: c.ai, m: meta(c.a.id) };
  if (side === 'B' && c.b) return { s: c.b, i: c.bi, m: meta(c.b.id) };
  return null;
}

// ---------- drawing ----------
let drawToken = 0;
async function draw() {
  if (!mounted) return;
  const token = ++drawToken; const c = current();
  const canvas = mounted.canvas; const dpr = window.devicePixelRatio || 1;
  const W = Math.round(canvas.clientWidth * dpr), H = Math.round(canvas.clientHeight * dpr);
  if (canvas.width !== W || canvas.height !== H) { canvas.width = W; canvas.height = H; }
  const g = canvas.getContext('2d');
  if (!c) { g.fillStyle = '#0d1012'; g.fillRect(0, 0, W, H); drawTimeline(); updateReadout(); updateTransport(); return; }
  const need = [];
  if (c.a) need.push(['A', c.a.id, c.ai]);
  if (c.b) need.push(['B', c.b.id, c.bi]);
  let raws;
  try { raws = Object.fromEntries(await Promise.all(need.map(async ([side, id, i]) => [side, { raw: await loadRaw(id, i), i }]))); }
  catch (e) { ctx.toast(e.message, true); return; }
  if (token !== drawToken || !mounted) return;
  g.setTransform(1, 0, 0, 1, 0, 0); g.fillStyle = '#0d1012'; g.fillRect(0, 0, W, H);
  const label = (r, text, color = '#e8eff1') => { g.font = `${11 * dpr}px Segoe UI, sans-serif`; const w = Math.min(g.measureText(text).width + 10 * dpr, r.w - 12 * dpr); g.fillStyle = 'rgba(13,16,18,.6)'; g.fillRect(r.x + 4 * dpr, r.y + 4 * dpr, w, 17 * dpr); g.fillStyle = color; g.save(); g.beginPath(); g.rect(r.x + 4 * dpr, r.y + 4 * dpr, w, 17 * dpr); g.clip(); g.fillText(text, r.x + 9 * dpr, r.y + 16 * dpr); g.restore(); };
  const paint = (r, side, clipRect) => {
    const info = sideInfo(c, side); if (!info) return;
    const raw = raws[side].raw, p = placement(r, raw.width, raw.height);
    g.save(); g.beginPath(); const k = clipRect || r; g.rect(k.x, k.y, k.w, k.h); g.clip();
    g.imageSmoothingEnabled = p.scale < 1;
    g.drawImage(processed(info.s.id, info.i, raw), p.ox, p.oy, raw.width * p.scale, raw.height * p.scale);
    drawMarks(g, info, p, raw, dpr);
    g.restore();
  };
  for (const r of viewports(c, W, H)) {
    if (r.side === 'A' || r.side === 'B') {
      paint(r, r.side);
      const info = sideInfo(c, r.side);
      if (info && view.labels) label(r, `${r.side} · ${info.s.name} · f${info.i} · ${fmt(tRel(info.s, info.i))}`);
    } else if (view.mode === 'wipe') {
      const wx = r.x + r.w * view.wipe;
      if (c.a) paint(r, 'A', { x: r.x, y: r.y, w: wx - r.x, h: r.h });
      if (c.b) paint(r, 'B', { x: wx, y: r.y, w: r.x + r.w - wx, h: r.h });
      g.fillStyle = '#1abc9c'; g.fillRect(wx - dpr, r.y, 2 * dpr, r.h);
      g.beginPath(); g.arc(wx, r.y + r.h / 2, 7 * dpr, 0, Math.PI * 2); g.fill();
      if (view.labels) label(r, `A ◀ wipe ▶ B · f${c.bi ?? c.ai}`);
    } else if (view.mode === 'diff') {
      if (!c.a || !c.b) { label(r, 'Hiệu cần cả A và B', '#f2a7a0'); continue; }
      const a = raws.A, b = raws.B;
      if (a.raw.width !== b.raw.width || a.raw.height !== b.raw.height) { label(r, `Hiệu chỉ dùng khi A và B cùng kích thước (A ${a.raw.width}×${a.raw.height}, B ${b.raw.width}×${b.raw.height}). Dùng để so hai bản render cùng camera.`, '#f2a7a0'); continue; }
      const p = placement(r, a.raw.width, a.raw.height);
      g.save(); g.beginPath(); g.rect(r.x, r.y, r.w, r.h); g.clip(); g.imageSmoothingEnabled = p.scale < 1;
      g.drawImage(difference(a, b), p.ox, p.oy, a.raw.width * p.scale, a.raw.height * p.scale); g.restore();
      if (view.labels) label(r, `|A − B| × 2^EV · A f${c.ai} · B f${c.bi}`);
    }
  }
  if (view.draft && mounted.drag?.kind === 'mark') {
    const d = mounted.drag; g.strokeStyle = '#ffffff'; g.setLineDash([6 * dpr, 4 * dpr]); g.lineWidth = 1.5 * dpr;
    g.strokeRect(Math.min(d.x0, d.x1), Math.min(d.y0, d.y1), Math.abs(d.x1 - d.x0), Math.abs(d.y1 - d.y0)); g.setLineDash([]);
  }
  drawTimeline(); updateReadout(); updateTransport();
  if (view.filmstrip && (!filmstripMasterId || filmstripMasterId !== c?.m?.id)) renderFilmstrip();
  preload(c);
}
function drawMarks(g, info, p, raw, dpr) {
  const t = tRel(info.s, info.i); const step = frameStep(info.s);
  const d = view.draft;
  if (d?.region && !mounted.drag && d.sequenceId === info.s.id && d.frame === info.i) {
    g.lineWidth = 2 * dpr; g.strokeStyle = statusColors.open; g.setLineDash([6 * dpr, 4 * dpr]);
    g.strokeRect(p.ox + d.region.x * raw.width * p.scale, p.oy + d.region.y * raw.height * p.scale, d.region.w * raw.width * p.scale, d.region.h * raw.height * p.scale); g.setLineDash([]);
  }
  for (const m of marks()) {
    const own = m.sequenceId === info.s.id && m.frame === info.i;
    const carried = !own && entry(m.sequenceId)?.role === info.s.role && Math.abs(m.t - t) <= step / 2 + 1e-6;
    if ((!own && !carried) || !m.region) continue;
    if (view.filter !== 'all' && m.status !== view.filter && m.id !== view.selected) continue;
    const x = p.ox + m.region.x * raw.width * p.scale, y = p.oy + m.region.y * raw.height * p.scale;
    const w = m.region.w * raw.width * p.scale, h = m.region.h * raw.height * p.scale;
    g.lineWidth = (m.id === view.selected ? 3 : 1.75) * dpr; g.strokeStyle = statusColors[m.status];
    if (carried) g.setLineDash([5 * dpr, 4 * dpr]);
    g.strokeRect(x, y, w, h); g.setLineDash([]);
    const n = marks().indexOf(m) + 1;
    g.font = `bold ${12 * dpr}px Segoe UI, sans-serif`; g.fillStyle = statusColors[m.status];
    g.fillText(`#${n}${carried ? ' ↪' : ''}`, x + 3 * dpr, y - 4 * dpr);
  }
}
function frameStep(s) { const f = meta(s.id).frames; return f.length > 1 ? (f.at(-1).t - f[0].t) / (f.length - 1) : 1 / 60; }
function preload(c) {
  const distances = view.playing ? [1, 2, 3, 4, 5, 6, 8, 10] : [1, 2, -1, 3];
  for (const d of distances) {
    if (c.b) { const i = c.bi + d; if (i >= 0 && i < meta(c.b.id).frames.length) loadRaw(c.b.id, i).catch(() => {}); }
    if (c.a) { const i = c.a === c.m ? c.ai + d : nearest(c.a, tRel(c.m, clamp(view.frame + d, 0, c.count - 1))); if (i >= 0 && i < meta(c.a.id).frames.length) loadRaw(c.a.id, i).catch(() => {}); }
  }
}
const fmt = t => `${t >= 0 ? '+' : '−'}${Math.abs(t).toFixed(3)}s`;

function drawTimeline() {
  const canvas = mounted.timeline; const dpr = window.devicePixelRatio || 1;
  const W = Math.round(canvas.clientWidth * dpr), H = Math.round(canvas.clientHeight * dpr);
  if (canvas.width !== W || canvas.height !== H) { canvas.width = W; canvas.height = H; }
  const g = canvas.getContext('2d'); g.fillStyle = '#1a1e22'; g.fillRect(0, 0, W, H);
  const c = current(); if (!c) return;
  const pad = 12 * dpr, x = i => pad + (c.count > 1 ? i * (W - 2 * pad) / (c.count - 1) : 0), gap = (W - 2 * pad) / Math.max(1, c.count - 1);
  g.font = `${10 * dpr}px Consolas, monospace`;
  for (let i = 0; i < c.count; i++) {
    const major = i % 10 === 0; if (!major && gap < 3 * dpr) continue;
    g.fillStyle = major ? '#5b656d' : '#2e343a'; g.fillRect(x(i), H - (major ? 16 : 9) * dpr, Math.max(1, dpr), (major ? 16 : 9) * dpr);
    if (major) { g.fillStyle = '#8e989f'; g.fillText(String(i), x(i) + 3 * dpr, H - 5 * dpr); }
  }
  const onset = nearest(c.m, 0);
  g.fillStyle = '#1abc9c'; g.fillRect(x(onset), 0, Math.max(1, dpr), H); g.fillText('onset', x(onset) + 3 * dpr, 11 * dpr);
  for (const m of marks()) {
    if (view.filter !== 'all' && m.status !== view.filter) continue;
    const i = nearest(c.m, m.t); g.fillStyle = statusColors[m.status];
    g.beginPath(); g.arc(x(i), 20 * dpr, (m.id === view.selected ? 6 : 4.5) * dpr, 0, Math.PI * 2); g.fill();
  }
  g.fillStyle = '#ffffff'; g.fillRect(x(view.frame) - dpr, 0, 2 * dpr, H);
  mounted.tlX = { pad, gap, count: c.count, W };
}

// ---------- readout / transport ----------
let hover = null;
function sample(side, nx, ny) {
  const c = current(); const info = c && sideInfo(c, side); if (!info) return null;
  const raw = rawCache.get(`${info.s.id}:${info.i}`); if (!raw) return null;
  const px = Math.floor(nx * raw.width), py = Math.floor(ny * raw.height);
  if (px < 0 || py < 0 || px >= raw.width || py >= raw.height) return null;
  const o = (py * raw.width + px) * 4, d = raw.data;
  return `${side} ${px},${py} · RGB ${d[o]} ${d[o + 1]} ${d[o + 2]}${d[o] >= 254 || d[o + 1] >= 254 || d[o + 2] >= 254 ? ' · clipped' : ''}`;
}
function updateHud() {
  const el = mounted?.root.querySelector('#insp-hud'); if (!el) return;
  const items = [];
  if (view.ev !== 0) items.push(`<button type="button" data-insp="reset-ev" title="Click to reset to 0 (E)">EV ${view.ev > 0 ? '+' : ''}${view.ev} ${icon('close', 12)}</button>`);
  if (view.channel !== 'rgb') items.push(`<button type="button" data-insp="reset-ch" title="Click to reset to RGB">Channel ${channels.find(([k]) => k === view.channel)[1]} ${icon('close', 12)}</button>`);
  if (view.clip) items.push(`<button type="button" class="clip" data-insp="reset-clip" title="Disable clipped overlay">Clipped ${icon('close', 12)}</button>`);
  if (view.markMode) items.push(`<button type="button" class="mark" data-insp="mark" title="Exit Mark mode (M)">${icon('mark', 14)} Marking ROI ${icon('close', 12)}</button>`);
  el.innerHTML = items.join('');
}
function updateReadout() {
  if (!mounted) return;
  updateHud();
  const el = mounted.readout; const c = current();
  if (!c) { el.textContent = ''; return; }
  const zoomText = `Zoom ${(placementFor(c)?.scale ?? 1).toFixed(2)}× screen`;
  if (!hover) { el.textContent = `${zoomText} · hover to inspect pixels`; return; }
  el.textContent = [sample('A', hover.nx, hover.ny), sample('B', hover.nx, hover.ny), zoomText].filter(Boolean).join('   |   ');
}
function placementFor(c) {
  const canvas = mounted.canvas, dpr = window.devicePixelRatio || 1;
  const r = viewports(c, canvas.clientWidth * dpr, canvas.clientHeight * dpr).at(-1);
  const info = sideInfo(c, r.side === 'AB' ? (c.b ? 'B' : 'A') : r.side); if (!info) return null;
  return placement(r, info.m.width, info.m.height);
}
function updateTransport() {
  if (!mounted) return;
  const el = mounted.root.querySelector('#insp-frame'); const c = current();
  if (!el) return;
  el.textContent = c ? `${c.m === c.b ? 'B' : 'A'} frame ${view.frame} / ${c.count - 1} · ${fmt(c.t)} from onset${c.a && c.b ? ` · A f${c.ai} · B f${c.bi}` : ''}` : 'No frame sequence';
  const playBtn = mounted.root.querySelector('[data-insp=play]');
  if (playBtn) {
    const isPlaying = Boolean(view.playing);
    if (playBtn._playingState !== isPlaying) {
      playBtn._playingState = isPlaying;
      playBtn.innerHTML = isPlaying ? icon('pause', 16) : icon('play', 16);
      playBtn.title = isPlaying ? 'Pause (Space)' : 'Play (Space)';
      playBtn.setAttribute('aria-label', isPlaying ? 'Pause' : 'Play');
    }
  }
  updateFilmstripActive();
}

// ---------- interaction ----------
function hit(event) {
  const c = current(); if (!c) return null;
  const canvas = mounted.canvas, rect = canvas.getBoundingClientRect(), dpr = window.devicePixelRatio || 1;
  const sx = (event.clientX - rect.left) * dpr, sy = (event.clientY - rect.top) * dpr;
  for (const r of viewports(c, canvas.width, canvas.height)) {
    if (sx < r.x || sx > r.x + r.w || sy < r.y || sy > r.y + r.h) continue;
    let side = r.side;
    if (side === 'AB') side = view.mode === 'wipe' ? (sx < r.x + r.w * view.wipe ? 'A' : 'B') : (c.b ? 'B' : 'A');
    const info = sideInfo(c, side); if (!info) return null;
    const p = placement(r, info.m.width, info.m.height);
    return { sx, sy, r, side, info, p, nx: (sx - p.ox) / (info.m.width * p.scale), ny: (sy - p.oy) / (info.m.height * p.scale) };
  }
  return null;
}
function onWheel(event) {
  const h = hit(event); if (!h) return; event.preventDefault();
  const factor = Math.exp(-event.deltaY * .0015);
  view.zoom = clamp(view.zoom * factor, .25, 256);
  const scale = h.p.fit * view.zoom;
  view.cx = h.nx - (h.sx - (h.r.x + h.r.w / 2)) / (h.info.m.width * scale);
  view.cy = h.ny - (h.sy - (h.r.y + h.r.h / 2)) / (h.info.m.height * scale);
  draw();
}
function onDown(event) {
  const h = hit(event); if (!h) return;
  mounted.canvas.setPointerCapture(event.pointerId);
  if (view.mode === 'wipe' && Math.abs(h.sx - (h.r.x + h.r.w * view.wipe)) < 10 * (window.devicePixelRatio || 1)) { mounted.drag = { kind: 'wipe', r: h.r }; return; }
  if (view.markMode && event.button === 0) {
    view.draft = { sequenceId: h.info.s.id, frame: h.info.i, side: h.side };
    mounted.drag = { kind: 'mark', x0: h.sx, y0: h.sy, x1: h.sx, y1: h.sy, h }; return;
  }
  mounted.drag = { kind: 'pan', x: event.clientX, y: event.clientY, cx: view.cx, cy: view.cy, h };
}
function onMove(event) {
  const h = hit(event); hover = h ? { nx: h.nx, ny: h.ny } : null;
  const d = mounted.drag;
  if (!d) { updateReadout(); mounted.canvas.style.cursor = view.markMode ? 'crosshair' : (view.mode === 'wipe' && h && Math.abs(h.sx - (h.r.x + h.r.w * view.wipe)) < 10 * (window.devicePixelRatio || 1)) ? 'ew-resize' : 'grab'; return; }
  const dpr = window.devicePixelRatio || 1;
  if (d.kind === 'wipe') { const rect = mounted.canvas.getBoundingClientRect(); view.wipe = clamp(((event.clientX - rect.left) * dpr - d.r.x) / d.r.w, 0, 1); draw(); }
  else if (d.kind === 'pan') { const s = d.h.p.scale; view.cx = d.cx - (event.clientX - d.x) * dpr / (d.h.info.m.width * s); view.cy = d.cy - (event.clientY - d.y) * dpr / (d.h.info.m.height * s); draw(); }
  else if (d.kind === 'mark') { const rect = mounted.canvas.getBoundingClientRect(); d.x1 = (event.clientX - rect.left) * dpr; d.y1 = (event.clientY - rect.top) * dpr; draw(); }
}
function onUp() {
  const d = mounted.drag; mounted.drag = null; if (!d) return;
  if (d.kind === 'mark') {
    const { p, info } = d.h, W = info.m.width * p.scale, H = info.m.height * p.scale;
    const x0 = clamp((Math.min(d.x0, d.x1) - p.ox) / W, 0, 1), y0 = clamp((Math.min(d.y0, d.y1) - p.oy) / H, 0, 1);
    const x1 = clamp((Math.max(d.x0, d.x1) - p.ox) / W, 0, 1), y1 = clamp((Math.max(d.y0, d.y1) - p.oy) / H, 0, 1);
    view.draft.region = x1 - x0 > .002 && y1 - y0 > .002 ? { x: x0, y: y0, w: x1 - x0, h: y1 - y0 } : null;
    renderSide(); mounted.root.querySelector('#insp-draft-text')?.focus();
  }
  draw();
}
function onKey(event) {
  const tg = event.target;
  if (!mounted || document.querySelector('dialog[open]') || tg.tagName === 'TEXTAREA' || tg.tagName === 'SELECT' || (tg.tagName === 'INPUT' && !['checkbox', 'range'].includes(tg.type))) return;
  if ((event.ctrlKey || event.metaKey) && event.shiftKey && (event.key === 'c' || event.key === 'C')) {
    event.preventDefault();
    const selId = view.selected || marks()[0]?.id;
    if (selId) copyMarkRoi(selId);
    else ctx.toast('Chưa chọn đánh dấu nào để copy ảnh', true);
    return;
  }
  if (event.ctrlKey || event.metaKey || event.altKey) return;
  const c = current(); const k = event.key;
  const map = {
    ArrowRight: () => step(event.shiftKey ? 10 : 1), ArrowLeft: () => step(event.shiftKey ? -10 : -1),
    Home: () => go(0), End: () => go((c?.count ?? 1) - 1), ' ': () => togglePlay(),
    f: () => fit(), F: () => fit(), z: () => oneToOne(), Z: () => oneToOne(),
    m: () => toggleMark(), M: () => toggleMark(), n: () => setMarksOpen(!marksOpen), N: () => setMarksOpen(!marksOpen), x: () => flip(), X: () => flip(),
    '1': () => setMode('side'), '2': () => setMode('wipe'), '3': () => setMode('diff'), '4': () => setMode('flip'),
    c: () => cycleChannel(), C: () => cycleChannel(), e: () => setEv(0), E: () => setEv(0),
    h: () => { view.labels = !view.labels; draw(); }, H: () => { view.labels = !view.labels; draw(); },
    t: () => toggleFilmstrip(), T: () => toggleFilmstrip(),
    '[': () => setEv(view.ev - .5), ']': () => setEv(view.ev + .5), Escape: () => { view.draft = null; view.markMode = false; renderBar(); renderSide(); draw(); }
  };
  if (map[k]) { event.preventDefault(); map[k](); }
}
function step(n) { stop(); go(view.frame + n); }
function go(i) { view.frame = i; saveView(); draw(); }
function fit() { view.zoom = 1; view.cx = view.cy = .5; draw(); }
function oneToOne() { const c = current(); const p = c && placementFor(c); if (!p) return; view.zoom = 1 / p.fit; draw(); }
function toggleMark() { view.markMode = !view.markMode; renderBar(); draw(); }
function flip() { if (view.mode !== 'flip') setMode('flip'); else { view.showA = !view.showA; draw(); } }
function setMode(m) { view.mode = m; saveView(); renderBar(); draw(); }
function cycleChannel() { const i = channels.findIndex(([k]) => k === view.channel); view.channel = channels[(i + 1) % channels.length][0]; saveView(); renderBar(); draw(); }
function setEv(v) { view.ev = clamp(Math.round(v * 2) / 2, -8, 8); saveView(); renderBar(); draw(); }

let raf = 0, clock = 0;
function stop() {
  view.playing = false;
  if (raf) { cancelAnimationFrame(raf); raf = 0; }
  updateTransport();
}
function togglePlay() {
  if (view.playing) return stop();
  const c = current(); if (!c) return;
  if (view.frame >= c.count - 1) view.frame = 0;
  view.playing = true;
  updateTransport();
  let last = performance.now();
  clock = tRel(c.m, view.frame);
  let isDrawing = false;
  const tick = async now => {
    if (!view.playing || !mounted) return;
    const cc = current();
    if (!cc) { stop(); return; }
    clock += (now - last) / 1000 * view.speed;
    last = now;
    let i = view.frame;
    while (i < cc.count - 1 && tRel(cc.m, i + 1) <= clock) i++;
    if (i >= cc.count - 1 && clock > tRel(cc.m, cc.count - 1) + frameStep(cc.m)) {
      i = 0;
      clock = tRel(cc.m, 0);
    }
    if (i !== view.frame && !isDrawing) {
      view.frame = i;
      isDrawing = true;
      try {
        await draw();
      } finally {
        isDrawing = false;
      }
    }
    if (view.playing && mounted) {
      raf = requestAnimationFrame(tick);
    }
  };
  raf = requestAnimationFrame(tick);
}

// ---------- UI ----------
function barHtml() {
  const opts = (role, selected) => `<option value="">—</option>` + sequences().map(s => `<option value="${s.id}" ${s.id === selected ? 'selected' : ''}>${esc(s.name)}</option>`).join('');
  return `<label title="Sequence A (Reference)">A <select id="insp-a">${opts('reference', view.aId)}</select></label>
  <label title="Sequence B (Render under review)">B <select id="insp-b">${opts('render', view.bId)}</select></label>
  <span class="sep"></span><div class="insp-seg">${modes.map(([k, l, tip]) => `<button type="button" class="${view.mode === k ? 'on' : ''}" data-insp="mode" data-v="${k}" title="${tip}">${icon(k, 14)} <span>${l}</span></button>`).join('')}</div>
  <span class="sep"></span><label class="${view.ev !== 0 ? 'warn' : ''}" title="Exposure. [ and ] to adjust, E to reset">EV <input id="insp-ev" type="range" min="-8" max="8" step="0.5" value="${view.ev}"><output>${view.ev > 0 ? '+' : ''}${view.ev}</output></label>
  <select id="insp-ch" class="${view.channel !== 'rgb' ? 'warn' : ''}" title="Display channel (C)">${channels.map(([k, l]) => `<option value="${k}" ${k === view.channel ? 'selected' : ''}>${l}</option>`).join('')}</select>
  <div class="insp-seg"><button type="button" class="${view.clip ? 'on clip' : ''}" data-insp="toggle-clip" title="Highlight clipped pixels (≥254)">${icon('clip', 14)} <span>Clip</span></button><button type="button" data-insp="fit" title="Fit to window (F)">${icon('fit', 14)} <span>Fit</span></button><button type="button" data-insp="1to1" title="1 image pixel = 1 screen pixel (Z)">${icon('1to1', 14)} <span>1:1</span></button></div>
  <span class="spacer"></span><button type="button" class="mark-btn ${view.markMode ? 'mark-on' : ''}" data-insp="mark" title="Drag ROI mark on frame (M)">${icon('mark', 14)} <span>Mark ROI</span></button>
  <button type="button" class="marks-toggle ${marksOpen ? 'on' : ''}" data-insp="toggle-marks" title="Show / hide marks panel (N)">${icon('task', 14)} <span>Marks</span> <b>${marks().filter(m => m.status !== 'accepted').length}</b></button>`;
}
function renderBar() { const el = mounted?.root.querySelector('.insp-bar'); if (el) el.innerHTML = barHtml(); updateHud(); }
// Short human title; falls back to the first clause of the description.
function markTitle(m) {
  if (m.title?.trim()) return m.title.trim();
  const first = m.text.split(/[.:\n—]/)[0].trim();
  return first.length > 48 ? first.slice(0, 46) + '…' : first || 'Untitled mark';
}
function markItem(m, n) {
  const s = entry(m.sequenceId), fixed = m.fixedSequenceId ? entry(m.fixedSequenceId) : null;
  const copyBtn = `<button type="button" class="copy-roi-btn" data-insp="copy-roi" data-id="${m.id}" title="Copy cropped image to clipboard (Ctrl+Shift+C)">${icon('copy', 12)} Copy image</button>`;
  const existingTask = (ctx.effect.tasks ?? []).find(t => t.title.includes(`Mark #${n}`) || t.acceptance?.includes(`Mark #${n}`));
  const taskBtn = existingTask
    ? `<span class="pill muted" title="Tracked as task in Work tab: ${esc(existingTask.title)}">${icon('task', 12)} Task</span>`
    : `<button type="button" data-insp="create-task" data-id="${m.id}" title="Convert this mark into a task in the Work tab">${icon('add', 12)} Task</button>`;
  const actions = m.status === 'open'
    ? `<button type="button" data-insp="fix" data-id="${m.id}">${icon('fix', 12)} Mark Fixed…</button><button type="button" data-insp="edit-mark" data-id="${m.id}">${icon('edit', 12)} Edit</button><button type="button" data-insp="del-mark" data-id="${m.id}">${icon('delete', 12)} Delete</button>${copyBtn}${taskBtn}`
    : m.status === 'fixed' ? `<button type="button" class="ok" data-insp="accept" data-id="${m.id}">${icon('accept', 12)} Accept</button><button type="button" data-insp="reopen" data-id="${m.id}">${icon('reopen', 12)} Needs Work</button>${copyBtn}${taskBtn}`
    : `<button type="button" data-insp="reopen" data-id="${m.id}">${icon('reopen', 12)} Reopen</button>${copyBtn}${taskBtn}`;
  const who = (m.author || '').replace(/\s*\(.*\)\s*$/, '') || 'Unknown';
  const when = m.createdAt ? new Date(m.createdAt).toLocaleDateString('en-US', { month: 'short', day: 'numeric' }) : '';
  return `<article class="insp-mark ${m.status} ${m.id === view.selected ? 'sel' : ''}" data-insp="goto" data-id="${m.id}">
    <header class="mark-title"><span class="mark-num">#${n}</span><strong>${esc(markTitle(m))}</strong><span class="st">${statusLabels[m.status]}</span></header>
    <div class="mark-meta"><span class="mono">f${m.frame} · ${fmt(m.t)}</span><span>${esc(s?.name || '?')}</span><span>${m.region ? 'ROI' : 'Whole frame'}</span><span title="${esc(m.author)}">by ${esc(who)}${when ? ` · ${when}` : ''}</span></div>
    <p class="mark-body" title="${esc(m.text)}">${esc(m.text)}</p>
    ${m.fixNote ? `<p class="fix">Fixed: ${esc(m.fixNote)}${fixed ? ` <span class="muted">→ ${esc(fixed.name)}</span>` : ''}</p>` : ''}
    ${m.reviewNote ? `<p class="muted">Review note: ${esc(m.reviewNote)}</p>` : ''}
    ${fixed && fixed.id !== s?.id && meta(fixed.id) ? `<div class="roi-pair"><figure><canvas data-roi="${m.id}" data-seq="${m.sequenceId}"></canvas><figcaption>Before · ${esc(s?.name || '')}</figcaption></figure><figure><canvas data-roi="${m.id}" data-seq="${fixed.id}"></canvas><figcaption>After · ${esc(fixed.name)}</figcaption></figure></div>
    <button type="button" class="compare" data-insp="compare" data-id="${m.id}">${icon('compare', 14)} Compare Before / After in viewer</button>` : ''}
    <div class="row">${actions}</div></article>`;
}
function sideHtml() {
  const list = marks().map((m, i) => [m, i + 1]).filter(([m]) => view.filter === 'all' || m.status === view.filter).sort((a, b) => a[0].t - b[0].t);
  const counts = { open: 0, fixed: 0, accepted: 0 }; marks().forEach(m => counts[m.status]++);
  const draft = view.draft && !mounted?.drag ? `<div class="insp-draft"><div class="muted">New Mark · ${esc(entry(view.draft.sequenceId)?.name)} · f${view.draft.frame}${view.draft.region ? ' · ROI' : ' · whole frame'}</div>
    <input id="insp-draft-title" type="text" maxlength="120" placeholder="Short title (e.g. Fan too narrow)">
    <textarea id="insp-draft-text" rows="3" maxlength="4000" placeholder="What do you see, and what needs fixing? (e.g. spark trail too short, extend 2x and tilt left)"></textarea>
    <div class="row"><button type="button" class="ok" data-insp="save-draft">${icon('accept', 14)} Save Mark</button><button type="button" data-insp="cancel-draft">${icon('close', 14)} Cancel</button></div></div>` : '';
  const seqs = sequences().map(s => { const m = meta(s.id); return `<li><span class="pill">${roleLabels[s.role]}</span> <strong>${esc(s.name)}</strong><div class="muted">${m ? `${m.frames.length} frames · ${m.width}×${m.height}` : 'loading…'} · onset ${s.onset.toFixed(3)}s${s.note ? ` · ${esc(s.note)}` : ''}</div><div class="row"><button type="button" data-insp="edit-seq" data-id="${s.id}">${icon('edit', 12)} Edit</button><button type="button" data-insp="del-seq" data-id="${s.id}">${icon('delete', 12)} Remove</button></div></li>`; }).join('');
  const tab = (k, l, n) => `<button type="button" class="${k} ${view.filter === k ? 'on' : ''}" data-insp="filter" data-v="${k}">${l}<b>${n}</b></button>`;
  return `<section class="insp-panel"><div class="mark-tabs">${tab('open', 'Needs Fix', counts.open)}${tab('fixed', 'In Review', counts.fixed)}${tab('accepted', 'Accepted', counts.accepted)}${tab('all', 'All', marks().length)}</div>
    ${draft}<button type="button" data-insp="note-frame">${icon('plus', 14)} Add whole-frame note</button>
    <div class="insp-marks">${list.map(([m, n]) => markItem(m, n)).join('') || '<p class="muted">No marks yet. Turn on Mark ROI (M) and drag a box on the frame.</p>'}</div></section>
    <details class="insp-panel" ${sequences().length ? '' : 'open'}><summary><h3>Frame Sequences (${sequences().length})</h3></summary><ul class="insp-seqs">${seqs || '<li class="muted">No sequences imported. Import Forge captures, PNG folder, or reference video.</li>'}</ul>
    <button type="button" class="button primary" data-insp="import">${icon('plus', 14)} Import Sequence</button></details>
    <details class="insp-panel"><summary><h3>Shortcuts</h3></summary><p class="muted keys"><kbd>←</kbd><kbd>→</kbd> frame · <kbd>Shift</kbd> ±10 · <kbd>Space</kbd> play · <kbd>Home</kbd><kbd>End</kbd><br>Scroll zoom · drag to pan · <kbd>F</kbd> fit · <kbd>Z</kbd> 1:1<br><kbd>1</kbd>–<kbd>4</kbd> view mode · <kbd>X</kbd> flip A/B · <kbd>C</kbd> channel<br><kbd>[</kbd><kbd>]</kbd> EV · <kbd>E</kbd> reset EV · <kbd>M</kbd> mark ROI · <kbd>H</kbd> toggle labels · <kbd>T</kbd> filmstrip<br><kbd>Ctrl+Shift+C</kbd> copy cropped ROI · <kbd>Esc</kbd> cancel</p></details>`;
}
function renderSide() { const el = mounted?.root.querySelector('.insp-side'); if (el) { el.innerHTML = sideHtml(); fillRois(el); } }
// Crop the marked region from the original and the fixed render at the same moment.
function fillRois(el) {
  for (const cv of el.querySelectorAll('canvas[data-roi]')) {
    const m = marks().find(x => x.id === cv.dataset.roi), s = entry(cv.dataset.seq); if (!m || !s || !meta(s.id)) continue;
    const i = s.id === m.sequenceId ? m.frame : nearest(s, m.t);
    loadRaw(s.id, i).then(raw => {
      const r = m.region || { x: 0, y: 0, w: 1, h: 1 }, pad = .15;
      const x0 = clamp(r.x - r.w * pad, 0, 1), y0 = clamp(r.y - r.h * pad, 0, 1), x1 = clamp(r.x + r.w * (1 + pad), 0, 1), y1 = clamp(r.y + r.h * (1 + pad), 0, 1);
      const src = processed(s.id, i, raw), sw = (x1 - x0) * raw.width, sh = (y1 - y0) * raw.height;
      cv.width = 300; cv.height = Math.max(40, Math.round(300 * sh / Math.max(1, sw)));
      const g = cv.getContext('2d'); g.imageSmoothingEnabled = sw < cv.width;
      g.drawImage(src, x0 * raw.width, y0 * raw.height, sw, sh, 0, 0, cv.width, cv.height);
    }).catch(() => {});
  }
}

function wrapText(g, text, maxWidth) {
  const paragraphs = String(text ?? '').split(/\r?\n/);
  const allLines = [];
  for (const para of paragraphs) {
    const words = para.split(/\s+/).filter(Boolean);
    if (!words.length) {
      allLines.push('');
      continue;
    }
    let cur = '';
    for (const w of words) {
      const test = cur ? cur + ' ' + w : w;
      if (g.measureText(test).width <= maxWidth) {
        cur = test;
      } else {
        if (cur) allLines.push(cur);
        if (g.measureText(w).width > maxWidth) {
          let piece = '';
          for (const char of w) {
            if (g.measureText(piece + char).width <= maxWidth) piece += char;
            else { allLines.push(piece); piece = char; }
          }
          cur = piece;
        } else {
          cur = w;
        }
      }
    }
    if (cur) allLines.push(cur);
  }
  return allLines;
}

async function copyMarkRoi(id) {
  const m = marks().find(x => x.id === id);
  if (!m) { ctx.toast('Mark not found', true); return; }
  const s = entry(m.sequenceId);
  if (!s) { ctx.toast('Corresponding sequence not found', true); return; }
  const n = marks().indexOf(m) + 1;
  try {
    ctx.toast('Extracting cropped image…');
    const raw = await loadRaw(s.id, m.frame);
    const r = m.region;
    let sx, sy, sw, sh, bx, by, bw, bh;
    if (r) {
      const pad = 0.12;
      const rw = r.w, rh = r.h;
      const x0 = clamp(r.x - rw * pad, 0, 1);
      const y0 = clamp(r.y - rh * pad, 0, 1);
      const x1 = clamp(r.x + rw * (1 + pad), 0, 1);
      const y1 = clamp(r.y + rh * (1 + pad), 0, 1);
      sx = Math.floor(x0 * raw.width);
      sy = Math.floor(y0 * raw.height);
      sw = Math.max(1, Math.ceil((x1 - x0) * raw.width));
      sh = Math.max(1, Math.ceil((y1 - y0) * raw.height));
      bx = Math.round((r.x - x0) * raw.width);
      by = Math.round((r.y - y0) * raw.height);
      bw = Math.round(r.w * raw.width);
      bh = Math.round(r.h * raw.height);
    } else {
      sx = 0; sy = 0; sw = raw.width; sh = raw.height;
      bx = 0; by = 0; bw = 0; bh = 0;
    }

    let scale = 1;
    if (sw > 1600) scale = 1600 / sw;
    else if (sw < 480) scale = Math.min(2.5, 480 / sw);

    const targetW = Math.max(320, Math.round(sw * scale));
    const targetH = Math.max(120, Math.round(sh * scale));

    // Measure wrapped text lines for dynamic banner height
    const dummyCv = document.createElement('canvas');
    const dummyG = dummyCv.getContext('2d');
    dummyG.font = '12px "Segoe UI", sans-serif';
    const noteLines = wrapText(dummyG, m.text || (r ? '' : 'Whole-frame note'), targetW - 24);
    const bannerH = Math.max(54, 28 + Math.max(1, noteLines.length) * 18 + 8);

    const cv = document.createElement('canvas');
    cv.width = targetW;
    cv.height = targetH + bannerH;
    const g = cv.getContext('2d');

    g.fillStyle = '#0d1012';
    g.fillRect(0, 0, targetW, targetH + bannerH);

    const srcImg = processed(s.id, m.frame, raw);
    g.imageSmoothingEnabled = scale !== 1;
    g.drawImage(srcImg, sx, sy, sw, sh, 0, 0, targetW, targetH);

    if (r) {
      const lw = Math.max(2, Math.round(2.5 * scale));
      g.lineWidth = lw;
      g.strokeStyle = statusColors[m.status] || '#f39c12';
      g.strokeRect(bx * scale, by * scale, bw * scale, bh * scale);
      g.font = 'bold 12px "Segoe UI", sans-serif';
      g.fillStyle = statusColors[m.status] || '#f39c12';
      g.fillText(`#${n}`, bx * scale + 4, Math.max(14, by * scale - 4));
    }

    // Caption banner at bottom
    g.fillStyle = '#14181c';
    g.fillRect(0, targetH, targetW, bannerH);
    g.fillStyle = '#2d3741';
    g.fillRect(0, targetH, targetW, 1);

    // Line 1: Badge + metadata
    g.font = 'bold 12px "Segoe UI", sans-serif';
    g.fillStyle = statusColors[m.status] || '#f39c12';
    const badge = `#${n} [${statusLabels[m.status] || m.status}]`;
    g.fillText(badge, 12, targetH + 18);
    const badgeW = g.measureText(badge).width;

    g.font = '11px Consolas, monospace';
    g.fillStyle = '#8e989f';
    g.fillText(` · f${m.frame} · ${fmt(m.t)} · ${s.name}`, 12 + badgeW, targetH + 18);

    // Line 2+: Multi-line Wrapped Note (no truncation)
    g.font = '12px "Segoe UI", sans-serif';
    g.fillStyle = '#e8eff1';
    for (let li = 0; li < noteLines.length; li++) {
      g.fillText(noteLines[li], 12, targetH + 36 + li * 18);
    }

    cv.toBlob(async blob => {
      if (!blob) { ctx.toast('Could not create cropped image', true); return; }
      let copied = false;
      const textData = `#${n} [${statusLabels[m.status] || m.status}] · f${m.frame} · ${fmt(m.t)} · ${s.name}\n${m.text || ''}`;
      try {
        if (navigator.clipboard?.write && window.ClipboardItem) {
          try {
            await navigator.clipboard.write([
              new ClipboardItem({
                'image/png': blob,
                'text/plain': new Blob([textData], { type: 'text/plain' })
              })
            ]);
            copied = true;
          } catch {
            await navigator.clipboard.write([new ClipboardItem({ 'image/png': blob })]);
            copied = true;
          }
          ctx.toast('Copied cropped image to clipboard (with note text)');
        }
      } catch {
        copied = false;
      }
      if (!copied) {
        const url = URL.createObjectURL(blob);
        const a = document.createElement('a');
        a.href = url;
        a.download = `mark-${n}-f${m.frame}.png`;
        document.body.appendChild(a);
        a.click();
        a.remove();
        setTimeout(() => URL.revokeObjectURL(url), 2000);
        ctx.toast('Downloaded cropped image (clipboard blocked)');
      }
    }, 'image/png');
  } catch (err) {
    ctx.toast(err.message, true);
  }
}

// ---------- filmstrip ----------
let filmstripMasterId = null;
let filmstripCount = 0;

function renderFilmstrip() {
  const el = mounted?.root.querySelector('#insp-filmstrip');
  if (!el || !view.filmstrip) return;
  const c = current();
  if (!c || !c.m) {
    el.innerHTML = '<span class="muted" style="padding: 0 12px; font-size: 11px;">No frame sequence for filmstrip</span>';
    filmstripMasterId = null;
    return;
  }
  const m = c.m;
  const mMeta = meta(m.id);
  if (!mMeta || !mMeta.frames.length) {
    el.innerHTML = '<span class="muted" style="padding: 0 12px; font-size: 11px;">Loading frames…</span>';
    filmstripMasterId = null;
    return;
  }
  if (filmstripMasterId === m.id && filmstripCount === mMeta.frames.length) {
    updateFilmstripActive();
    return;
  }
  filmstripMasterId = m.id;
  filmstripCount = mMeta.frames.length;

  const marksByFrame = new Map();
  for (const mk of marks()) {
    if (view.filter !== 'all' && mk.status !== view.filter) continue;
    const fi = nearest(m, mk.t);
    if (!marksByFrame.has(fi)) marksByFrame.set(fi, []);
    marksByFrame.get(fi).push(mk);
  }

  const items = [];
  for (let i = 0; i < mMeta.frames.length; i++) {
    const frameMarks = marksByFrame.get(i) || [];
    const dots = frameMarks.length ? `<span class="filmstrip-dots">${frameMarks.slice(0, 3).map(mk => `<span class="filmstrip-dot" style="background:${statusColors[mk.status] || '#f39c12'}" title="${esc(mk.text)}"></span>`).join('')}</span>` : '';
    items.push(`<div class="filmstrip-thumb${i === view.frame ? ' active' : ''}" data-frame="${i}" title="Frame ${i} · ${fmt(tRel(m, i))}"><img src="${frameUrl(m.id, i)}" loading="lazy" alt="f${i}" draggable="false"><span class="filmstrip-num">${i}</span>${dots}</div>`);
  }
  el.innerHTML = items.join('');
  updateFilmstripActive(true);
}

function updateFilmstripActive(forceScroll = false) {
  const el = mounted?.root.querySelector('#insp-filmstrip');
  if (!el || !view.filmstrip) return;
  const prev = el.querySelector('.filmstrip-thumb.active');
  const cur = el.querySelector(`.filmstrip-thumb[data-frame="${view.frame}"]`);
  if (prev === cur && !forceScroll) return;
  if (prev) prev.classList.remove('active');
  if (cur) {
    cur.classList.add('active');
    if (!view.playing || forceScroll) {
      cur.scrollIntoView({ block: 'nearest', inline: 'nearest', behavior: 'auto' });
    }
  }
}

function toggleFilmstrip() {
  view.filmstrip = !view.filmstrip;
  try { localStorage.setItem('review-lab-filmstrip', String(view.filmstrip)); } catch {}
  const el = mounted?.root.querySelector('#insp-filmstrip');
  const btn = mounted?.root.querySelector('[data-insp=toggle-filmstrip]');
  if (el) el.classList.toggle('hidden', !view.filmstrip);
  if (btn) btn.classList.toggle('on', view.filmstrip);
  if (view.filmstrip) { filmstripMasterId = null; renderFilmstrip(); }
}

function gotoMark(id) {
  const m = marks().find(x => x.id === id); if (!m) return;
  if (!marksOpen) setMarksOpen(true);
  view.selected = m.id; const s = entry(m.sequenceId);
  if (s.role === 'render') view.bId = s.id; else if (!view.aId || entry(view.aId)?.role === 'reference') view.aId = s.id;
  const c = current(); if (c) view.frame = c.m.id === s.id ? m.frame : nearest(c.m, m.t);
  if (m.region) { view.zoom = clamp(.6 / Math.max(m.region.w, m.region.h), 1, 12); view.cx = m.region.x + m.region.w / 2; view.cy = m.region.y + m.region.h / 2; }
  saveView(); renderBar(); renderSide(); draw();
}
async function commitEffect(change) { await ctx.commit(data => change(data.effects.find(e => e.id === ctx.effect.id))); }
const author = () => localStorage.getItem('review-lab-author') || 'User';

async function onClick(event) {
  const thumb = event.target.closest('.filmstrip-thumb');
  if (thumb && mounted?.root.contains(thumb)) {
    const f = Number(thumb.dataset.frame);
    if (!Number.isNaN(f)) { stop(); go(f); }
    return;
  }
  const el = event.target.closest('[data-insp]'); if (!el || !mounted?.root.contains(el)) return;
  const a = el.dataset.insp, id = el.dataset.id;
  try {
    if (a === 'mode') setMode(el.dataset.v);
    else if (a === 'toggle-marks') setMarksOpen(!marksOpen);
    else if (a === 'copy-roi') await copyMarkRoi(id);
    else if (a === 'toggle-filmstrip') toggleFilmstrip();
    else if (a === 'filter') { view.filter = el.dataset.v; saveView(); renderSide(); filmstripMasterId = null; renderFilmstrip(); draw(); }
    else if (a === 'reset-ev') setEv(0);
    else if (a === 'reset-ch') { view.channel = 'rgb'; saveView(); renderBar(); draw(); }
    else if (a === 'reset-clip' || a === 'toggle-clip') { view.clip = a === 'toggle-clip' ? !view.clip : false; saveView(); renderBar(); draw(); }
    else if (a === 'compare') {
      const m = marks().find(x => x.id === id); if (!m?.fixedSequenceId) return;
      view.aId = m.sequenceId; view.bId = m.fixedSequenceId; view.mode = 'side'; view.selected = m.id;
      const c = current(); if (c) view.frame = nearest(c.m, m.t);
      if (m.region) { view.zoom = clamp(.6 / Math.max(m.region.w, m.region.h), 1, 12); view.cx = m.region.x + m.region.w / 2; view.cy = m.region.y + m.region.h / 2; }
      saveView(); renderBar(); renderSide(); draw();
    }
    else if (a === 'fit') fit();
    else if (a === '1to1') oneToOne();
    else if (a === 'mark') toggleMark();
    else if (a === 'play') togglePlay();
    else if (a === 'prev') step(-1);
    else if (a === 'next') step(1);
    else if (a === 'first') { stop(); go(0); }
    else if (a === 'last') { stop(); go((current()?.count ?? 1) - 1); }
    else if (a === 'onset-a' || a === 'onset-b') {
      const c = current(); const s = a === 'onset-a' ? c?.a : c?.b; if (!s) throw new Error('No frame sequence selected');
      const i = a === 'onset-a' ? c.ai : c.bi; const t = meta(s.id).frames[i].t;
      await commitEffect(e => { e.sequences.find(x => x.id === s.id).onset = t; });
      if (s === c.m) view.frame = i;
    }
    else if (a === 'goto') { if (!event.target.closest('button')) gotoMark(id); }
    else if (a === 'note-frame') {
      const c = current(); if (!c) throw new Error('No frame sequence selected');
      const s = c.b || c.a; view.draft = { sequenceId: s.id, frame: s === c.b ? c.bi : c.ai, region: null }; renderSide();
      mounted.root.querySelector('#insp-draft-text')?.focus();
    }
    else if (a === 'cancel-draft') { view.draft = null; view.markMode = false; renderBar(); renderSide(); draw(); }
    else if (a === 'save-draft') {
      const text = mounted.root.querySelector('#insp-draft-text').value.trim(); if (!text) throw new Error('Please enter mark description');
      const d = view.draft; const s = entry(d.sequenceId); const now = new Date().toISOString();
      const title = mounted.root.querySelector('#insp-draft-title')?.value.trim() || '';
      const mark = { id: crypto.randomUUID(), sequenceId: d.sequenceId, frame: d.frame, t: tRel(s, d.frame), region: d.region ?? null, title, text, author: author(), status: 'open', fixNote: '', fixedSequenceId: null, reviewNote: '', createdAt: now, updatedAt: now };
      view.draft = null; view.selected = mark.id; view.markMode = false;
      await commitEffect(e => { (e.marks ??= []).push(mark); });
    }
    else if (a === 'del-mark') { if (confirm('Delete this mark?')) await commitEffect(e => { e.marks = e.marks.filter(m => m.id !== id); }); }
    else if (a === 'edit-mark') {
      const m = marks().find(x => x.id === id);
      ctx.showForm('Edit Mark', '', [ctx.f('title', 'Title', 'text', { wide: true }), ctx.f('text', 'Description', 'textarea', { required: true, wide: true })], { ...m, title: m.title ?? '' }, async v => commitEffect(e => { Object.assign(e.marks.find(x => x.id === id), { title: v.title.trim(), text: v.text.trim(), updatedAt: new Date().toISOString() }); }));
    }
    else if (a === 'create-task') {
      const m = marks().find(x => x.id === id); if (!m) return;
      const s = entry(m.sequenceId);
      const n = marks().indexOf(m) + 1;
      const layers = ctx.effect.layers ?? [];
      ctx.showForm('Create Task from Mark', 'Convert this visual mark into a trackable work task in the Work tab.',
        [
          ctx.f('title', 'Task title', 'text', { required: true, wide: true }),
          ctx.f('owner', 'Assignee / Artist', 'text'),
          ctx.f('layerId', 'Visual layer', 'select', { options: [['', 'None / Whole effect'], ...layers.map(l => [l.id, l.name])] }),
          ctx.f('acceptance', 'Acceptance criteria', 'textarea', { wide: true })
        ],
        {
          title: `Fix Mark #${n}: ${m.text.slice(0, 60)}`,
          owner: m.author || '',
          layerId: layers[0]?.id || '',
          acceptance: `Resolve visual defect at f${m.frame} (${fmt(m.t)}) on sequence "${s?.name || ''}":\n${m.text}`
        },
        async v => {
          if (!v.title.trim()) throw new Error('Task title required');
          await ctx.commit(ws => {
            const e = ws.effects.find(x => x.id === ctx.effect.id);
            (e.tasks ??= []).push({
              id: crypto.randomUUID(),
              title: v.title.trim(),
              owner: v.owner.trim(),
              status: 'planned',
              layerId: v.layerId || null,
              versionId: null,
              dependencyId: null,
              acceptance: v.acceptance.trim(),
              blocker: '',
              evidence: '',
              noteId: null
            });
          });
          ctx.toast(`Created task for Mark #${n} in Work tab`);
        }
      );
    }
    else if (a === 'fix') {
      const m = marks().find(x => x.id === id);
      const origSeq = sequences().find(s => s.id === m?.sequenceId);
      const renders = sequences().filter(s => s.role === 'render');
      const otherRenders = renders.filter(s => s.id !== m?.sequenceId);

      const renderOptions = otherRenders.length === 0
        ? [
            ['', 'No render available for verification (import a new render first)'],
            ...renders.map(s => [s.id, s.id === m?.sequenceId ? `${s.name} (original with error)` : s.name])
          ]
        : [
            ['', '— Select verification render —'],
            ...renders.map(s => [s.id, s.id === m?.sequenceId ? `${s.name} (original with error)` : s.name])
          ];

      const helpText = otherRenders.length === 0
        ? 'No fixed render found yet. Import a new render sequence before verification, or leave blank until ready.'
        : (origSeq
            ? `Original sequence with error is "${origSeq.name}". Select the newly fixed render sequence to compare before/after.`
            : 'Select the newly fixed render sequence to compare before/after.');

      const defaultFixedSeq = (view.bId && view.bId !== m?.sequenceId)
        ? view.bId
        : (otherRenders[0]?.id || '');

      ctx.showForm('Record Fix', 'Document changes made and select the fixed render sequence for verification.',
        [
          ctx.f('fixNote', 'Changes made', 'textarea', { required: true, wide: true }),
          ctx.f('fixedSequenceId', 'Verification render', 'select', {
            options: renderOptions,
            help: helpText
          })
        ],
        { fixedSequenceId: defaultFixedSeq },
        async v => {
          if (v.fixedSequenceId && v.fixedSequenceId === m?.sequenceId) {
            const confirmed = confirm(`Warning: Verification render is identical to the original sequence with error ("${origSeq?.name || 'original'}")!\n\n"Before / After" comparison will compare two identical images. Are you sure you want to proceed?`);
            if (!confirmed) return;
          }
          await commitEffect(e => {
            Object.assign(e.marks.find(x => x.id === id), {
              status: 'fixed',
              fixNote: v.fixNote.trim(),
              fixedSequenceId: v.fixedSequenceId || null,
              updatedAt: new Date().toISOString()
            });
          });
        }
      );
    }
    else if (a === 'accept') await commitEffect(e => { Object.assign(e.marks.find(x => x.id === id), { status: 'accepted', updatedAt: new Date().toISOString() }); });
    else if (a === 'reopen') {
      ctx.showForm('Reopen — Needs Work', 'Explain what still needs fixing so the artist/agent knows what to adjust.', [ctx.f('reviewNote', 'Review note', 'textarea', { wide: true })], {},
        async v => commitEffect(e => { Object.assign(e.marks.find(x => x.id === id), { status: 'open', reviewNote: v.reviewNote.trim(), updatedAt: new Date().toISOString() }); }));
    }
    else if (a === 'import') importForm();
    else if (a === 'edit-seq') {
      const s = entry(id);
      ctx.showForm('Edit Sequence', 'Onset is the timestamp (seconds) considered 0 when aligning two sequences. Use "Onset A/B" button to set quickly.',
        [ctx.f('name', 'Name', 'text', { required: true }), ctx.f('role', 'Role', 'select', { options: [['reference', 'Reference'], ['render', 'Render']] }), ctx.f('onset', 'Onset (seconds)', 'number'), ctx.f('note', 'Note (camera, changes…)', 'textarea', { wide: true })],
        s, async v => commitEffect(e => { Object.assign(e.sequences.find(x => x.id === id), { name: v.name.trim(), role: v.role, onset: Number(v.onset) || 0, note: v.note.trim() }); }));
    }
    else if (a === 'del-seq') {
      const used = marks().filter(m => m.sequenceId === id || m.fixedSequenceId === id).length;
      if (used) throw new Error(`This sequence has ${used} associated marks. Delete or reassign marks first, or use Archive.`);
      if (confirm('Remove sequence from effect? Frame files remain in Lab storage until archived.')) await commitEffect(e => { e.sequences = e.sequences.filter(s => s.id !== id); });
    }
    else if (a === 'archive') archiveForm();
  } catch (e) { ctx.toast(e.message, true); }
}
function onChange(event) {
  const t = event.target; if (!mounted?.root.contains(t)) return;
  if (t.id === 'insp-a') { view.aId = t.value; saveView(); filmstripMasterId = null; renderFilmstrip(); draw(); }
  else if (t.id === 'insp-b') { const c = current(); const keep = c?.t; view.bId = t.value; const n = current(); if (n && keep !== undefined) view.frame = nearest(n.m, keep); saveView(); filmstripMasterId = null; renderFilmstrip(); draw(); }
  else if (t.id === 'insp-ch') { view.channel = t.value; saveView(); draw(); }
  else if (t.id === 'insp-clip') { view.clip = t.checked; saveView(); draw(); }
  else if (t.id === 'insp-filter') { view.filter = t.value; saveView(); renderSide(); filmstripMasterId = null; renderFilmstrip(); draw(); }
  else if (t.id === 'insp-speed') { view.speed = Number(t.value); }
  if (t.tagName === 'SELECT' || t.type === 'checkbox') t.blur();
}
function onInput(event) { if (event.target.id === 'insp-ev') setEv(Number(event.target.value)); }

function importForm() {
  ctx.showForm('Import Frame Sequence', 'Local filesystem path within project directory. One PNG folder per line; Forge capture folders read frame times from sequence_manifest.json automatically. Or a single video file (MP4, MOV, WebM…): requires ffmpeg. Frames are copied into Lab storage; original files are untouched.',
    [ctx.f('name', 'Name (e.g. v3 · 60fps)', 'text', { required: true }), ctx.f('role', 'Role', 'select', { options: [['render', 'Render'], ['reference', 'Reference']] }),
     ctx.f('paths', 'Folder or video path', 'textarea', { required: true, wide: true }), ctx.f('fps', 'FPS (for plain PNG folders only)', 'number'),
     ctx.f('note', 'Note (camera, changes vs previous…)', 'textarea', { wide: true })],
    { role: sequences().some(s => s.role === 'reference') ? 'render' : 'reference', fps: 60 },
    async v => {
      const paths = v.paths.split(/\r?\n/).map(p => p.trim().replace(/^"|"$/g, '')).filter(Boolean);
      const video = paths.length === 1 && /\.(mp4|mov|webm|mkv|avi|m4v)$/i.test(paths[0]);
      ctx.toast('Importing frames… (video import may take a few moments)');
      const metaNew = await ctx.api('/api/sequences/import', { method: 'POST', body: JSON.stringify(video ? { name: v.name, video: paths[0] } : { name: v.name, folders: paths, fps: Number(v.fps) || 0 }) });
      metas.set(metaNew.id, metaNew);
      if (v.role === 'reference') view.aId = metaNew.id; else view.bId = metaNew.id;
      saveView();
      await commitEffect(e => { (e.sequences ??= []).push({ id: metaNew.id, name: v.name.trim(), role: v.role, onset: 0, note: v.note.trim() }); e.marks ??= []; });
      ctx.toast(`Imported ${metaNew.frames.length} frames (${metaNew.width}×${metaNew.height})`);
    });
}
function archiveForm() {
  const e = ctx.effect;
  ctx.showForm('Archive & Finalize Effect', `Package and archive "${e.name}" from Review Lab to begin another effect. Archives contain all notes, marks, and verification states, stored in the Lab archives folder. Unreal assets and source files remain untouched.`,
    [ctx.f('mode', 'Frames to retain', 'select', { options: [['marked', 'Marked frames + final render only (compact)'], ['all', 'Keep all frame sequences']] }),
     ctx.f('confirm', `Type the exact effect name to confirm: ${e.name}`, 'text', { required: true, wide: true })],
    { mode: 'marked' },
    async v => {
      if (v.confirm.trim() !== e.name.trim()) throw new Error('Confirmation name does not match.');
      const result = await ctx.api('/api/archive', { method: 'POST', body: JSON.stringify({ revision: ctx.revision(), effectId: e.id, mode: v.mode }) });
      for (const s of e.sequences ?? []) metas.delete(s.id);
      ctx.replaceState(result.state);
      ctx.toast(`Archived at ${result.archivePath}`);
    });
}

export function inspectorArchive() { if (mounted) archiveForm(); }
export function inspectorView() {
  return `<div class="insp${marksOpen ? '' : ' marks-closed'}"><div class="insp-main"><div class="insp-bar"></div>
    <div class="insp-stage"><canvas id="insp-canvas"></canvas><div class="insp-hud" id="insp-hud"></div><div class="insp-readout mono" id="insp-readout"></div></div>
    <canvas id="insp-timeline" class="insp-timeline"></canvas>
    <div id="insp-filmstrip" class="insp-filmstrip ${view.filmstrip ? '' : 'hidden'}"></div>
    <div class="insp-transport">
      <button type="button" data-insp="first" title="First Frame (Home)" aria-label="First Frame">${icon('first', 16)}</button>
      <button type="button" data-insp="prev" title="Previous Frame (←)" aria-label="Previous Frame">${icon('prev', 16)}</button>
      <button type="button" data-insp="play" title="${view.playing ? 'Pause (Space)' : 'Play (Space)'}" aria-label="${view.playing ? 'Pause' : 'Play'}">${icon(view.playing ? 'pause' : 'play', 16)}</button>
      <button type="button" data-insp="next" title="Next Frame (→)" aria-label="Next Frame">${icon('next', 16)}</button>
      <button type="button" data-insp="last" title="Last Frame (End)" aria-label="Last Frame">${icon('last', 16)}</button>
      <button type="button" class="${view.filmstrip ? 'on' : ''}" data-insp="toggle-filmstrip" title="Toggle Filmstrip (T)" aria-label="Filmstrip">${icon('filmstrip', 16)}</button>
      <label title="Playback speed"><select id="insp-speed">${[1, .5, .25, .1].map(s => `<option value="${s}" ${view.speed === s ? 'selected' : ''}>${s}×</option>`).join('')}</select></label>
      <span id="insp-frame" class="mono"></span><span class="spacer"></span>
      <button type="button" data-insp="onset-a" title="Set current frame A as onset 0">${icon('onset', 14)} <span>Onset A</span></button>
      <button type="button" data-insp="onset-b" title="Set current frame B as onset 0">${icon('onset', 14)} <span>Onset B</span></button>
    </div></div>
    <aside class="insp-side"></aside></div>`;
}

export function mountInspector(root, context) {
  unmountInspector();
  ctx = context;
  if (view.key !== ctx.effect.id) { stop(); loadView(ctx.effect); }
  const el = root.querySelector('.insp');
  mounted = { root: el, canvas: el.querySelector('#insp-canvas'), timeline: el.querySelector('#insp-timeline'), readout: el.querySelector('#insp-readout'), drag: null };
  const c = mounted.canvas, tl = mounted.timeline, fs = el.querySelector('#insp-filmstrip');
  const onFsWheel = e => {
    if (Math.abs(e.deltaY) > Math.abs(e.deltaX)) {
      e.preventDefault();
      fs.scrollLeft += e.deltaY;
    }
  };
  if (fs) fs.addEventListener('wheel', onFsWheel, { passive: false });
  const scrub = event => { const x = mounted.tlX; if (!x) return; const rect = tl.getBoundingClientRect(); const px = (event.clientX - rect.left) * (window.devicePixelRatio || 1); stop(); go(clamp(Math.round((px - x.pad) / x.gap), 0, x.count - 1)); };
  const dotAt = event => {
    const x = mounted.tlX, cc = current(); if (!x || !cc) return null;
    const rect = tl.getBoundingClientRect(), dpr = window.devicePixelRatio || 1, px = (event.clientX - rect.left) * dpr, py = (event.clientY - rect.top) * dpr;
    if (py > 30 * dpr) return null;
    return marks().filter(m => view.filter === 'all' || m.status === view.filter).find(m => Math.abs(x.pad + nearest(cc.m, m.t) * x.gap - px) <= 8 * dpr) || null;
  };
  const listeners = [
    [c, 'wheel', onWheel, { passive: false }], [c, 'pointerdown', onDown], [c, 'pointermove', onMove], [c, 'pointerup', onUp], [c, 'pointerleave', () => { hover = null; updateReadout(); }],
    [tl, 'pointerdown', e => { const m = dotAt(e); if (m) { gotoMark(m.id); return; } tl.setPointerCapture(e.pointerId); mounted.scrubbing = true; scrub(e); }],
    [tl, 'pointermove', e => { tl.title = dotAt(e)?.text ?? ''; }], [tl, 'pointermove', e => { if (mounted.scrubbing) scrub(e); }], [tl, 'pointerup', () => { mounted.scrubbing = false; }],
    [el, 'click', onClick], [el, 'change', onChange], [el, 'input', onInput], [document, 'keydown', onKey], [window, 'resize', () => draw()]
  ];
  for (const [t, ev, fn, opt] of listeners) t.addEventListener(ev, fn, opt);
  mounted.dispose = () => {
    for (const [t, ev, fn, opt] of listeners) t.removeEventListener(ev, fn, opt);
    if (fs) fs.removeEventListener('wheel', onFsWheel);
  };
  renderBar(); renderSide();
  ensureMetas().then(() => { if (!mounted) return; renderBar(); renderSide(); filmstripMasterId = null; renderFilmstrip(); draw(); });
  draw();
}
export function unmountInspector() { if (!mounted) return; view.playing = false; if (raf) { cancelAnimationFrame(raf); raf = 0; } mounted.dispose(); mounted = null; }
