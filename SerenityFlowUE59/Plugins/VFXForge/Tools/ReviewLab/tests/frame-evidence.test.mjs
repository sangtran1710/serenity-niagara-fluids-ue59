import test from 'node:test';
import assert from 'node:assert/strict';
import { initialWorkspace, validateWorkspace } from '../lib/model.mjs';

test('frame notes require a registered image and registered source; legacy notes remain valid', () => {
  const data = initialWorkspace();
  const source = '11111111-1111-1111-1111-111111111111.mp4';
  const frame = '22222222-2222-2222-2222-222222222222.png';
  data.media = [{id:source,name:'ref.mp4',type:'video/mp4',size:12,createdAt:''},{id:frame,name:'frame.png',type:'image/png',size:12,createdAt:''}];
  const note = {id:'frame-note',text:'Test',author:'QA',createdAt:'',target:'reference',kind:'observation',time:1,region:null};
  data.effects[0].notes.push(note);
  assert.doesNotThrow(() => validateWorkspace(data));
  note.frameMediaId = frame;
  assert.throws(() => validateWorkspace(data));
  note.sourceMediaId = source;
  assert.doesNotThrow(() => validateWorkspace(data));
  note.frameMediaId = source;
  assert.throws(() => validateWorkspace(data), /image capture/);
  note.frameMediaId = 'missing.png';
  assert.throws(() => validateWorkspace(data), /Unknown media/);
});
