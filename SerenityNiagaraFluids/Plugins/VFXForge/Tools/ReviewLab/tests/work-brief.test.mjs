import test from 'node:test';
import assert from 'node:assert/strict';
import { blankEffect, validateWorkspace } from '../lib/model.mjs';
import { workerBrief, workSummary, cardGaps, statusLabels } from '../public/work-brief.mjs';

function layer(extra = {}) {
  return { id: 'L1', name: 'Core', role: 'Primary', goal: 'shape', observation: 'dark center', hypothesis: 'maybe niagara', adjustable: '', sourceTool: '', outputs: '', alternative: '', reason: '', risk: '', experiment: '', route: 'Niagara', confidence: 'untested', ...extra };
}
function task(extra = {}) {
  return { id: 'T1', title: 'Build core', owner: 'Ada', status: 'active', layerId: 'L1', versionId: null, dependencyId: null, acceptance: 'matches silhouette', blocker: '', evidence: '', noteId: null, ...extra };
}
function effect(extra = {}) {
  const value = blankEffect('Core');
  value.brief = 'Readable core';
  value.mustKeep = 'Silhouette';
  value.layers = [layer()];
  value.notes = [
    { id: 'N1', text: 'torn edge at start', author: 'A', createdAt: 't', time: 1.25, kind: 'observation', target: 'reference', region: null },
    { id: 'N2', text: 'use fluid', author: 'A', createdAt: 't', time: 2, kind: 'hypothesis', target: 'reference', region: null }
  ];
  value.tasks = [task()];
  return Object.assign(value, extra);
}

test('brief keeps observation apart from hypothesis and does not approve visual', () => {
  const sample = effect();
  const { text } = workerBrief({ effect: sample, task: sample.tasks[0], revision: 4, media: { name: 'ref.png' } });
  assert.match(text, /Task ID: T1/);
  assert.match(text, /Revision: 4/);
  assert.match(text, /Readable core/);
  assert.match(text, /Silhouette/);
  assert.match(text, /ref.png/);
  const observation = text.split('Hypotheses (not verified):')[0];
  assert.match(observation, /dark center/);
  assert.match(observation, /torn edge at start/);
  assert.doesNotMatch(observation, /use fluid/);
  assert.match(text, /use fluid/);
  assert.match(text, /maybe niagara/);
  assert.match(text, /Untested/);
  assert.match(text, /In Review/);
  assert.match(text, /Do not self-approve visual quality/);
  assert.match(text, /not an assertion that prevents all inference/);
  assert.equal(statusLabels.done, 'Done (Verified)');
  assert.doesNotMatch(text, /visual approved/i);
});

test('brief warns for missing reference, owner, acceptance and an open dependency', () => {
  const sample = effect();
  sample.tasks.push(task({ id: 'T0', title: 'Prep', status: 'planned', owner: 'Ada', acceptance: 'ready' }));
  sample.tasks[0] = task({ owner: '  ', acceptance: '', dependencyId: 'T0' });
  const { warnings, text } = workerBrief({ effect: sample, task: sample.tasks[0], revision: 2, media: null });
  assert.ok(warnings.some(item => item.toLowerCase().includes('reference')));
  assert.ok(warnings.some(item => item.toLowerCase().includes('owner')));
  assert.ok(warnings.some(item => item.toLowerCase().includes('acceptance')));
  assert.ok(warnings.some(item => item.toLowerCase().includes('dependency')));
  assert.match(text, /WARNINGS:/);
  assert.match(text, /NONE/);
});

test('brief preserves user text and does not infer verification from a done claim', () => {
  const sample = effect();
  sample.primary = 'Hold the core';
  sample.timing = '0.4s onset';
  sample.flexible = 'Palette only';
  sample.layers[0].goal = 'Keep the cavity';
  sample.notes.push({ id: 'N9', text: 'repair the rim & <edge>', author: 'A', createdAt: 't', time: 3.5, kind: 'feedback', target: 'V1', region: null });
  sample.tasks[0] = task({ title: 'Keep <b> & "quotes"', status: 'done', evidence: 'log.txt', owner: 'Ada', noteId: 'N9' });
  sample.versions = [{ id: 'V1', name: 'v01', changes: '', evidence: '', reviewer: '', conditions: '', createdAt: 't', mediaId: null, technical: 'unverified', visual: 'unreviewed', performance: 'unmeasured', offset: 0 }];
  sample.tasks[0].versionId = 'V1';
  const { text } = workerBrief({ effect: sample, task: sample.tasks[0], revision: 3, media: { name: 'ref.png' } });
  assert.match(text, /Task ID: T1/);
  assert.match(text, /Task Name: Keep <b> & "quotes"/);
  assert.match(text, /Owner: Ada/);
  assert.match(text, /Primary Action: Hold the core/);
  assert.match(text, /Timing: 0\.4s onset/);
  assert.match(text, /Flexible: Palette only/);
  assert.match(text, /Layer Goal: Keep the cavity/);
  assert.match(text, /Feedback: 00:03\.50 \[V1\] repair the rim & <edge>/);
  const observation = text.split('Hypotheses (not verified):')[0];
  assert.doesNotMatch(observation, /repair the rim/);
  assert.match(text, /Done \(Verified\)/);
  assert.match(text, /Version Visual Evaluation: Unreviewed/);
  assert.match(text, /not inferred from task status/);
  const summary = workSummary(sample);
  assert.equal(summary.done.length, 1);
  assert.equal('percent' in summary, false);
  assert.equal(summary.hypotheses[0].confidence, 'untested');
  assert.deepEqual(cardGaps(sample, sample.tasks[0]), []);
});

test('old task records still brief and remain schema-compatible', () => {
  const sample = effect();
  delete sample.tasks[0].noteId;
  const data = { schemaVersion: 1, projectName: 'QA', media: [], effects: [sample] };
  assert.doesNotThrow(() => validateWorkspace(data));
  const { text } = workerBrief({ effect: sample, task: sample.tasks[0], revision: 1, media: null });
  assert.match(text, /Task ID: T1/);
  assert.match(text, /Reference: NONE/);
});
