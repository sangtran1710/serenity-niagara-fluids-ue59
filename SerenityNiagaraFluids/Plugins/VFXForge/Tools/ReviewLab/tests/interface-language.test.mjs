import test from 'node:test';
import assert from 'node:assert/strict';
import { readFile } from 'node:fs/promises';
import {routeLabels, roleLabels, workerBrief} from '../public/work-brief.mjs';
import {blankEffect} from '../lib/model.mjs';

test('interface guidance uses clear English terms and preserves data keys', async () => {
  const app = await readFile(new URL('../public/app.js', import.meta.url), 'utf8');
  assert.doesNotMatch(app, /Số khung hình mỗi giây|video kết quả chạy theo thời gian|Công việc|Soi frame/);
  assert.match(app, /Frames per second/);
  assert.match(app, /When playing linked, the result video aligns with reference time/);
  assert.equal(routeLabels['Material / MF'], 'Material / MF');
  assert.equal(roleLabels.Primary, 'Primary');
  const effect = blankEffect('User named effect');
  const task = {id:'t1',title:'Task title',owner:'Artist',status:'planned',layerId:null,versionId:null,dependencyId:null,evidence:'',acceptance:'',blocker:''};
  effect.tasks.push(task);
  const {text} = workerBrief({effect,task,revision:1,media:null});
  assert.match(text, /Task ID: t1/);
  assert.match(text, /User named effect/);
  assert.match(text, /Artist/);
  assert.doesNotMatch(text, /Mã công việc|Tên do người dùng đặt|Chờ đánh giá/);
});
