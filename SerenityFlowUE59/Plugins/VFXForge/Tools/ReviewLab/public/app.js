import { linkVideos } from './review-controls.mjs';
import { inspectorView, mountInspector, unmountInspector, inspectorArchive } from './inspector.mjs';
import { statusLabels, confidenceLabels, routeLabels, roleLabels, formatTime, cardGaps, gapLabel, workSummary, workerBrief } from './work-brief.mjs';
import { icon } from './icons.mjs';

const app = document.querySelector('#app');
const dialog = document.querySelector('#editor');
const form = document.querySelector('#editor-form');
const content = document.querySelector('#editor-content');
const esc = value => String(value ?? '').replace(/[&<>"']/g, c => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;', "'": '&#39;' }[c]));
const uid = () => crypto.randomUUID();
const techLabels = { unverified: 'Unverified', reported_pass: 'Reported Pass', verified_pass: 'Verified Pass', failed: 'Failed' };
const visualLabels = { unreviewed: 'Unreviewed', changes_requested: 'Changes Requested', approved: 'Approved' };
const perfLabels = { unmeasured: 'Unmeasured', reported: 'Reported', measured: 'Measured' };
const routeOptions = ['Undecided', 'Texture', 'Material / MF', 'Niagara', 'Mesh / Geometry', 'Baked simulation', 'Hybrid'];
let config, state, activeId, tab = ['inspect','work'].includes(localStorage.getItem('review-lab-tab')) ? localStorage.getItem('review-lab-tab') : 'inspect', selectedVersion = localStorage.getItem('review-lab-version') || '', saving = false, onSubmit;
let uploadTarget = 'reference', annotate = false, selectedRegion = null;
const playback = new Map();
try { for (const [key, time] of JSON.parse(sessionStorage.getItem('review-lab-playback') || '[]')) if (typeof key === 'string' && Number.isFinite(time) && time >= 0) playback.set(key, time); } catch { /* Ignore corrupt browser-only view state. */ }
let mediaObservers = [];
let pair = null, linked = false, comparison = 'side', stepFps = 24, overlayOpacity = .5;
let briefCollapsed = localStorage.getItem('review-lab-brief-collapsed') === 'true';
let sideCollapsed = localStorage.getItem('review-lab-side-collapsed') === 'true';
const referenceLoops = new Map();
const feedbackLabels = { open: 'Needs Fix', in_review: 'In Review', resolved: 'Resolved' };

function toast(message, failed = false) {
  const el = document.querySelector('#toast'); el.textContent = message; el.className = failed ? 'error' : ''; el.style.display = 'block';
  clearTimeout(toast.timer); toast.timer = setTimeout(() => { el.style.display = 'none'; }, failed ? 10000 : 4500);
}
async function api(url, options = {}) {
  let response;
  try { response = await fetch(url, { ...options, headers: { ...(options.body instanceof File ? {} : { 'Content-Type': 'application/json' }), 'X-Review-Token': config?.token || '', ...options.headers } }); }
  catch { throw new Error('Could not connect to local server. Make sure the server is running and reload.'); }
  const body = await response.json();
  if (!response.ok) {
    console.error('Review Lab request refused:', response.status, body.error);
    const messages = {
      400: 'Invalid request data. Please check required fields, evidence links, and state conditions.',
      403: 'Session expired or request forbidden. Reload the page before trying again.',
      404: 'Requested file or record not found.',
      409: 'Data was modified in another window. Reload new data, verify inputs, and save again.',
      413: 'File size limit exceeded. Max 150 MB for media; max 2 MB for JSON workspace.',
      415: 'Unsupported file format or mime-type mismatch.',
      500: 'Server failed to read or save data. Previous snapshot preserved.'
    };
    throw Object.assign(new Error(messages[response.status] || 'Request failed. Check server connection and try again.'), { status: response.status });
  }
  return body;
}
function currentEffect() { return state.data.effects.find(e => e.id === activeId); }
function effectIn(data) { return data.effects.find(e => e.id === activeId); }
async function commit(change) {
  if (saving) throw new Error('Saving changes in progress. Please wait.');
  const data = structuredClone(state.data); change(data);
  saving = true;
  try { state = await api('/api/workspace', { method: 'POST', body: JSON.stringify({ revision: state.revision, data }) }); render(); toast('Saved to local workspace'); }
  finally { saving = false; }
}
function pill(label, tone = '') { return `<span class="pill ${tone}">${esc(label)}</span>`; }
function button(action, label, extra = '') { return `<button type="button" data-action="${action}" ${extra}>${label}</button>`; }
function detail(label, value) { return `<div><div class="detail-label">${esc(label)}</div><div class="detail-value">${value?.trim() ? esc(value) : '<span class="muted">Not recorded</span>'}</div></div>`; }
function timeLabel(seconds) { return formatTime(seconds); }
function mediaById(id) { return state.data.media.find(m => m.id === id); }
function mediaStage(mediaId, side, title) {
  const m = mediaById(mediaId);
  const source = m ? `/api/media/${encodeURIComponent(m.id)}` : '';
  const inner = m ? (m.type.startsWith('video/') ? `<video id="${side}-media" data-media-key="${esc(m.id)}" src="${source}" controls preload="metadata" playsinline></video>` : `<img id="${side}-media" data-media-key="${esc(m.id)}" src="${source}" alt="${esc(m.name)}">`) : `<div class="placeholder"><div class="orbit-symbol" aria-hidden="true"><div class="orbit-core"></div></div><h3>${esc(title)}</h3><p>Import an image or video to inspect and review.<br>UI illustration, not result render.</p>${button(side === 'ref' ? 'upload-reference' : 'upload-version', '+ Import Image / Video', 'class="button ghost"')}</div>`;
  return `<div class="media-stage${m ? '' : ' is-empty'}" data-side="${side}">${inner}<div class="annotation-surface ${annotate && m ? 'enabled' : ''}" data-side="${side}"></div></div><div class="media-footer"><span>${m ? esc(m.name) : 'No image or video'}</span><span>${m ? `${(m.size / 1024 / 1024).toFixed(1)} MB · Local copy` : 'PNG, JPEG, WebP, GIF; MP4, WebM video'}</span></div>`;
}
function referencePanel(e) {
  return `<section class="panel"><div class="panel-header"><h2>Reference</h2>${button('upload-reference', e.referenceMediaId ? 'Replace Reference' : '+ Import File')}</div>${mediaStage(e.referenceMediaId, 'ref', 'Start from reference image or video')}<div class="panel-body">${detail('Source / Usage Rights', e.referenceSource || e.provenance)}</div></section>`;
}
function render() {
  unmountInspector();
  pair?.dispose(); pair = null;
  mediaObservers.forEach(observer=>observer.disconnect()); mediaObservers=[];
  document.querySelectorAll('video[data-media-key]').forEach(v => playback.set(`${v.id}:${v.dataset.mediaKey}`, v.currentTime));
  if (!state.data.effects.some(e => e.id === activeId)) activeId = state.data.effects[0]?.id;
  const e = currentEffect();
  if (e && !e.versions.some(v => v.id === selectedVersion)) selectedVersion = e.versions.at(-1)?.id || '';
  localStorage.setItem('review-lab-effect', activeId || '');
  localStorage.setItem('review-lab-tab', tab);
  localStorage.setItem('review-lab-version', selectedVersion);
  const links = state.data.effects.map(item => {
    const openMarks = (item.marks ?? []).filter(m => m.status === 'open').length;
    const desc = item.demo
      ? 'Demo'
      : `${item.tasks.length} task${item.tasks.length === 1 ? '' : 's'}${openMarks > 0 ? ` · ${openMarks} mark${openMarks === 1 ? '' : 's'}` : ''}`;
    const tip = `${item.tasks.length} tasks in Work tab · ${openMarks} open marks in Inspect tab`;
    return `<button class="effect-link ${item.id === activeId ? 'active' : ''}" data-action="select-effect" data-id="${item.id}" title="${tip}"><span class="effect-dot"></span><span class="effect-initial" aria-hidden="true">${esc(item.name.trim()[0] || '?')}</span><span class="effect-name">${esc(item.name)}<small>${desc}</small></span></button>`;
  }).join('');
  const tabs = [['inspect', 'Inspect'], ['work', 'Work']];
  const storage = `<details class="storage-note"><summary>Local Storage</summary><p>${esc(config.dataRoot)}. Media files are copied locally; source files are never moved. Technical, visual and performance records are tracked separately.</p></details>`;
  const counts = { open: 0, fixed: 0, accepted: 0 }; (e?.marks ?? []).forEach(m => counts[m.status]++);
  const markSummary = e && (e.marks ?? []).length ? `<span class="mark-sum"><span class="open">${counts.open} open</span><span class="fixed">${counts.fixed} in review</span><span class="accepted">${counts.accepted} accepted</span></span>` : '';
  const tabNav = e ? `<nav class="tabs top-tabs" aria-label="Sections">${tabs.map(([key, label]) => `<button class="tab ${tab === key ? 'active' : ''}" data-action="tab" data-id="${key}" aria-current="${tab === key ? 'page' : 'false'}">${label}</button>`).join('')}</nav>` : '';
  app.innerHTML = `<div class="shell${sideCollapsed ? ' collapsed' : ''}"><aside class="sidebar"><div class="brand"><div class="brand-mark">${icon('logo', 20)}</div><div class="brand-name"><strong>VFX Review Lab</strong></div>${button('toggle-sidebar', sideCollapsed ? icon('expand', 14) : icon('collapse', 14), `class="collapse-btn" aria-label="${sideCollapsed ? 'Expand' : 'Collapse'} sidebar" title="${sideCollapsed ? 'Expand' : 'Collapse'} sidebar"`)}</div><div class="project-block"><div class="eyebrow">Unreal Project</div>${config.ueProject ? `<strong title="${esc(config.ueProject.path)}">${esc(config.ueProject.name)}</strong><small class="project-path">${esc(config.projectRoot)}</small>` : `<strong>${esc(state.data.projectName)}</strong>${button('project-name', 'Rename', 'class="button ghost"')}`}</div><div><div class="sidebar-heading"><span class="eyebrow">Effects</span>${button('new-effect', icon('add', 14), 'class="icon-button" aria-label="Create Effect" title="Create Effect"')}</div><nav class="effect-list" aria-label="Effects">${links || '<small>No effects</small>'}</nav></div></aside><main class="main"><header class="topbar"><div class="top-left"><div class="breadcrumb">${esc(e?.name || 'Effect')}</div>${tabNav}${markSummary}</div><div class="top-actions"><span class="save-state">rev ${state.revision}</span>${e ? button('edit-effect', `${icon('edit', 14)} <span>Brief</span>`, 'title="Edit effect brief"') : ''}${button('reload', `${icon('reload', 14)} <span>Reload</span>`, 'title="Reload workspace"')}${button('import', `${icon('import', 14)} <span>Import</span>`, 'title="Import JSON workspace"')}${button('export', `${icon('export', 14)} <span>Export</span>`, 'title="Export JSON workspace"')}${e && tab === 'inspect' ? button('archive-effect', `${icon('archive', 14)} <span>Archive & Finalize…</span>`, 'class="danger-ghost" title="Archive and finalize effect"') : ''}</div></header><div class="content${tab === 'inspect' ? ' wide' : ''}">${e ? `${tab === 'inspect' ? '' : `<div class="title-row"><h1>${esc(e.name)}</h1></div>`}${e.demo ? '<div class="demo-banner"><strong>Demonstration Example</strong><span>Not an active project task.</span></div>' : ''}${tab === 'inspect' ? '' : '<p class="status-note">Status updated manually. Not automatically synced with workers.</p>'}${tab === 'inspect' ? inspectorView() : tab === 'work' ? workView(e) : tab === 'review' ? reviewView(e) : referenceView(e)}` : `<div class="empty"><h1>No Effects</h1>${button('new-effect', `${icon('add', 14)} <span>Create Effect</span>`, 'class="button primary"')}</div>`}${tab === 'inspect' ? '' : storage}</div></main></div>`;
  if (tab === 'reference') referenceTools();
  if (tab === 'inspect' && e) mountInspector(document, { effect: e, api, commit, toast, showForm, f, revision: () => state.revision, replaceState: next => { state = next; render(); } });
  wireMedia();
}
function referenceTools() {
  const grid = document.querySelector('.overview-grid');
  if (!grid) return;
  grid.classList.add('reference-layout');
  grid.classList.toggle('brief-collapsed', briefCollapsed);
  const brief = grid.querySelector(':scope > section');
  brief.id = 'reference-brief';
  brief.hidden = briefCollapsed;
  const header = grid.querySelector('.panel-header');
  const actions = document.createElement('div');
  actions.className = 'card-actions';
  actions.append(header.querySelector('[data-action="upload-reference"]'));
  actions.insertAdjacentHTML('beforeend', button('toggle-brief', briefCollapsed ? 'Open Brief' : 'Collapse Brief', `aria-controls="reference-brief" aria-expanded="${!briefCollapsed}"`));
  header.append(actions);
  const media = grid.querySelector('#ref-media');
  if (!media) return;
  const video = media instanceof HTMLVideoElement;
  const loopKey = `review-lab-loop:${media.dataset.mediaKey}`;
  let restoredLoop;
  try {
    const saved = JSON.parse(localStorage.getItem(loopKey) || 'null');
    if (saved && [saved.a, saved.b].every(t => t === null || (Number.isFinite(t) && t >= 0))) restoredLoop = { a: saved.a, b: saved.b, enabled: saved.enabled === true && saved.a !== null && saved.b > saved.a };
  } catch { /* Keep invalid browser state out of playback. */ }
  const loop = referenceLoops.get(media.dataset.mediaKey) || restoredLoop || { a: null, b: null, enabled: false };
  referenceLoops.set(media.dataset.mediaKey, loop);
  const toolbar = document.createElement('div');
  toolbar.className = 'reference-toolbar';
  toolbar.setAttribute('role', 'group');
  toolbar.setAttribute('aria-label', 'Reference review tools');
toolbar.innerHTML = `${button('mark-reference', 'Mark Timestamp')}${button('capture-reference', 'Capture Frame')}<label><input type="checkbox" id="annotate" ${annotate ? 'checked' : ''}> Mark ROI</label>${video ? `<div class="loop-tools">${button('loop-a', 'Set A')}${button('loop-b', 'Set B')}${button('loop-toggle', 'Loop A–B', `aria-pressed="${loop.enabled}"`)}${button('loop-clear', 'Clear Loop')}<output class="loop-range" aria-live="polite"></output></div>` : ''}<span class="reference-tool-hint">${video ? 'Timestamp driven by video; loop points do not guarantee exact frame boundaries.' : 'Static image: note at 00:00.'} Drag on image when ROI mode is active. Captured frame is saved with note when you click Save.</span>`;
  media.closest('.media-stage').after(toolbar);
  const timeline = document.createElement('div');
  if (video) {
    timeline.className = 'reference-timeline';
    timeline.innerHTML = `<div class="timeline-track"><span class="timeline-selection" hidden></span><input class="timeline-seek" type="range" min="0" max="1" step="0.001" value="0" aria-label="Seek reference video"><button class="timeline-marker marker-a" type="button" hidden aria-label="Seek to mark A">A</button><button class="timeline-marker marker-b" type="button" hidden aria-label="Seek to mark B">B</button></div><output class="timeline-clock"></output>`;
    toolbar.before(timeline);
    timeline.querySelector('input').addEventListener('input', event => { media.pause(); media.currentTime = Number(event.target.value); });
    for (const key of ['a','b']) timeline.querySelector(`.marker-${key}`).addEventListener('click', () => { media.pause(); media.currentTime = loop[key]; });
  }
  const updateTimeline = () => {
    if (!video || !Number.isFinite(media.duration) || media.duration <= 0) return;
    const duration = media.duration;
    const seek = timeline.querySelector('input');
    seek.max = duration; seek.value = media.currentTime;
    timeline.querySelector('.timeline-clock').textContent = `${timeLabel(media.currentTime)} / ${timeLabel(duration)}`;
    for (const key of ['a','b']) {
      const marker = timeline.querySelector(`.marker-${key}`);
      marker.hidden = loop[key] === null;
      if (!marker.hidden) {
        marker.style.left = `${Math.max(2, Math.min(98, loop[key] / duration * 100))}%`;
        marker.title = `${key.toUpperCase()} · ${timeLabel(loop[key])}`;
        marker.setAttribute('aria-label', `Seek to mark ${key.toUpperCase()} ${timeLabel(loop[key])}`);
      }
    }
    const selection = timeline.querySelector('.timeline-selection');
    selection.hidden = !(loop.a !== null && loop.b !== null && loop.b > loop.a);
    if (!selection.hidden) { selection.style.left = `${loop.a / duration * 100}%`; selection.style.width = `${(loop.b - loop.a) / duration * 100}%`; }
  };
  const updateLoop = () => {
    const output = toolbar.querySelector('.loop-range');
    if (output) output.textContent = `A ${loop.a === null ? '—' : timeLabel(loop.a)} · B ${loop.b === null ? '—' : timeLabel(loop.b)}`;
    const toggle = toolbar.querySelector('[data-action="loop-toggle"]');
    if (toggle) { toggle.disabled = !(loop.a !== null && loop.b !== null && loop.b > loop.a); toggle.setAttribute('aria-pressed', String(loop.enabled)); }
    updateTimeline();
  };
  toolbar.addEventListener('click', event => {
    const action = event.target.closest('[data-action]')?.dataset.action;
    if (!action?.startsWith('loop-')) return;
    if (action === 'loop-clear') { loop.a = null; loop.b = null; loop.enabled = false; }
    else if (action === 'loop-toggle') { loop.enabled = !loop.enabled; if (loop.enabled) media.currentTime = loop.a; }
    else { loop[action === 'loop-a' ? 'a' : 'b'] = media.currentTime; loop.enabled = false; }
    localStorage.setItem(loopKey, JSON.stringify(loop));
    updateLoop();
  });
  if (video) media.addEventListener('timeupdate', () => {
    if (loop.enabled && !media.paused && (media.currentTime >= loop.b || media.currentTime < loop.a)) media.currentTime = loop.a;
    updateTimeline();
  });
  if (video) media.addEventListener('loadedmetadata', () => {
    if ((loop.a !== null && loop.a > media.duration) || (loop.b !== null && loop.b > media.duration)) { loop.a = null; loop.b = null; loop.enabled = false; localStorage.removeItem(loopKey); }
    updateLoop();
  });
  if (video) { media.addEventListener('seeked', updateTimeline); media.addEventListener('loadeddata', updateTimeline); }
  if (video) media.addEventListener('ended', () => {
    if (loop.enabled) { media.currentTime = loop.a; media.play().catch(error => toast(error.message, true)); }
  });
  updateLoop();
}
async function captureReference() {
  const media = document.querySelector('#ref-media');
  const video = media instanceof HTMLVideoElement;
  if (!media || (video ? media.readyState < 2 : !media.complete)) throw new Error('Wait for image or video to finish loading before capturing.');
  if (video) media.pause();
  const canvas = document.createElement('canvas');
  canvas.width = video ? media.videoWidth : media.naturalWidth;
  canvas.height = video ? media.videoHeight : media.naturalHeight;
  if (!canvas.width || !canvas.height) throw new Error('Image or video does not have valid dimensions.');
  canvas.getContext('2d').drawImage(media, 0, 0);
  const blob = await new Promise(resolve => canvas.toBlob(resolve, 'image/png'));
  if (!blob) throw new Error('Failed to create frame capture.');
  const file = new File([blob], `reference-${activeId}-${(media.currentTime || 0).toFixed(3)}s.png`, {type:'image/png'});
  noteForm(undefined, {target:'reference',time:media.currentTime || 0,frameFile:file,sourceMediaId:media.dataset.mediaKey});
}
function referenceView(e) {
  const summary = workSummary(e);
  const layers = e.layers.map(l => `<article class="layer-block"><div class="layer-row-top"><h3>${esc(l.name)}</h3>${button('edit-layer', 'Edit', `data-id="${l.id}"`)}</div><p>${esc(l.goal || 'No goal recorded')}</p><p><strong>Observation:</strong> ${esc(l.observation || 'None')}</p><p><strong>Hypothesis:</strong> ${esc(l.hypothesis || 'None')}</p><p class="muted">${esc(routeLabels[l.route] || l.route)} · ${esc(confidenceLabels[l.confidence] || 'Untested')}</p><details><summary>Implementation Details</summary><div class="stack">${detail('Role', roleLabels[l.role] || l.role)}${detail('Adjustable Parameters', l.adjustable)}${detail('Source Tool', l.sourceTool)}${detail('Outputs', l.outputs)}${detail('Rationale', l.reason)}${detail('Alternative Routes', l.alternative)}${detail('Risks / Limits', l.risk)}${detail('Experiment', l.experiment)}</div></details></article>`).join('');
  const openHypotheses = summary.hypotheses.map(item => `<li>${esc(item.name)} · ${esc(routeLabels[item.route] || item.route)} · ${esc(confidenceLabels[item.confidence] || 'Untested')}</li>`).join('');
  return `<div class="grid overview-grid"><div>${referencePanel(e)}</div><section class="panel"><div class="panel-header"><h2>Brief</h2>${button('edit-effect', 'Edit')}</div><div class="panel-body"><div class="brief-item"><div class="eyebrow">Goal</div><p class="description">${esc(e.brief || 'None')}</p></div><div class="brief-item"><div class="eyebrow">Must Keep</div><p class="description">${esc(e.mustKeep || 'None')}</p></div><details><summary>Brief Details</summary><div class="stack">${detail('Primary Action', e.primary)}${detail('Timing', e.timing)}${detail('Flexible', e.flexible)}${detail('Reference Source', e.referenceSource)}${detail('Provenance', e.provenance)}${detail('Visual Breakdown', e.breakdownStatus === 'reviewed' ? `Reviewed · ${e.breakdownReviewer}` : 'Draft')}</div></details></div></section></div><section class="stack-section"><div class="section-heading"><h2>Visual Layers</h2>${button('new-layer', '+ Visual Layer', 'class="button primary"')}</div>${layers || '<p class="work-empty">No visual layers defined.</p>'}</section><section class="stack-section"><div class="section-heading"><h2>Open Hypotheses</h2></div>${openHypotheses ? `<ul class="hypothesis-list">${openHypotheses}</ul>` : '<p class="work-empty">No open hypotheses.</p>'}</section><section class="stack-section"><div class="section-heading"><h2>Reference Notes</h2>${button('new-note', '+ Note')}</div>${notesView(e, 'reference')}</section>`;
}
function workCard(e, task) {
  const gaps = cardGaps(e, task);
  const layer = e.layers.find(l => l.id === task.layerId);
  const dependency = e.tasks.find(item => item.id === task.dependencyId);
  return `<article class="work-card ${gaps.length ? 'has-gap' : ''}"><h3>${esc(task.title)}</h3><p>${esc(task.owner || 'Unassigned')} · ${esc(layer?.name || 'Effect')}</p>${task.acceptance?.trim() ? `<p>${esc(task.acceptance)}</p>` : ''}<p class="muted">${task.evidence?.trim() ? 'Evidence attached' : 'No evidence'}</p>${task.status === 'blocked' && task.blocker?.trim() ? `<p>${esc(task.blocker)}</p>` : ''}${dependency ? `<p class="muted">Dependency: ${esc(dependency.title)} · ${esc(statusLabels[dependency.status] || '')}</p>` : ''}${gaps.map(code => `<p class="gap-note">${esc(gapLabel(code))}</p>`).join('')}<div class="card-actions">${button('edit-task', 'Edit', `data-id="${task.id}"`)}${button('worker-brief', 'Worker Brief', `data-id="${task.id}"`)}</div></article>`;
}
function workGroup(title, tasks, e, empty) {
  return `<section class="work-group"><h2>${esc(title)}</h2>${tasks.length ? `<div class="work-list">${tasks.map(task => workCard(e, task)).join('')}</div>` : `<p class="work-empty">${esc(empty)}</p>`}</section>`;
}
function workView(e) {
  const summary = workSummary(e);
  const claims = summary.review.concat(summary.done).filter(task => task.evidence?.trim());
  const verified = e.versions.filter(version => version.visual === 'approved' || version.technical === 'verified_pass' || version.performance === 'measured');
  return `<section class="stack-section work-intro"><div class="section-heading"><h2>Overview</h2>${button('new-task', '+ Task', 'class="button primary"')}</div>${e.referenceMediaId || (e.sequences ?? []).some(x => x.role === 'reference') ? '' : '<p class="gap-note">No reference image or video loaded.</p>'}</section><div class="work-groups">${workGroup('In Progress', summary.active, e, 'None')}${workGroup('Blocked', summary.blocked, e, 'None')}${workGroup('In Review', summary.review, e, 'None')}${workGroup('Planned', summary.planned, e, 'None')}</div><details class="done-fold"><summary>Completed with Evidence</summary><p class="work-empty">This label does not denote visual approval.</p>${summary.done.length ? `<div class="work-list">${summary.done.map(task => workCard(e, task)).join('')}</div>` : '<p class="work-empty">None.</p>'}</details><div class="claim-split"><p><strong>Worker reports:</strong> ${claims.length ? esc(claims.map(task => task.title).join(', ')) : 'No reports with attached evidence.'}</p><p><strong>Recorded on versions:</strong> ${verified.length ? esc(verified.map(version => `${version.name}: visual ${visualLabels[version.visual]}`).join(', ')) : 'No version evaluations recorded.'}</p></div>`;
}
function reviewView(e) {
  const v = e.versions.find(v => v.id === selectedVersion);
  const versionPicker = v ? `<select id="version-select" class="review-select" aria-label="Select version">${e.versions.map(x => `<option value="${x.id}" ${x.id === v.id ? 'selected' : ''}>${esc(x.name)}</option>`).join('')}</select>` : pill('No version');
  const verification = v ? `<div class="review-status">
    <div class="status-line">Technical ${pill(techLabels[v.technical],v.technical==='verified_pass'?'green':v.technical==='failed'?'red':'amber')}</div>
    <div class="status-line">Visual ${pill(visualLabels[v.visual],v.visual==='approved'?'green':'amber')}</div>
    <div class="status-line">Performance ${pill(perfLabels[v.performance],v.performance==='measured'?'green':'amber')}</div>
    ${detail('Changes',v.changes)}${detail('Evidence & Logs',v.evidence)}${detail('Reviewer',v.reviewer)}${detail('Camera, Hardware & Test Conditions',v.conditions)}
    <p class="warn-text">Reviewer name is a manual entry, not an identity authentication.</p></div>` : '<p class="muted">Create a version and import result media to begin. App does not self-verify visual quality.</p>';
  return `<div class="section-heading"><div><h2>Version Review</h2><p>Evaluate result images and videos. Valid graph or compiling does not prove visual quality.</p></div>${button('new-version','+ Version','class="button primary"')}</div>
    <div class="review-flow"><div class="grid review-grid ${comparison === 'overlay' ? 'overlay-view' : ''}" style="--overlay-opacity:${overlayOpacity}">
      <section class="panel"><div class="panel-header"><h2>Reference</h2>${button('upload-reference','+ Import File')}</div>${mediaStage(e.referenceMediaId,'ref','No reference image or video loaded')}</section>
      <section class="panel"><div class="panel-header"><h2>Result</h2>${versionPicker}${v ? button('upload-version','Import Result') : ''}</div>${mediaStage(v?.mediaId,'result','Awaiting first version')}</section>
    </div>
    <div class="review-toolbar"><label><input type="checkbox" id="annotate" ${annotate?'checked':''} ${comparison==='overlay'?'disabled':''}> Mark ROI</label>${button('new-note','+ Note or Review')}${v ? `${button('edit-version','Edit Version')}${button('align','Align by Offset')}<span class="muted">Offset: ${v.offset.toFixed(2)}s</span>` : ''}</div>
    <div class="review-toolbar transport"><label><input type="checkbox" id="linked" ${linked?'checked':''}> Link Playback</label>${button('play-pair',`${icon('play',14)} Play Both`)}${button('pause-pair',`${icon('pause',14)} Pause Both`)}${button('step-back',`${icon('prev',14)} Step Back`)}${button('step-forward',`Step Forward ${icon('next',14)}`)}<label>Frames per second <input id="step-fps" type="number" min="1" max="240" step="0.001" value="${stepFps}"></label><label>Comparison <select id="comparison"><option value="side" ${comparison==='side'?'selected':''}>Side by side</option><option value="overlay" ${comparison==='overlay'?'selected':''}>Overlay</option></select></label>${comparison==='overlay'?`<label>Result Opacity <input id="overlay-opacity" type="range" min="0" max="1" step="0.01" value="${overlayOpacity}"></label>`:''}</div>
    <p class="annotation-hint">${comparison==='overlay'?'Reference is underneath, result is overlaid on top. Choose Side by side to mark regions. ':''}When playing linked, the result video aligns with reference time plus configured offset. Stepping is calculated from the user-entered FPS (e.g. 24 fps = 0.042s step), not hardware frame ticks.</p>
    <div class="review-footer"><section class="panel"><div class="panel-header"><h2>Notes and Evidence</h2>${pill(`${e.notes.length} notes`)}</div><div class="panel-body">${notesView(e)}</div></section><section class="panel"><div class="panel-header"><h2>Verification</h2>${v?button('edit-version','Update'):''}</div><div class="panel-body">${verification}</div></section></div></div>`;
}
function notesView(e, target) {
  const notes = e.notes.filter(n => !target || n.target === target).slice().reverse();
  if (!notes.length) return '<div class="empty"><p>No notes yet. Add observations, hypotheses, or timestamped feedback.</p></div>';
  return notes.map(n => `<article class="note"><div class="note-header">${button('seek-note', timeLabel(n.time), `data-id="${n.id}" class="time-button"`)}${pill({ observation:'Observation', hypothesis:'Hypothesis', feedback:'Feedback' }[n.kind])}<span>${esc(n.author)}</span><span>· ${esc(n.target === 'reference' ? 'Reference' : e.versions.find(v => v.id === n.target)?.name || 'Result')}</span>${n.region ? `<span class="region-tag">${icon('mark', 12)} Has ROI mark</span>` : ''}${button('edit-note','Edit / Re-evaluate', `data-id="${n.id}" class="button ghost"`)}</div><p>${esc(n.text)}</p>${n.frameMediaId ? `<a href="/api/media/${encodeURIComponent(n.frameMediaId)}" target="_blank" rel="noopener"><img class="note-frame" src="/api/media/${encodeURIComponent(n.frameMediaId)}" alt="Reference frame at ${timeLabel(n.time)}"></a><p class="muted">Frame captured at ${timeLabel(n.time)} · source ${esc(mediaById(n.sourceMediaId)?.name || n.sourceMediaId)}</p>` : ''}${n.kind==='feedback'?`<div class="feedback-trail">${pill(feedbackLabels[n.reviewStatus||'open'],n.reviewStatus==='resolved'?'green':'amber')}${e.tasks.filter(t=>t.noteId===n.id).map(t=>button('edit-task',`Task: ${esc(t.title)} · ${statusLabels[t.status]}`,`data-id="${t.id}"`)).join('')}${button('task-from-note','+ Task from feedback',`data-id="${n.id}"`)}${n.resolvedVersionId?button('show-version',`Verify on ${esc(e.versions.find(v=>v.id===n.resolvedVersionId)?.name)}`,`data-id="${n.resolvedVersionId}"`):''}</div>${n.reviewEvidence?`<p class="muted">${esc(n.reviewAuthor)}: ${esc(n.reviewEvidence)}</p>`:''}`:''}</article>`).join('');
}

const f = (name,label,type='text',options={}) => ({ name,label,type,...options });
function fieldControl(field, values) {
  const value = values[field.name] ?? '';
  let control;
  if (field.type === 'select') control = `<select name="${field.name}">${field.options.map(option => { const [key, label] = Array.isArray(option) ? option : [option, option]; return `<option value="${esc(key)}" ${String(value) === String(key) ? 'selected' : ''}>${esc(label)}</option>`; }).join('')}</select>`;
  else if (field.type === 'textarea') control = `<textarea name="${field.name}" maxlength="8000" ${field.required ? 'required' : ''}>${esc(value)}</textarea>`;
  else control = `<input name="${field.name}" type="${field.type}" value="${esc(value)}" ${field.required ? 'required' : ''} ${field.type === 'number' ? `step="0.01" min="${field.min ?? 0}" max="86400"` : 'maxlength="8000"'}>`;
  return `<label class="field ${field.wide ? 'wide' : ''}">${esc(field.label)}${control}${field.help ? `<div class="field-help">${esc(field.help)}</div>` : ''}</label>`;
}
function showForm(title, description, fields, values, submit) {
  const visible = fields.filter(field => !field.fold);
  const context = fields.filter(field => field.fold === 'context');
  const extra = fields.filter(field => field.fold === 'details');
  const contextOpen = ['blocked', 'review', 'done'].includes(values.status) || values.blocker?.trim() || values.evidence?.trim();
  content.innerHTML = `<div class="dialog-heading"><h2>${esc(title)}</h2>${description ? `<p>${esc(description)}</p>` : ''}</div><div class="form-grid">${visible.map(field => fieldControl(field, values)).join('')}${context.length ? `<details id="form-context" class="form-fold" ${contextOpen ? 'open' : ''}><summary>Evidence & Blocker Context</summary><div class="form-grid">${context.map(field => fieldControl(field, values)).join('')}</div></details>` : ''}${extra.length ? `<details class="form-group"><summary>Details</summary><div class="form-grid">${extra.map(field => fieldControl(field, values)).join('')}</div></details>` : ''}</div>`;
  content.querySelector('select[name=status]')?.addEventListener('change', event => {
    const context = content.querySelector('#form-context');
    if (context && ['blocked', 'review', 'done'].includes(event.target.value)) context.open = true;
  });
  document.querySelector('#form-error').textContent = '';
  document.querySelector('#refresh-conflict').hidden = true;
  onSubmit = submit;
  dialog.showModal();
}
function effectForm(isNew) {
  const e = currentEffect();
  const fields = [f('name','Name','text',{ required:true,wide:true }), f('brief','Goal / Brief','textarea',{ wide:true }), f('mustKeep','Must Keep','textarea',{ wide:true }), f('primary','Primary Action','textarea',{ fold:'details' }), f('timing','Timing','textarea',{ fold:'details' }), f('flexible','Flexible Areas','textarea',{ fold:'details' }), f('referenceSource','Reference Source','text',{ wide:true, fold:'details' }), f('provenance','Provenance & Methodology','textarea',{ wide:true, fold:'details' }), f('breakdownStatus','Visual Breakdown','select',{ fold:'details', options:[['draft','Draft'],['reviewed','Reviewed']] }), f('breakdownReviewer','Breakdown Reviewer','text',{ fold:'details', help:'Required when marked as reviewed.' })];
  const values = isNew ? { breakdownStatus:'draft', brief:'', primary:'', timing:'', mustKeep:'', flexible:'', referenceSource:'', provenance:'', breakdownReviewer:'' } : e;
  showForm(isNew ? 'Create Effect' : 'Effect Brief', '', fields, values, async data => {
    if (!data.name.trim()) throw new Error('Effect name required.');
    const id = isNew ? uid() : e.id;
    await commit(workspace => {
      if (isNew) workspace.effects.push({ ...data, id, demo:false, referenceMediaId:null, layers:[],tasks:[],versions:[],notes:[] });
      else Object.assign(workspace.effects.find(x => x.id === id), data);
    });
    activeId = id; render();
  });
}
function layerForm(id) {
  const e = currentEffect(); const existing = e.layers.find(l => l.id === id);
  const fields = [f('name','Name','text',{required:true}), f('goal','Goal','textarea',{wide:true}), f('observation','Observation','textarea'), f('hypothesis','Hypothesis','textarea'), f('route','Implementation Route','select',{options:routeOptions.map(key => [key, routeLabels[key]])}), f('role','Role','select',{fold:'details',options:Object.entries(roleLabels)}), f('confidence','Implementation Confidence','select',{fold:'details',options:[['untested','Untested'],['inspected','Inspected'],['tested','Tested']]}), f('adjustable','Adjustable Parameters','textarea',{fold:'details',wide:true}), f('sourceTool','Source Tool','text',{fold:'details'}), f('outputs','Outputs','text',{fold:'details'}), f('reason','Rationale','textarea',{fold:'details'}), f('alternative','Alternative Route','textarea',{fold:'details'}), f('risk','Limits & Risks','textarea',{fold:'details'}), f('experiment','Experiment','textarea',{fold:'details'})];
  showForm(existing ? 'Edit Visual Layer' : 'Add Visual Layer', '', fields, existing || {role:'Primary',route:'Undecided',confidence:'untested',goal:'',observation:'',hypothesis:'',adjustable:'',sourceTool:'',outputs:'',reason:'',alternative:'',risk:'',experiment:''}, async data => {
    await commit(workspace => { const target = effectIn(workspace); if (existing) Object.assign(target.layers.find(l => l.id === id), data); else target.layers.push({id:uid(),...data}); });
  });
}
function taskForm(id, draft = {}) {
  const e = currentEffect(); const existing = e.tasks.find(t => t.id === id);
  const fields = [f('title','Title','text',{required:true,wide:true}),f('owner','Assignee / Owner'),f('layerId','Visual Layer','select',{options:[['','Entire Effect'],...e.layers.map(l => [l.id,l.name])]}),f('acceptance','Acceptance Criteria','textarea',{wide:true}),f('status','Status','select',{options:Object.entries(statusLabels)}),f('blocker','Blocker Reason','textarea',{fold:'context'}),f('evidence','Evidence','textarea',{fold:'context',help:'Required when closing task. Does not self-approve visual quality.'}),f('dependencyId','Dependency','select',{fold:'details',options:[['','None'],...e.tasks.filter(t => t.id !== id).map(t => [t.id,t.title])]}),f('versionId','Version','select',{fold:'details',options:[['','Unassigned'],...e.versions.map(v => [v.id,v.name])]})];
  fields.push(f('noteId','Original Feedback','select',{fold:'details',options:[['','None'],...e.notes.filter(n=>n.kind==='feedback').map(n=>[n.id,`${timeLabel(n.time)} · ${n.text.slice(0,90)}`])]}));
  showForm(existing ? 'Edit Task' : 'Create Task', 'Task completion does not equate to visual approval.', fields, existing || {status:'planned',owner:'',acceptance:'',blocker:'',evidence:'',...draft}, async data => {
    for (const key of ['layerId','dependencyId','versionId','noteId']) data[key] ||= null;
    await commit(workspace => { const target = effectIn(workspace); if (existing) Object.assign(target.tasks.find(t => t.id === id),data); else target.tasks.push({id:uid(),...data}); });
  });
}
function versionForm(id) {
  const e = currentEffect(); const existing = e.versions.find(v => v.id === id);
  const fields = [f('name','Version Name','text',{required:true,wide:true}),f('changes','What changed?','textarea',{wide:true}),f('technical','Technical','select',{options:Object.entries(techLabels)}),f('visual','Visual','select',{options:Object.entries(visualLabels)}),f('performance','Performance','select',{options:Object.entries(perfLabels)}),f('reviewer','Reviewer')];
  fields.push(f('evidence','Evidence, log paths & metrics','textarea',{wide:true}), f('conditions','Camera, hardware & test conditions','textarea',{wide:true}), f('offset','Time offset relative to reference (seconds)','number',{min:-86400,help:'Result video time equals reference time plus offset. This alignment does not guarantee frame-exact matching.'}));
  const values = existing || {name:`v${String(e.versions.length+1).padStart(2,'0')}`,technical:'unverified',visual:'unreviewed',performance:'unmeasured',offset:0};
  showForm(existing ? 'Evaluate and Edit Version' : 'Create Version', 'Statuses are independent. After creation, import result media via the button in the Result stage.', fields, values, async data => {
    data.offset = Number(data.offset); const versionId = existing?.id || uid();
    await commit(workspace => { const target = effectIn(workspace); if (existing) Object.assign(target.versions.find(v => v.id === id),data); else target.versions.push({id:versionId,...data,mediaId:null,createdAt:new Date().toISOString()}); });
    selectedVersion = versionId; tab='review'; render();
  });
}
function noteForm(id, draft = {}) {
  const e = currentEffect(); const existing = e.notes.find(n => n.id === id);
  const fields = [f('target','Associated with','select',{options:[['reference','Reference'],...e.versions.map(v => [v.id,v.name])]}),f('time','Timestamp in video (seconds)','number'),f('kind','Note Kind','select',{options:[['observation','Observation'],['hypothesis','Hypothesis'],['feedback','Feedback']]}),f('author','Author','text',{required:true}),f('text','Content','textarea',{required:true,wide:true})];
  fields.push(f('reviewStatus','Verification Status','select',{options:Object.entries(feedbackLabels)}),f('resolvedVersionId','Resolution Version','select',{options:[['','Unassigned'],...e.versions.map(v=>[v.id,v.name])]}),f('reviewAuthor','Reviewer'),f('reviewEvidence','Verification Results / Deficiencies','textarea',{wide:true,help:'Resolved feedback requires result media, reviewer, and evidence. Does not self-approve version visual status.'}));
  const defaults = {target:'reference',time:document.querySelector('#ref-media')?.currentTime || 0,kind:tab==='review'?'feedback':'observation',author:localStorage.getItem('review-lab-author') || '',region:null,...draft};
  const values = existing || defaults;
  showForm(existing ? 'Edit Note' : 'Add Note with Evidence', values.region ? 'Note preserves marked ROI normalized to image scale.' : 'Distinguish observations from hypotheses. Timestamp follows selected video.', fields, values, async data => {
    data.time = Number(data.time); data.resolvedVersionId ||= null; localStorage.setItem('review-lab-author',data.author);
    if ((values.frameFile || values.frameMediaId) && (data.target !== values.target || data.time !== values.time)) throw new Error('Frame capture is locked to the original timestamp and reference media. Re-capture if changing time.');
    if (values.frameFile && !values.frameUpload) values.frameUpload = await api('/api/media',{method:'POST',headers:{'X-File-Name':encodeURIComponent(values.frameFile.name),'Content-Type':'image/png'},body:values.frameFile});
    await commit(workspace => { const target = effectIn(workspace); const region = data.target === values.target ? values.region || null : null; if (values.frameUpload) workspace.media.push(values.frameUpload); const frame = values.frameUpload ? {frameMediaId:values.frameUpload.id,sourceMediaId:values.sourceMediaId} : {}; if (existing) Object.assign(target.notes.find(n => n.id === id),data,{region}); else target.notes.push({id:uid(),...data,region,...frame,createdAt:new Date().toISOString()}); });
  });
}

form.addEventListener('submit', async event => {
  event.preventDefault(); const submit = form.querySelector('[type=submit]'); submit.disabled=true;
  try { await onSubmit(Object.fromEntries(new FormData(form))); dialog.close(); }
  catch(e) { document.querySelector('#form-error').textContent=e.message; document.querySelector('#refresh-conflict').hidden = e.status !== 409; }
  finally { submit.disabled=false; }
});
document.querySelector('[data-close]').addEventListener('click',()=>dialog.close());
document.querySelector('#refresh-conflict').addEventListener('click',async()=>{
  try{state=await api('/api/workspace');document.querySelector('#refresh-conflict').hidden=true;document.querySelector('#form-error').textContent='Loaded latest data. Form retains your current input; verify before saving.';}
  catch(e){document.querySelector('#form-error').textContent=e.message;}
});
app.addEventListener('keydown', event => { if (event.target.classList.contains('task') && ['Enter',' '].includes(event.key)) { event.preventDefault(); event.target.click(); } });
app.addEventListener('click', async event => {
  const el = event.target.closest('[data-action]'); if (!el) return;
  const action = el.dataset.action; const id = el.dataset.id;
  try {
    if (action==='select-effect') { activeId=id; selectedVersion=''; selectedRegion=null; render(); }
    else if (action==='tab') { tab=id; selectedRegion=null; render(); }
    else if (action==='toggle-sidebar') { sideCollapsed=!sideCollapsed; localStorage.setItem('review-lab-side-collapsed', String(sideCollapsed)); render(); }
    else if (action==='archive-effect') inspectorArchive();
    else if (action==='new-effect') effectForm(true);
    else if (action==='edit-effect') effectForm(false);
    else if (action==='toggle-brief') {
      briefCollapsed = !briefCollapsed;
      localStorage.setItem('review-lab-brief-collapsed', String(briefCollapsed));
      document.querySelector('.reference-layout').classList.toggle('brief-collapsed', briefCollapsed);
      document.querySelector('#reference-brief').hidden = briefCollapsed;
      el.textContent = briefCollapsed ? 'Open Brief' : 'Collapse Brief';
      el.setAttribute('aria-expanded', String(!briefCollapsed));
    }
    else if (action==='mark-reference') { document.querySelector('#ref-media')?.pause?.(); noteForm(undefined, { target: 'reference' }); }
    else if (action==='capture-reference') await captureReference();
    else if (action==='new-layer'||action==='edit-layer') layerForm(id);
    else if (action==='new-task'||action==='edit-task') taskForm(id);
    else if (action==='worker-brief') openBrief(id);
    else if (action==='task-from-note') { const n=currentEffect().notes.find(n=>n.id===id);taskForm(undefined,{noteId:id,title:`Fix: ${n.text.slice(0,160)}`,acceptance:`Verify at ${timeLabel(n.time)}: ${n.text}`}); }
    else if (action==='show-version') { selectedVersion=id;tab='review';selectedRegion=null;render(); }
    else if (action==='new-version') versionForm();
    else if (action==='edit-version') versionForm(id || selectedVersion);
    else if (action==='new-note'||action==='edit-note') noteForm(id);
    else if (action==='project-name') showForm('Project Name','Display name only; does not rename Unreal project or storage path.',[f('projectName','Project Name','text',{required:true})],state.data, async data=>commit(w=>{w.projectName=data.projectName;}));
    else if (action==='upload-reference'||action==='upload-version') {
      if (action==='upload-version' && !selectedVersion) return versionForm();
      uploadTarget=action==='upload-reference'?'reference':selectedVersion;
      document.querySelector('#media-upload').click();
    }
    else if (action==='reload') { state=await api('/api/workspace'); render(); toast('Reloaded latest workspace data'); }
    else if (action==='export') {
      const blob = new Blob([JSON.stringify(state,null,2)],{type:'application/json'}); const url=URL.createObjectURL(blob); const a=document.createElement('a');a.href=url;a.download='review-lab-workspace.json';a.click();setTimeout(()=>URL.revokeObjectURL(url),2000);toast(`JSON export contains metadata only. Media is stored at ${config.dataRoot}/media`);
    }
    else if (action==='import') document.querySelector('#workspace-import').click();
    else if (action==='align') {
      const ref=document.querySelector('#ref-media');const result=document.querySelector('#result-media');const v=currentEffect().versions.find(v=>v.id===selectedVersion);
      if (!(ref instanceof HTMLVideoElement) || !(result instanceof HTMLVideoElement) || !Number.isFinite(result.duration)) throw new Error('Wait for both videos to load duration before aligning.');
      ref.pause();result.pause();result.currentTime=Math.max(0,Math.min(result.duration,ref.currentTime+v.offset));
    }
    else if (['play-pair','pause-pair','step-back','step-forward'].includes(action)) {
      if (!pair) throw new Error('Requires two videos with loaded durations.');
      if(action==='pause-pair') pair.pause();
      else if(action==='play-pair') await pair.play();
      else pair.step(action==='step-back'?-1:1,stepFps);
    }
    else if (action==='seek-note') {
      const n=currentEffect().notes.find(n=>n.id===id); if (!n) return;
      tab=n.target==='reference' ? (tab==='review'?'review':'reference') : 'review'; if(n.target!=='reference') selectedVersion=n.target;
      selectedRegion={side:n.target==='reference'?'ref':'result',region:n.region};render();
      const media=document.querySelector(`#${selectedRegion.side}-media`);
      if(media instanceof HTMLVideoElement){const seek=()=>{media.pause();media.currentTime=Math.min(n.time,Number.isFinite(media.duration)?media.duration:n.time);};if(media.readyState)seek();else media.addEventListener('loadedmetadata',seek,{once:true});}
    }
  } catch(e) { toast(e.message,true); }
});
app.addEventListener('change',event=>{
  if(event.target.id==='linked'){linked=event.target.checked;render();}
  if(event.target.id==='comparison'){comparison=event.target.value;if(comparison==='overlay')annotate=false;render();}
  if(event.target.id==='step-fps'){const fps=Number(event.target.value);if(!Number.isFinite(fps)||fps<1||fps>240){event.target.value=stepFps;toast('Frames per second must be between 1 and 240.',true);}else stepFps=fps;}
  if(event.target.id==='version-select'){selectedVersion=event.target.value;selectedRegion=null;render();}
  if(event.target.id==='annotate'){annotate=event.target.checked;document.querySelectorAll('.annotation-surface').forEach(s=>{s.classList.toggle('enabled',annotate && Boolean(document.querySelector(`#${s.dataset.side}-media`)));if(!annotate&&!selectedRegion)s.replaceChildren();});}
});
app.addEventListener('input',event=>{if(event.target.id==='overlay-opacity'){overlayOpacity=Number(event.target.value);document.querySelector('.review-grid')?.style.setProperty('--overlay-opacity',overlayOpacity);}});
document.querySelector('#media-upload').addEventListener('change', async event=>{
  const file=event.target.files[0];event.target.value='';if(!file)return;
  const effectId=activeId;const target=uploadTarget;
  if(file.size>config.uploadLimit)return toast('File exceeds 150 MB limit.',true);
  toast('Uploading media to workspace…');
  try{
    const media=await api('/api/media',{method:'POST',headers:{'X-File-Name':encodeURIComponent(file.name),'Content-Type':'application/octet-stream'},body:file});
    await commit(data=>{data.media.push(media);const e=data.effects.find(e=>e.id===effectId);if(target==='reference')e.referenceMediaId=media.id;else e.versions.find(v=>v.id===target).mediaId=media.id;});
  }catch(e){toast(e.message,true);}
});
document.querySelector('#workspace-import').addEventListener('change',async event=>{
  const file=event.target.files[0];event.target.value='';if(!file)return;
  try{
    if(file.size>2*1024*1024)throw new Error('JSON file exceeds 2 MB limit.');
    const imported=JSON.parse(await file.text()); const data=imported.data || imported;
    showForm('Import Data from JSON','Replaces the current workspace. Previous snapshot is preserved in history. Referenced images and videos must already exist in local storage.',[f('confirmation','Type IMPORT to confirm','text',{required:true})],{},async fields=>{if(fields.confirmation!=='IMPORT')throw new Error('Type IMPORT exactly.');await commit(w=>{for(const key of Object.keys(w))delete w[key];Object.assign(w,data);});});
  }catch(e){toast(e.message,true);}
});

function imageBounds(stage,media){
  const rect=stage.getBoundingClientRect();const width=media instanceof HTMLVideoElement?media.videoWidth:media.naturalWidth;const height=media instanceof HTMLVideoElement?media.videoHeight:media.naturalHeight;
  if(!width||!height)return null;
  const scale=Math.min(rect.width/width,rect.height/height);const w=width*scale,h=height*scale;
  return {x:(rect.width-w)/2,y:(rect.height-h)/2,w,h,rect};
}
function drawBox(surface,bounds,region){
  surface.replaceChildren();if(!region||!bounds)return;
  const box=document.createElement('div');box.className='annotation-box';
  Object.assign(box.style,{left:`${bounds.x+region.x*bounds.w}px`,top:`${bounds.y+region.y*bounds.h}px`,width:`${region.w*bounds.w}px`,height:`${region.h*bounds.h}px`});surface.append(box);
}
function wireMedia(){
  document.querySelectorAll('video[data-media-key]').forEach(v => {
    const remember = () => { playback.set(`${v.id}:${v.dataset.mediaKey}`, v.currentTime); sessionStorage.setItem('review-lab-playback', JSON.stringify([...playback])); };
    v.addEventListener('timeupdate', remember); v.addEventListener('seeked', remember); v.addEventListener('pause', remember);
  });
  document.querySelectorAll('video[data-media-key]').forEach(v=>{const key=`${v.id}:${v.dataset.mediaKey}`;const restore=()=>{if(playback.has(key))v.currentTime=Math.min(playback.get(key),Number.isFinite(v.duration)?v.duration:0);};if(v.readyState)restore();else v.addEventListener('loadedmetadata',restore,{once:true});v.addEventListener('error',()=>toast('Could not play video. Check source file and encoding format (MP4 H.264 or WebM supported).',true),{once:true});});
  const ref=document.querySelector('#ref-media'),result=document.querySelector('#result-media');
  if(tab==='review'&&ref instanceof HTMLVideoElement&&result instanceof HTMLVideoElement){
    const version=currentEffect().versions.find(v=>v.id===selectedVersion);
    pair=linkVideos(ref,result,version.offset,message=>toast(message,true));
    ref.controls=!linked&&comparison!=='overlay';result.controls=!linked&&comparison!=='overlay';
  }
  document.querySelectorAll('.annotation-surface').forEach(surface=>{
    const side=surface.dataset.side;const stage=surface.parentElement;const media=stage.querySelector('img,video');if(!media)return;
    const redraw=()=>drawBox(surface,imageBounds(stage,media),selectedRegion?.side===side?selectedRegion.region:null);
    const observer=new ResizeObserver(redraw);observer.observe(stage);mediaObservers.push(observer);
    media.addEventListener(media instanceof HTMLVideoElement?'loadedmetadata':'load',redraw,{once:true});redraw();
    let start,bounds,region;
    const point=event=>({x:Math.max(0,Math.min(1,(event.clientX-bounds.rect.left-bounds.x)/bounds.w)),y:Math.max(0,Math.min(1,(event.clientY-bounds.rect.top-bounds.y)/bounds.h))});
    surface.addEventListener('pointerdown',event=>{if(!annotate)return;bounds=imageBounds(stage,media);if(!bounds)return;start=point(event);region=null;surface.setPointerCapture(event.pointerId);if(media instanceof HTMLVideoElement)media.pause();});
    surface.addEventListener('pointermove',event=>{if(!start)return;const end=point(event);region={x:Math.min(start.x,end.x),y:Math.min(start.y,end.y),w:Math.abs(start.x-end.x),h:Math.abs(start.y-end.y)};drawBox(surface,bounds,region);});
    surface.addEventListener('pointerup',()=>{if(!start)return;start=null;if(region&&region.w>.005&&region.h>.005)noteForm(undefined,{target:side==='ref'?'reference':selectedVersion,time:media.currentTime||0,region});});
    surface.addEventListener('pointercancel',()=>{start=null;redraw();});
  });
}

let briefText = '';
function openBrief(taskId) {
  const e = currentEffect();
  const task = e?.tasks.find(item => item.id === taskId);
  if (!task) return;
  const media = state.data.media.find(item => item.id === e.referenceMediaId) || null;
  const result = workerBrief({ effect: e, task, revision: state.revision, media });
  briefText = result.text;
  document.querySelector('#brief-text').textContent = result.text;
  document.querySelector('#brief-warnings').textContent = result.warnings.join(' · ');
  document.querySelector('#brief-dialog').showModal();
}
document.querySelector('#brief-close').addEventListener('click', () => document.querySelector('#brief-dialog').close());
document.querySelector('#brief-copy').addEventListener('click', async () => {
  try { await navigator.clipboard.writeText(briefText); toast('Copied brief to clipboard'); }
  catch { document.querySelector('#brief-text').focus(); toast('Could not copy automatically. Select text in box.', true); }
});
document.querySelector('#brief-download').addEventListener('click', () => {
  const blob = new Blob([briefText], { type: 'text/plain;charset=utf-8' });
  const url = URL.createObjectURL(blob);
  const link = document.createElement('a');
  link.href = url;
  link.download = 'worker-brief.txt';
  link.click();
  setTimeout(() => URL.revokeObjectURL(url), 2000);
});

try{config=await api('/api/config');if(config.ueProject)document.title=`${config.ueProject.name} · VFX Review Lab`;state=await api('/api/workspace');activeId=localStorage.getItem('review-lab-effect');render();}
catch(e){app.innerHTML=`<div class="loading">Could not open workspace<span>${esc(e.message)}</span></div>`;}
