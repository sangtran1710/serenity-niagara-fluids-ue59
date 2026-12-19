// Frame sequences: ordered PNG frames copied into the Lab data folder.
// Frame times come from a Forge capture manifest, a video's frame rate, or a
// reviewer-entered FPS. Source folders are read, never modified.
import { promises as fs } from 'node:fs';
import path from 'node:path';
import { execFile } from 'node:child_process';
import { randomUUID } from 'node:crypto';

const PNG = Buffer.from([137, 80, 78, 71, 13, 10, 26, 10]);
export const maxFrames = 2000;
const fail = (status, message) => { throw Object.assign(new Error(message), { status }); };

export function pngSize(buffer) {
  if (buffer.length < 24 || !buffer.subarray(0, 8).equals(PNG) || buffer.toString('latin1', 12, 16) !== 'IHDR') return null;
  return { width: buffer.readUInt32BE(16), height: buffer.readUInt32BE(20) };
}

// Paths must resolve (after symlinks) inside one of the allowed roots.
export async function containedPath(candidate, roots) {
  if (typeof candidate !== 'string' || !candidate.trim() || candidate.length > 1000) fail(400, 'Path required');
  let real;
  try { real = await fs.realpath(path.resolve(candidate.trim())); } catch { fail(404, `Path not found: ${candidate}`); }
  const inside = (await Promise.all(roots.map(r => fs.realpath(r).catch(() => null))))
    .some(root => root && (real === root || real.toLowerCase().startsWith(root.toLowerCase() + path.sep)));
  if (!inside) fail(403, 'Path is outside the allowed import roots');
  return real;
}

async function readHead(file) {
  const handle = await fs.open(file, 'r');
  try { const b = Buffer.alloc(32); await handle.read(b, 0, 32, 0); return b; } finally { await handle.close(); }
}

// Collect frames from folders. A Forge capture folder supplies simulation_age per file.
async function collectFolder(folder, fps) {
  const names = (await fs.readdir(folder)).filter(n => n.toLowerCase().endsWith('.png'));
  const manifestPath = path.join(folder, 'sequence_manifest.json');
  let ages = null;
  try {
    const manifest = JSON.parse(await fs.readFile(manifestPath, 'utf8'));
    if (Array.isArray(manifest.frames)) {
      ages = new Map();
      for (const f of manifest.frames) if (typeof f.file_path === 'string' && Number.isFinite(f.simulation_age)) ages.set(path.basename(f.file_path).toLowerCase(), f.simulation_age);
    }
  } catch { /* plain folder */ }
  names.sort((a, b) => a.localeCompare(b, undefined, { numeric: true }));
  if (!ages && !(fps > 0)) fail(400, `FPS required for folder without Forge manifest: ${folder}`);
  return names.map((name, i) => {
    const t = ages ? ages.get(name.toLowerCase()) : i / fps;
    if (!Number.isFinite(t)) fail(400, `Forge manifest has no time for ${name}`);
    return { src: path.join(folder, name), t };
  });
}

export async function importFolders({ folders, fps, dest }) {
  let frames = [];
  for (const folder of folders) frames.push(...await collectFolder(folder, fps));
  frames.sort((a, b) => a.t - b.t);
  frames = frames.filter((f, i) => i === 0 || Math.abs(f.t - frames[i - 1].t) > 1e-6);
  if (!frames.length) fail(400, 'No PNG frames found');
  if (frames.length > maxFrames) fail(413, `More than ${maxFrames} frames`);
  let size = null;
  await fs.mkdir(dest, { recursive: true });
  const out = [];
  for (const [i, f] of frames.entries()) {
    const head = await readHead(f.src); const s = pngSize(head);
    if (!s) fail(415, `Not a PNG file: ${f.src}`);
    if (size && (s.width !== size.width || s.height !== size.height)) fail(400, `Frame size differs: ${f.src}`);
    size = s;
    const file = String(i).padStart(6, '0') + '.png';
    await fs.copyFile(f.src, path.join(dest, file));
    out.push({ file, t: f.t });
  }
  return { frames: out, ...size };
}

const run = (file, args, timeout = 300000) => new Promise((resolve, reject) =>
  execFile(file, args, { timeout, windowsHide: true, maxBuffer: 8 * 1024 * 1024 }, (err, stdout, stderr) => err ? reject(Object.assign(err, { stderr })) : resolve({ stdout, stderr })));

export async function importVideo({ file, dest, startSeconds = 0, durationSeconds = 0, ffmpeg = 'ffmpeg', ffprobe = 'ffprobe' }) {
  let probe;
  try { probe = JSON.parse((await run(ffprobe, ['-v', 'error', '-select_streams', 'v:0', '-show_entries', 'stream=r_frame_rate,width,height', '-of', 'json', file], 60000)).stdout); }
  catch (e) { fail(e.code === 'ENOENT' ? 501 : 400, e.code === 'ENOENT' ? 'ffmpeg/ffprobe not found. Install ffmpeg or set REVIEW_LAB_FFMPEG.' : 'Could not read video stream'); }
  const stream = probe.streams?.[0]; const [num, den] = String(stream?.r_frame_rate || '').split('/').map(Number);
  const fps = num / (den || 1);
  if (!(fps > 0 && fps <= 1000)) fail(400, 'Video frame rate unavailable');
  await fs.mkdir(dest, { recursive: true });
  const args = ['-v', 'error', '-nostdin'];
  if (startSeconds > 0) args.push('-ss', String(startSeconds));
  args.push('-i', file);
  if (durationSeconds > 0) args.push('-t', String(durationSeconds));
  args.push('-fps_mode', 'passthrough', '-frames:v', String(maxFrames), '-start_number', '0', path.join(dest, '%06d.png'));
  try { await run(ffmpeg, args); } catch (e) { fail(400, `ffmpeg failed: ${String(e.stderr || e.message).slice(0, 400)}`); }
  const names = (await fs.readdir(dest)).filter(n => /^\d{6}\.png$/.test(n)).sort();
  if (!names.length) fail(400, 'No frames decoded');
  const size = pngSize(await readHead(path.join(dest, names[0])));
  return { frames: names.map((name, i) => ({ file: name, t: startSeconds + i / fps })), fps, ...size };
}

export function newSequenceId() { return randomUUID(); }
