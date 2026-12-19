import test from 'node:test';
import assert from 'node:assert/strict';
import { promises as fs } from 'node:fs';
import path from 'node:path';
import os from 'node:os';
import http from 'node:http';
import { createLabServer } from '../server.mjs';
import { initialWorkspace, blankEffect, validateWorkspace } from '../lib/model.mjs';

const png = Buffer.from('iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAQAAAC1HAwCAAAAC0lEQVR42mP8/x8AAwMCAO+aD1sAAAAASUVORK5CYII=', 'base64');
async function fixture(t) {
  const root = await fs.mkdtemp(path.join(os.tmpdir(), 'forge-review-lab-'));
  const server = await createLabServer({ dataRoot: root });
  await new Promise(resolve => server.listen(0, '127.0.0.1', resolve));
  const url = `http://127.0.0.1:${server.address().port}`;
  const config = await (await fetch(url + '/api/config')).json();
  t.after(async () => { await new Promise(resolve => server.close(resolve)); await fs.rm(root, { recursive: true, force: true }); });
  const post = body => fetch(url + '/api/workspace', { method: 'POST', headers: { 'Content-Type': 'application/json', 'X-Review-Token': config.token }, body: JSON.stringify(body) });
  return { root, server, url, config, post };
}
test('initial demo is explicitly labeled and has no fabricated verification', () => {
  const data = initialWorkspace(); validateWorkspace(data);
  assert.equal(data.effects[0].demo, true); assert.equal(data.effects[0].versions.length, 0); assert.equal(data.effects[0].referenceMediaId, null);
});
test('static app, loopback configuration, and unknown paths', async t => {
  const { url, config } = await fixture(t);
  assert.equal(config.liveBridge, false);
  const page = await fetch(url); assert.equal(page.status, 200); assert.match(await page.text(), /VFX Review Lab/);
  assert.match(page.headers.get('content-security-policy'), /frame-ancestors 'none'/);
  assert.equal((await fetch(url + '/server.mjs')).status, 404);
  assert.equal((await fetch(url + '/api/media/..%2Fworkspace.json')).status, 404);
});
test('mutation refuses missing token and cross-origin writes', async t => {
  const { url, config } = await fixture(t);
  assert.equal((await fetch(url + '/api/workspace', { method: 'POST', body: '{}' })).status, 403);
  assert.equal((await fetch(url + '/api/workspace', { method: 'POST', headers: { Origin: 'https://other.example', 'X-Review-Token': config.token }, body: '{}' })).status, 403);
});
test('save preserves history and reads persisted data after reopening server', async t => {
  const { root, url, post } = await fixture(t);
  const state = await (await fetch(url + '/api/workspace')).json();
  state.data.effects.push(blankEffect('Actual effect'));
  const response = await post(state); assert.equal(response.status, 200);
  const result = await response.json(); assert.equal(result.revision, 2); assert.equal(result.data.effects.length, 2);
  assert.equal((await fs.readdir(path.join(root, 'history'))).length, 1);
  const disk = JSON.parse(await fs.readFile(path.join(root, 'workspace.json'), 'utf8')); assert.deepEqual(disk, result);
  const reopened = await createLabServer({ dataRoot: root }); await new Promise(resolve => reopened.listen(0, '127.0.0.1', resolve));
  try { const restored = await (await fetch(`http://127.0.0.1:${reopened.address().port}/api/workspace`)).json(); assert.deepEqual(restored, result); }
  finally { await new Promise(resolve => reopened.close(resolve)); }
});
test('concurrent same-revision writes cannot overwrite each other', async t => {
  const { url, post } = await fixture(t); const state = await (await fetch(url + '/api/workspace')).json();
  const replies = await Promise.all([post(state), post(state)]);
  assert.deepEqual(replies.map(r => r.status).sort(), [200,409]);
});
test('invalid JSON and malformed schema leave stored revision unchanged', async t => {
  const { url, config, post } = await fixture(t);
  const response = await fetch(url + '/api/workspace', { method:'POST',headers:{'Content-Type':'application/json','X-Review-Token':config.token},body:'{' });
  assert.equal(response.status,400);
  assert.equal((await post({revision:1,data:{schemaVersion:99}})).status,400);
  assert.equal((await post(null)).status,400);
  const nullEffect = {revision:1,data:initialWorkspace()};nullEffect.data.effects=[null];assert.equal((await post(nullEffect)).status,400);
  assert.equal((await (await fetch(url+'/api/workspace')).json()).revision,1);
});
test('media upload verifies signature, copies bytes, and supports range and HEAD', async t => {
  const { url, config, post } = await fixture(t);
  const upload = await fetch(url+'/api/media',{method:'POST',headers:{'X-Review-Token':config.token,'X-File-Name':'fixture.png'},body:png});
  assert.equal(upload.status,201); const media=await upload.json();
  assert.equal((await fetch(url+'/api/media/'+media.id)).status,404,'unattached uploads are not served');
  const state=await (await fetch(url+'/api/workspace')).json(); state.data.media.push(media);state.data.effects[0].referenceMediaId=media.id;
  assert.equal((await post(state)).status,200);
  const all=await fetch(url+'/api/media/'+media.id);assert.deepEqual(Buffer.from(await all.arrayBuffer()),png);
  const range=await fetch(url+'/api/media/'+media.id,{headers:{Range:'bytes=0-7'}});assert.equal(range.status,206);assert.deepEqual(Buffer.from(await range.arrayBuffer()),png.subarray(0,8));
  const suffix=await fetch(url+'/api/media/'+media.id,{headers:{Range:'bytes=-3'}});assert.equal(suffix.status,206);
  const head=await fetch(url+'/api/media/'+media.id,{method:'HEAD'});assert.equal(head.headers.get('content-length'),String(png.length));
  assert.equal((await fetch(url+'/api/media/'+media.id,{headers:{Range:'bytes=999999-'}})).status,416);
});
test('HTML/SVG uploads, forged PNG and oversized media are refused', async t => {
  const {url,config}=await fixture(t);
  const upload=(name,bytes,extra={})=>fetch(url+'/api/media',{method:'POST',headers:{'X-Review-Token':config.token,'X-File-Name':name,...extra},body:bytes});
  assert.equal((await upload('x.svg','<svg/>')).status,415);
  assert.equal((await upload('x.html','<script/>')).status,415);
  assert.equal((await upload('x.png','not a png')).status,415);
  const oversized = await new Promise((resolve,reject)=>{const req=http.request(url+'/api/media',{method:'POST',headers:{'X-Review-Token':config.token,'X-File-Name':'large.png','Content-Length':150*1024*1024+1}},res=>{res.resume();res.on('end',()=>resolve(res.statusCode));});req.on('error',reject);req.end();});
  assert.equal(oversized,413);
  const rootFiles=await fs.readdir(path.join(config.dataRoot,'media'));assert.equal(rootFiles.length,0);
});
test('missing media import and duplicate layer IDs are rejected', async t => {
  const {url,post}=await fixture(t);const state=await (await fetch(url+'/api/workspace')).json();
  state.data.effects[0].layers.push({...state.data.effects[0].layers[0]});assert.equal((await post(state)).status,400);
  state.data.effects[0].layers.pop();
  const missing={id:'12345678-1234-1234-1234-123456789abc.png',name:'missing.png',type:'image/png',size:10,createdAt:new Date().toISOString()};state.data.media.push(missing);state.data.effects[0].referenceMediaId=missing.id;
  assert.equal((await post(state)).status,400);
});
test('verification and task gates do not equate completion with visual approval', () => {
  const data=initialWorkspace();const e=data.effects[0];
  e.tasks[0].status='done';assert.throws(()=>validateWorkspace(data),/evidence/);e.tasks[0].status='planned';
  e.versions.push({id:'version1',name:'v01',changes:'',evidence:'',reviewer:'',conditions:'',createdAt:'',mediaId:null,technical:'unverified',visual:'approved',performance:'unmeasured',offset:0});
  assert.throws(()=>validateWorkspace(data),/Reviewer/);e.versions[0].reviewer='Artist';assert.throws(()=>validateWorkspace(data),/media/);
  e.versions[0].visual='unreviewed';e.versions[0].technical='verified_pass';assert.throws(()=>validateWorkspace(data),/evidence/);
});
test('timecodes and normalized annotation regions are validated', () => {
  const data=initialWorkspace();const e=data.effects[0];e.notes.push({id:'note1',text:'Observation',author:'Artist',createdAt:'',time:1.5,kind:'observation',target:'reference',region:{x:.2,y:.2,w:.3,h:.4}});validateWorkspace(data);
  e.notes[0].time=-1;assert.throws(()=>validateWorkspace(data),/timecode/);e.notes[0].time=0;
  e.notes[0].region.w=.9;assert.throws(()=>validateWorkspace(data),/region/);
});
test('dependency cycle and unknown task layer are rejected', () => {
  const data=initialWorkspace();const e=data.effects[0];e.tasks[0].layerId='unknown';assert.throws(()=>validateWorkspace(data),/layer/);e.tasks[0].layerId=null;
  const other={...e.tasks[0],id:'other',dependencyId:e.tasks[0].id};e.tasks[0].dependencyId='other';e.tasks.push(other);assert.throws(()=>validateWorkspace(data),/cycle/);
});

test('feedback links are backward compatible and closing tasks does not resolve feedback', () => {
  const data=initialWorkspace(),e=data.effects[0];
  e.notes.push({id:'feedback1',kind:'feedback',text:'Repair edge',author:'Artist',createdAt:'',time:1,target:'reference',region:null});
  e.tasks[0].noteId='feedback1';e.tasks[0].status='done';e.tasks[0].evidence='Reported complete';
  validateWorkspace(data);assert.equal(e.notes[0].reviewStatus,undefined);
  e.tasks[0].noteId='missing';assert.throws(()=>validateWorkspace(data),/feedback/);
});
test('feedback resolution requires local result, reviewer and evidence', () => {
  const data=initialWorkspace(),e=data.effects[0];
  const note={id:'feedback1',kind:'feedback',text:'Repair edge',author:'Artist',createdAt:'',time:1,target:'reference',region:null,reviewStatus:'resolved',resolvedVersionId:null,reviewAuthor:'',reviewEvidence:''};e.notes.push(note);
  assert.throws(()=>validateWorkspace(data),/version/);
  const media={id:'12345678-1234-1234-1234-123456789abc.png',name:'result',type:'image/png',size:1,createdAt:''};data.media.push(media);
  e.versions.push({id:'repair1',name:'v02',changes:'',evidence:'',reviewer:'',conditions:'',createdAt:'',mediaId:media.id,technical:'unverified',visual:'unreviewed',performance:'unmeasured',offset:0});note.resolvedVersionId='repair1';
  assert.throws(()=>validateWorkspace(data),/evidence/);note.reviewAuthor='Artist';note.reviewEvidence='Compared edge at 1s';validateWorkspace(data);
  assert.equal(e.versions[0].visual,'unreviewed');note.target='repair1';assert.throws(()=>validateWorkspace(data),/different/);
});
