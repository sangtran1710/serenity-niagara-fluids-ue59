import test from 'node:test';
import assert from 'node:assert/strict';
import { promises as fs } from 'node:fs';
import path from 'node:path';
import os from 'node:os';
import { createLabServer } from '../server.mjs';
import { blankEffect, validateWorkspace } from '../lib/model.mjs';

const png = Buffer.from('iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAQAAAC1HAwCAAAAC0lEQVR42mP8/x8AAwMCAO+aD1sAAAAASUVORK5CYII=', 'base64');
async function fixture(t) {
  const base = await fs.mkdtemp(path.join(os.tmpdir(), 'forge-review-seq-'));
  const project = path.join(base, 'project'); const data = path.join(base, 'data');
  await fs.mkdir(project, { recursive: true });
  const server = await createLabServer({ dataRoot: data, importRoots: [project] });
  await new Promise(resolve => server.listen(0, '127.0.0.1', resolve));
  const url = `http://127.0.0.1:${server.address().port}`;
  const config = await (await fetch(url + '/api/config')).json();
  t.after(async () => { await new Promise(resolve => server.close(resolve)); await fs.rm(base, { recursive: true, force: true }); });
  const post = (p, body) => fetch(url + p, { method: 'POST', headers: { 'Content-Type': 'application/json', 'X-Review-Token': config.token }, body: JSON.stringify(body) });
  const folder = async (name, files, manifest) => {
    const dir = path.join(project, name); await fs.mkdir(dir, { recursive: true });
    for (const f of files) await fs.writeFile(path.join(dir, f), png);
    if (manifest) await fs.writeFile(path.join(dir, 'sequence_manifest.json'), JSON.stringify({ frames: manifest.map(([f, age]) => ({ file_path: `X:/somewhere/${f}`, simulation_age: age })) }));
    return dir;
  };
  return { base, project, data, url, post, folder };
}
async function addEffect(url, post, sequences, marks = []) {
  const ws = await (await fetch(url + '/api/workspace')).json();
  const e = blankEffect('Spark test'); e.sequences = sequences; e.marks = marks;
  ws.data.effects.push(e);
  return { response: await post('/api/workspace', { revision: ws.revision, data: ws.data }), effect: e };
}
const mark = (sequenceId, frame, extra = {}) => ({ id: crypto.randomUUID(), sequenceId, frame, t: frame / 60, region: { x: .1, y: .1, w: .2, h: .2 }, text: 'Fan too narrow', author: 'User', status: 'open', fixNote: '', fixedSequenceId: null, reviewNote: '', createdAt: '', updatedAt: '', ...extra });

test('plain PNG folder needs FPS and imports in natural order', async t => {
  const { url, post, folder } = await fixture(t);
  const dir = await folder('plain', ['f10.png', 'f2.png', 'f1.png']);
  assert.equal((await post('/api/sequences/import', { name: 'plain', folders: [dir] })).status, 400);
  const res = await post('/api/sequences/import', { name: 'plain', folders: [dir], fps: 30 });
  assert.equal(res.status, 201);
  const meta = await res.json();
  assert.deepEqual(meta.frames.map(f => f.t), [0, 1 / 30, 2 / 30]);
  assert.equal(meta.width, 1);
  const frame = await fetch(`${url}/api/sequences/${meta.id}/000002.png`);
  assert.equal(frame.status, 200); assert.equal(frame.headers.get('content-type'), 'image/png');
  assert.equal((await fetch(`${url}/api/sequences/${meta.id}/000009.png`)).status, 404);
});

test('Forge capture folders merge by simulation age', async t => {
  const { post, folder } = await fixture(t);
  const late = await folder('late', ['sequence_000.png', 'sequence_001.png'], [['sequence_000.png', .5], ['sequence_001.png', .6]]);
  const early = await folder('early', ['sequence_000.png', 'sequence_001.png'], [['sequence_000.png', 0], ['sequence_001.png', .1]]);
  const meta = await (await post('/api/sequences/import', { name: 'v3', folders: [late, early] })).json();
  assert.deepEqual(meta.frames.map(f => f.t), [0, .1, .5, .6]);
});

test('import refuses paths outside the allowed roots and non-PNG frames', async t => {
  const { base, post, folder } = await fixture(t);
  const outside = path.join(base, 'outside'); await fs.mkdir(outside); await fs.writeFile(path.join(outside, 'a.png'), png);
  assert.equal((await post('/api/sequences/import', { name: 'x', folders: [outside], fps: 24 })).status, 403);
  const bad = await folder('bad', []); await fs.writeFile(path.join(bad, 'a.png'), 'not a png');
  assert.equal((await post('/api/sequences/import', { name: 'x', folders: [bad], fps: 24 })).status, 415);
});

test('marks validate against their sequence', async t => {
  const { url, post, folder } = await fixture(t);
  const dir = await folder('s', ['a.png', 'b.png']);
  const meta = await (await post('/api/sequences/import', { name: 's', folders: [dir], fps: 60 })).json();
  const seq = { id: meta.id, name: 's', role: 'render', onset: 0, note: '' };
  assert.equal((await addEffect(url, post, [seq], [mark(meta.id, 5)])).response.status, 400);
  assert.equal((await addEffect(url, post, [seq], [mark(meta.id, 1, { status: 'fixed' })])).response.status, 400);
  assert.equal((await addEffect(url, post, [{ ...seq, id: crypto.randomUUID() }])).response.status, 400);
  assert.equal((await addEffect(url, post, [seq], [mark(meta.id, 1)])).response.status, 200);
  const e = blankEffect('x'); e.sequences = [seq]; e.marks = [mark(meta.id, 0, { status: 'accepted' })];
  validateWorkspace({ schemaVersion: 1, projectName: 'p', media: [], effects: [e] });
});

test('archive keeps marked frames and final render, then clears the effect', async t => {
  const { url, post, folder, data } = await fixture(t);
  const ref = await (await post('/api/sequences/import', { name: 'ref', folders: [await folder('r', ['a.png', 'b.png'])], fps: 60 })).json();
  const v1 = await (await post('/api/sequences/import', { name: 'v1', folders: [await folder('v1', ['a.png', 'b.png'])], fps: 60 })).json();
  const v2 = await (await post('/api/sequences/import', { name: 'v2', folders: [await folder('v2', ['a.png', 'b.png'])], fps: 60 })).json();
  const seqs = [{ id: ref.id, name: 'ref', role: 'reference', onset: 0, note: '' }, { id: v1.id, name: 'v1', role: 'render', onset: 0, note: '' }, { id: v2.id, name: 'v2', role: 'render', onset: 0, note: '' }];
  const { response, effect } = await addEffect(url, post, seqs, [mark(v1.id, 1, { status: 'fixed', fixNote: 'wider cone', fixedSequenceId: v2.id })]);
  const saved = await response.json();
  assert.equal((await post('/api/archive', { revision: saved.revision - 1, effectId: effect.id })).status, 409);
  const res = await post('/api/archive', { revision: saved.revision, effectId: effect.id, mode: 'marked' });
  assert.equal(res.status, 200);
  const { state, archivePath } = await res.json();
  assert.ok(!state.data.effects.some(e => e.id === effect.id));
  const record = JSON.parse(await fs.readFile(path.join(archivePath, 'effect.json'), 'utf8'));
  assert.equal(record.finalRenderId, v2.id); assert.equal(record.effect.marks.length, 1);
  assert.deepEqual(await fs.readdir(path.join(archivePath, 'sequences')), [v2.id]);
  assert.equal((await fs.readdir(path.join(archivePath, 'frames'))).length, 1);
  assert.deepEqual(await fs.readdir(path.join(data, 'sequences')), []);
});

test('config names the UE project that contains the Lab', async t => {
  const base = await fs.mkdtemp(path.join(os.tmpdir(), 'forge-review-proj-'));
  await fs.writeFile(path.join(base, 'MyGame.uproject'), '{}');
  const server = await createLabServer({ dataRoot: path.join(base, 'data'), projectDir: base });
  await new Promise(resolve => server.listen(0, '127.0.0.1', resolve));
  t.after(async () => { await new Promise(resolve => server.close(resolve)); await fs.rm(base, { recursive: true, force: true }); });
  const config = await (await fetch(`http://127.0.0.1:${server.address().port}/api/config`)).json();
  assert.equal(config.ueProject.name, 'MyGame');
});
