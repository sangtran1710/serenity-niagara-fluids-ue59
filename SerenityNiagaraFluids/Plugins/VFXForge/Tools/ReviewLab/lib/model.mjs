import { randomUUID } from 'node:crypto';

export const taskStates = ['planned', 'active', 'blocked', 'review', 'done'];
export const routes = ['Undecided', 'Texture', 'Material / MF', 'Niagara', 'Mesh / Geometry', 'Baked simulation', 'Hybrid'];
const fail = (message) => { throw Object.assign(new Error(message), { status: 400 }); };
function string(value, label, max = 8000) {
  if (typeof value !== 'string' || value.length > max) fail(`${label}: invalid text`);
}
function id(value) { if (typeof value !== 'string' || !/^[a-zA-Z0-9_-]{1,80}$/.test(value)) fail('Invalid ID'); }
function list(value, max, label) { if (!Array.isArray(value) || value.length > max) fail(`${label}: invalid list`); }
function choice(value, options, label) { if (!options.includes(value)) fail(`${label}: invalid choice`); }
function unique(values, label) { if (new Set(values).size !== values.length) fail(`${label}: duplicate IDs`); }
function time(value) { if (!Number.isFinite(value) || value < 0 || value > 86400) fail('Invalid timecode'); }
function textFields(object, fields) { if (!object || typeof object !== 'object' || Array.isArray(object)) fail('Invalid object'); for (const f of fields) string(object[f], f); }

export function validateWorkspace(data) {
  if (!data || data.schemaVersion !== 1) fail('Unsupported workspace schema');
  string(data.projectName, 'Project name', 200);
  if (!data.projectName.trim()) fail('Project name required');
  list(data.media, 500, 'Media'); list(data.effects, 100, 'Effects');
  const mediaIds = new Set();
  for (const m of data.media) {
    if (!m || !/^[0-9a-f-]{36}\.(png|jpg|webp|gif|mp4|webm)$/.test(m.id)) fail('Invalid media ID');
    string(m.name, 'Media name', 300); string(m.type, 'Media type', 100); string(m.createdAt, 'Created at', 100);
    if (!Number.isSafeInteger(m.size) || m.size < 0) fail('Invalid media size');
    mediaIds.add(m.id);
  }
  unique(data.media.map(m => m.id), 'Media');
  const mediaLink = value => { if (value !== null && !mediaIds.has(value)) fail('Unknown media reference'); };
  unique(data.effects.map(e => e?.id), 'Effects');
  for (const e of data.effects) {
    if (!e || typeof e !== 'object') fail('Invalid effect object');
    id(e.id); textFields(e, ['name', 'brief', 'primary', 'timing', 'mustKeep', 'flexible', 'referenceSource', 'provenance', 'breakdownReviewer']);
    if (!e.name.trim() || typeof e.demo !== 'boolean') fail('Invalid effect');
    choice(e.breakdownStatus, ['draft', 'reviewed'], 'Breakdown status');
    if (e.breakdownStatus === 'reviewed' && !e.breakdownReviewer.trim()) fail('Breakdown reviewer required');
    mediaLink(e.referenceMediaId);
    list(e.layers, 100, 'Layers'); list(e.tasks, 500, 'Tasks'); list(e.versions, 100, 'Versions'); list(e.notes, 1000, 'Notes');
    unique(e.layers.map(l => l?.id), 'Layers'); unique(e.tasks.map(t => t?.id), 'Tasks'); unique(e.versions.map(v => v?.id), 'Versions'); unique(e.notes.map(n => n?.id), 'Notes');
    const layerIds = new Set(e.layers.map(l => l.id));
    const versionIds = new Set(e.versions.map(v => v.id));
    for (const l of e.layers) {
      if (!l || typeof l !== 'object') fail('Invalid layer object');
      id(l.id); textFields(l, ['name', 'role', 'goal', 'observation', 'hypothesis', 'adjustable', 'sourceTool', 'outputs', 'alternative', 'reason', 'risk', 'experiment']);
      if (!l.name.trim()) fail('Layer name required');
      choice(l.route, routes, 'Route'); choice(l.confidence, ['untested', 'inspected', 'tested'], 'Confidence');
    }
    for (const t of e.tasks) {
      if (!t || typeof t !== 'object') fail('Invalid task object');
      id(t.id); textFields(t, ['title', 'owner', 'acceptance', 'blocker', 'evidence']);
      if (!t.title.trim()) fail('Task title required');
      choice(t.status, taskStates, 'Task status');
      if (t.layerId !== null && !layerIds.has(t.layerId)) fail('Unknown task layer');
      if (t.versionId !== null && !versionIds.has(t.versionId)) fail('Unknown task version');
      if (t.noteId != null && !e.notes.some(n => n.id === t.noteId)) fail('Unknown task feedback');
      if (t.dependencyId !== null && !e.tasks.some(other => other.id === t.dependencyId && other.id !== t.id)) fail('Invalid task dependency');
      if (t.status === 'done' && !t.evidence.trim()) fail('Done task requires evidence');
      const seen = new Set([t.id]); let dependency = t.dependencyId;
      while (dependency !== null) { if (seen.has(dependency)) fail('Task dependency cycle'); seen.add(dependency); dependency = e.tasks.find(other => other.id === dependency)?.dependencyId ?? null; }
    }
    for (const v of e.versions) {
      if (!v || typeof v !== 'object') fail('Invalid version object');
      id(v.id); textFields(v, ['name', 'changes', 'evidence', 'reviewer', 'conditions', 'createdAt']);
      if (!v.name.trim()) fail('Version name required');
      mediaLink(v.mediaId);
      choice(v.technical, ['unverified', 'reported_pass', 'verified_pass', 'failed'], 'Technical status');
      choice(v.visual, ['unreviewed', 'changes_requested', 'approved'], 'Visual status');
      choice(v.performance, ['unmeasured', 'reported', 'measured'], 'Performance status');
      if ((v.visual !== 'unreviewed' || v.technical === 'verified_pass' || v.performance === 'measured') && !v.reviewer.trim()) fail('Reviewer required for verified status');
      if ((v.technical === 'verified_pass' || v.performance === 'measured') && !v.evidence.trim()) fail('Verified status requires evidence');
      if (v.visual === 'approved' && v.mediaId === null) fail('Visual approval requires result media');
      if (v.performance === 'measured' && !v.conditions.trim()) fail('Measured performance requires test conditions');
      if (!Number.isFinite(v.offset) || Math.abs(v.offset) > 86400) fail('Invalid alignment offset');
    }
    for (const n of e.notes) {
      if (!n || typeof n !== 'object') fail('Invalid note object');
      id(n.id); textFields(n, ['text', 'author', 'createdAt']); time(n.time);
      if (n.frameMediaId != null) {
        mediaLink(n.frameMediaId); mediaLink(n.sourceMediaId);
        if (!n.sourceMediaId || !data.media.find(m => m.id === n.frameMediaId)?.type.startsWith('image/')) fail('Frame requires source media and an image capture');
      }
      choice(n.kind, ['observation', 'hypothesis', 'feedback'], 'Note kind');
      if (n.target !== 'reference' && !versionIds.has(n.target)) fail('Unknown note target');
      if (!n.text.trim() || !n.author.trim()) fail('Note text and author required');
      choice(n.reviewStatus ?? 'open', ['open', 'in_review', 'resolved'], 'Feedback review status');
      if (n.resolvedVersionId != null && !versionIds.has(n.resolvedVersionId)) fail('Unknown feedback resolution version');
      for (const key of ['reviewEvidence','reviewAuthor']) if (n[key] !== undefined) string(n[key], key);
      if (n.reviewStatus === 'resolved') {
        const repaired = e.versions.find(v => v.id === n.resolvedVersionId);
        if (!repaired || repaired.mediaId === null || repaired.id === n.target) fail('Resolved feedback requires a different result version with media');
        if (!n.reviewEvidence?.trim() || !n.reviewAuthor?.trim()) fail('Resolved feedback requires review evidence and reviewer');
      }
      if (n.region !== null) {
        const r = n.region;
        if (!r || !['x', 'y', 'w', 'h'].every(k => Number.isFinite(r[k]) && r[k] >= 0 && r[k] <= 1) || r.x + r.w > 1.00001 || r.y + r.h > 1.00001 || r.w <= 0 || r.h <= 0) fail('Invalid normalized region');
      }
    }
    validateInspection(e);
  }
  return data;
}

export const sequenceRoles = ['reference', 'render'];
export const markStates = ['open', 'fixed', 'accepted'];
const sequenceId = value => { if (typeof value !== 'string' || !/^[0-9a-f-]{36}$/.test(value)) fail('Invalid sequence ID'); };
function region(r) {
  if (r === null) return;
  if (!r || !['x', 'y', 'w', 'h'].every(k => Number.isFinite(r[k]) && r[k] >= 0 && r[k] <= 1) || r.x + r.w > 1.00001 || r.y + r.h > 1.00001 || r.w <= 0 || r.h <= 0) fail('Invalid normalized region');
}
// Frame-inspection records. Optional so older workspaces stay valid.
function validateInspection(e) {
  if (e.sequences === undefined && e.marks === undefined) return;
  list(e.sequences ?? [], 200, 'Sequences'); list(e.marks ?? [], 2000, 'Marks');
  const sequences = e.sequences ?? [];
  unique(sequences.map(s => s?.id), 'Sequences');
  const ids = new Set();
  for (const s of sequences) {
    if (!s || typeof s !== 'object') fail('Invalid sequence object');
    sequenceId(s.id); textFields(s, ['name', 'note']);
    if (!s.name.trim()) fail('Sequence name required');
    choice(s.role, sequenceRoles, 'Sequence role');
    if (!Number.isFinite(s.onset) || s.onset < 0 || s.onset > 86400) fail('Invalid sequence onset');
    ids.add(s.id);
  }
  const marks = e.marks ?? [];
  unique(marks.map(m => m?.id), 'Marks');
  for (const m of marks) {
    if (!m || typeof m !== 'object') fail('Invalid mark object');
    id(m.id); textFields(m, ['text', 'author', 'fixNote', 'reviewNote', 'createdAt', 'updatedAt']);
    if (m.title !== undefined) string(m.title, 'Mark title', 120);
    if (!m.text.trim() || !m.author.trim()) fail('Mark text and author required');
    if (!ids.has(m.sequenceId)) fail('Unknown mark sequence');
    if (!Number.isSafeInteger(m.frame) || m.frame < 0) fail('Invalid mark frame');
    if (!Number.isFinite(m.t) || Math.abs(m.t) > 86400) fail('Invalid mark time');
    region(m.region);
    choice(m.status, markStates, 'Mark status');
    if (m.fixedSequenceId !== null && !ids.has(m.fixedSequenceId)) fail('Unknown fix sequence');
    if (m.status === 'fixed' && !m.fixNote.trim()) fail('Fixed mark requires a fix note');
  }
}

export function blankEffect(name, demo = false) {
  return { id: randomUUID(), name, demo, brief: '', primary: '', timing: '', mustKeep: '', flexible: '', referenceSource: '', provenance: '', breakdownStatus: 'draft', breakdownReviewer: '', referenceMediaId: null, layers: [], tasks: [], versions: [], notes: [], sequences: [], marks: [] };
}

export function initialWorkspace() {
  const e = blankEffect('Magnetic Core — study', true);
  e.brief = 'Demonstration workspace. No supplied reference or Unreal render is loaded. Use this to explore the workflow, then create your own effect.';
  e.primary = 'A granular core with a readable torn silhouette and dark interior.';
  e.timing = 'Study onset, sustained deformation, and recovery separately.';
  e.mustKeep = 'Primary silhouette remains readable; orbit lines support rather than dominate.';
  e.flexible = 'Implementation method, palette, number of secondary layers.';
  e.provenance = 'Illustrative planning example only. Not a reconstruction claim.';
  const entries = [['Granular core', 'Primary', 'Silhouette, cavity, and controlled deformation', 'Niagara'], ['Orbit filaments', 'Secondary', 'Thin coherent curves around the core', 'Undecided'], ['Torn-edge detail', 'Detail', 'Controlled breakup without losing the macro shape', 'Hybrid']];
  e.layers = entries.map(([name, role, goal, route]) => ({ id: randomUUID(), name, role, goal, observation: '', hypothesis: '', adjustable: 'Scale, intensity, motion and timing', sourceTool: '', outputs: '', alternative: '', reason: 'Proposed route, not verified. Compare small prototypes before choosing.', risk: '', experiment: 'Capture the layer alone from the intended camera, then in the full effect.', route, confidence: 'untested' }));
  e.tasks = [{ id: randomUUID(), title: 'Import reference and mark the primary silhouette', owner: 'Unassigned', status: 'planned', layerId: e.layers[0].id, versionId: null, dependencyId: null, acceptance: 'Timecoded observations backed by reference frames; distinguish observations from hypotheses.', blocker: '', evidence: '' }];
  return { schemaVersion: 1, projectName: 'Axion1986 · VFX Test', media: [], effects: [e] };
}
