export const statusLabels = {
  planned: 'Planned',
  active: 'Active',
  blocked: 'Blocked',
  review: 'In Review',
  done: 'Done (Verified)'
};

export const confidenceLabels = { untested: 'Untested', inspected: 'Inspected', tested: 'Tested' };
export const routeLabels = { Undecided: 'Undecided', Texture: 'Texture', 'Material / MF': 'Material / MF', Niagara: 'Niagara System', 'Mesh / Geometry': 'Mesh / Geometry', 'Baked simulation': 'Baked Simulation', Hybrid: 'Hybrid' };
export const roleLabels = { Primary: 'Primary', Secondary: 'Secondary', Detail: 'Detail', Integration: 'Integration' };
const technicalLabels = {unverified:'Unverified',reported_pass:'Reported Pass',verified_pass:'Verified Pass',failed:'Failed'};
const visualLabels = {unreviewed:'Unreviewed',changes_requested:'Changes Requested',approved:'Approved'};
const performanceLabels = {unmeasured:'Unmeasured',reported:'Reported',measured:'Measured'};

const gapText = {
  'no-owner': 'No owner assigned',
  'no-acceptance': 'No acceptance criteria',
  'no-reference': 'No reference media',
  'unresolved-dependency': 'Unresolved dependency',
  'missing-evidence': 'Missing evidence',
  'missing-blocker': 'Missing blocker reason'
};

export function formatTime(seconds) {
  const s = Math.max(0, Number(seconds) || 0);
  return `${String(Math.floor(s / 60)).padStart(2, '0')}:${(s % 60).toFixed(2).padStart(5, '0')}`;
}

function dependencyOf(effect, task) {
  if (!task?.dependencyId) return null;
  return effect.tasks.find(item => item.id === task.dependencyId) || null;
}

export function cardGaps(effect, task) {
  const gaps = [];
  if (!task.owner?.trim()) gaps.push('no-owner');
  if (!task.acceptance?.trim()) gaps.push('no-acceptance');
  const dependency = dependencyOf(effect, task);
  if (task.dependencyId && (!dependency || dependency.status !== 'done')) gaps.push('unresolved-dependency');
  if ((task.status === 'review' || task.status === 'done') && !task.evidence?.trim()) gaps.push('missing-evidence');
  if (task.status === 'blocked' && !task.blocker?.trim()) gaps.push('missing-blocker');
  return gaps;
}

export function briefWarnings(effect, task) {
  const warnings = [];
  if (!effect.referenceMediaId) warnings.push(gapText['no-reference']);
  if (!task.owner?.trim()) warnings.push(gapText['no-owner']);
  if (!task.acceptance?.trim()) warnings.push(gapText['no-acceptance']);
  const dependency = dependencyOf(effect, task);
  if (task.dependencyId && (!dependency || dependency.status !== 'done')) warnings.push(gapText['unresolved-dependency']);
  return warnings;
}

export function workSummary(effect) {
  const hypotheses = effect.layers
    .filter(layer => layer.hypothesis?.trim() || layer.confidence === 'untested')
    .map(layer => ({ name: layer.name, route: layer.route, confidence: layer.confidence || 'untested' }));
  return {
    active: effect.tasks.filter(task => task.status === 'active'),
    blocked: effect.tasks.filter(task => task.status === 'blocked'),
    review: effect.tasks.filter(task => task.status === 'review'),
    planned: effect.tasks.filter(task => task.status === 'planned'),
    done: effect.tasks.filter(task => task.status === 'done'),
    hypotheses
  };
}

export function gapLabel(code) {
  return gapText[code] || code;
}

export function workerBrief({ effect, task, revision, media }) {
  const layer = effect.layers.find(item => item.id === task.layerId) || null;
  const dependency = dependencyOf(effect, task);
  const version = effect.versions.find(item => item.id === task.versionId) || null;
  const observations = effect.notes.filter(note => note.kind === 'observation' && (note.target === 'reference' || note.target == null));
  const hypotheses = effect.notes.filter(note => note.kind === 'hypothesis');
  const warnings = briefWarnings(effect, task);
  const line = (label, value) => `${label}: ${value?.trim?.() ? value.trim() : value || 'NOT SPECIFIED'}`;
  const feedback = task.noteId ? effect.notes.find(note => note.id === task.noteId) || null : null;
  const lines = [
    'Worker Brief',
    `Task ID: ${task.id}`,
    `Task Name: ${task.title ?? ''}`,
    line('Owner', task.owner),
    `Revision: ${revision}`,
    `Effect: ${effect.name}`,
    line('Brief', effect.brief),
    line('Must Keep', effect.mustKeep),
    line('Primary Action', effect.primary),
    line('Timing', effect.timing),
    line('Flexible', effect.flexible),
    '',
    `Reference: ${media?.name || 'NONE'}`,
    line('Source', effect.referenceSource),
    line('Provenance', effect.provenance),
    'Timecoded observations:'
  ];
  if (!observations.length) lines.push('- none');
  for (const note of observations) lines.push(`- ${formatTime(note.time)} ${note.text}${note.frameMediaId ? ` · frame capture ID ${note.frameMediaId} · source ID ${note.sourceMediaId}` : ''}`);
  if (layer) {
    lines.push(`Visual Layer: ${layer.name}`);
    lines.push(line('Layer Goal', layer.goal));
    lines.push(line('Layer Observation', layer.observation));
  }
  lines.push('', 'Hypotheses (not verified):');
  if (layer) {
    lines.push(line('Layer Hypothesis', layer.hypothesis));
    lines.push(`Implementation Route: ${routeLabels[layer.route] || layer.route || 'NOT SPECIFIED'}`);
    lines.push(`Confidence (declared, not verified): ${confidenceLabels[layer.confidence] || layer.confidence || 'Untested'}`);
  } else lines.push('Visual Layer: unassigned');
  if (!hypotheses.length) lines.push('- no timecoded hypotheses');
  for (const note of hypotheses) lines.push(`- ${formatTime(note.time)} ${note.text}`);
  if (task.noteId) {
    lines.push('', feedback
      ? `Feedback: ${formatTime(feedback.time)} [${feedback.target}] ${feedback.text}`
      : `Feedback: ${task.noteId} NOT FOUND`);
  }
  lines.push(
    '',
    dependency ? `Dependency: ${dependency.title} (${statusLabels[dependency.status] || dependency.status})` : 'Dependency: none',
    line('Blocker Reason', task.blocker),
    line('Acceptance Criteria', task.acceptance),
    line('Current Evidence', task.evidence),
    version ? `Version: ${version.name}` : 'Version: unassigned',
    `Task Status: ${statusLabels[task.status] || task.status}`
  );
  if (version) {
    lines.push(`Version Technical Status: ${technicalLabels[version.technical] || 'Unverified'}`);
    lines.push(`Version Visual Evaluation: ${visualLabels[version.visual] || 'Unreviewed'}`);
    lines.push(`Version Performance Status: ${performanceLabels[version.performance] || 'Unmeasured'}`);
    lines.push('Version records are manual claims, not inferred from task status.');
  }
  lines.push(
    '',
    'Worker instructions: attach evidence and set status to In Review. Do not self-approve visual quality.',
    'This is a record for review, not an assertion that prevents all inference.'
  );
  if (warnings.length) {
    lines.push('', 'WARNINGS:');
    for (const warning of warnings) lines.push(`- ${warning}`);
  }
  return { text: lines.join('\n'), warnings };
}
