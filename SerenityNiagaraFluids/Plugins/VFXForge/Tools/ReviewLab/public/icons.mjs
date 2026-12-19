// Custom Flat Design icon set for VFX Review Lab · Forge
// All icons designed on a 24x24 grid with 2px stroke, subtle corner rounding,
// and currentColor stroke to adapt to surrounding text and status colors.

export const icons = {
  // Brand mark / logo: Lens reticle + precision VFX spark core
  logo: `<rect x="3" y="3" width="18" height="18" rx="3"/><path d="M3 9h3M3 15h3M21 9h-3M21 15h-3M9 3v3M15 3v3M9 21v-3M15 21v-3"/><path d="M12 8l1 2.8 2.8 1.2-2.8 1.2-1 2.8-1-2.8-2.8-1.2 2.8-1.2z" fill="currentColor"/>`,

  // Playback transport controls
  play: `<polygon points="7 4 19 12 7 20 7 4" fill="currentColor"/>`,
  pause: `<rect x="6" y="5" width="4" height="14" rx="1" fill="currentColor"/><rect x="14" y="5" width="4" height="14" rx="1" fill="currentColor"/>`,
  prev: `<polyline points="15 18 9 12 15 6"/>`,
  next: `<polyline points="9 18 15 12 9 6"/>`,
  first: `<line x1="6" y1="5" x2="6" y2="19"/><polyline points="18 18 11 12 18 6"/>`,
  last: `<line x1="18" y1="5" x2="18" y2="19"/><polyline points="6 6 13 12 6 18"/>`,

  // Inspection & Annotation
  mark: `<path d="M4 8V5a1 1 0 0 1 1-1h3M16 4h3a1 1 0 0 1 1 1v3M4 16v3a1 1 0 0 0 1 1h3M16 20h3a1 1 0 0 0 1-1v-3"/><path d="M14.5 9.5l-5 5v2h2l5-5-2-2z"/>`,
  'note-frame': `<rect x="3" y="4" width="18" height="16" rx="2"/><line x1="7" y1="9" x2="17" y2="9"/><line x1="7" y1="13" x2="14" y2="13"/><line x1="7" y1="17" x2="11" y2="17"/>`,
  copy: `<rect x="8" y="8" width="12" height="12" rx="2"/><path d="M4 16c-1.1 0-2-.9-2-2V4c0-1.1.9-2 2-2h10c1.1 0 2 .9 2 2v2"/>`,

  // Zoom & View modes
  fit: `<polyline points="4 9 4 4 9 4"/><polyline points="20 9 20 4 15 4"/><polyline points="4 15 4 20 9 20"/><polyline points="20 15 20 20 15 20"/>`,
  '1to1': `<rect x="3" y="4" width="18" height="16" rx="2"/><path d="M7 10l1.5-1.5V15M15 10l1.5-1.5V15"/><circle cx="12" cy="11" r="0.75" fill="currentColor"/><circle cx="12" cy="14" r="0.75" fill="currentColor"/>`,
  side: `<rect x="3" y="5" width="8" height="14" rx="1.5"/><rect x="13" y="5" width="8" height="14" rx="1.5"/>`,
  wipe: `<rect x="3" y="4" width="18" height="16" rx="2"/><line x1="12" y1="4" x2="12" y2="20"/><polyline points="8 10 6 12 8 14"/><polyline points="16 10 18 12 16 14"/>`,
  diff: `<rect x="3" y="3" width="11" height="11" rx="1"/><rect x="10" y="10" width="11" height="11" rx="1"/><line x1="13" y1="7" x2="17" y2="7"/><line x1="7" y1="17" x2="7" y2="13"/>`,
  flip: `<path d="M4 8h12a3 3 0 0 1 3 3v1"/><polyline points="7 5 4 8 7 11"/><path d="M20 16H8a3 3 0 0 1-3-3v-1"/><polyline points="17 13 20 16 17 19"/>`,

  // Image Processing & Diagnostic
  clip: `<path d="M12 2c.8 3.2 3.5 5.5 3.5 8.5a6 6 0 1 1-12 0c0-3.5 3.2-5.7 3.5-8.5 1 2 2.2 3 3 3s1.5-1 2-3z"/>`,
  ev: `<circle cx="12" cy="12" r="9"/><line x1="7" y1="9" x2="11" y2="9"/><line x1="9" y1="7" x2="9" y2="11"/><line x1="13" y1="15" x2="17" y2="15"/><line x1="6" y1="18" x2="18" y2="6"/>`,
  channel: `<circle cx="12" cy="7" r="4"/><circle cx="8" cy="15" r="4"/><circle cx="16" cy="15" r="4"/>`,

  // Workspace Actions & UI
  close: `<line x1="18" y1="6" x2="6" y2="18"/><line x1="6" y1="6" x2="18" y2="18"/>`,
  add: `<line x1="12" y1="5" x2="12" y2="19"/><line x1="5" y1="12" x2="19" y2="12"/>`,
  collapse: `<polyline points="14 18 8 12 14 6"/><line x1="4" y1="5" x2="4" y2="19"/>`,
  expand: `<polyline points="10 18 16 12 10 6"/><line x1="20" y1="5" x2="20" y2="19"/>`,
  reload: `<path d="M20 11A8 8 0 0 0 6.3 6.3L4 4v6h6M4 13a8 8 0 0 0 13.7 4.7L20 20v-6h-6"/>`,
  import: `<path d="M12 3v12M7 10l5 5 5-5"/><path d="M4 17v2a2 2 0 0 0 2 2h12a2 2 0 0 0 2-2v-2"/>`,
  export: `<path d="M12 15V3M7 8l5-5 5 5"/><path d="M4 17v2a2 2 0 0 0 2 2h12a2 2 0 0 0 2-2v-2"/>`,
  archive: `<rect x="3" y="4" width="18" height="4" rx="1"/><path d="M5 8v10a2 2 0 0 0 2 2h10a2 2 0 0 0 2-2V8"/><line x1="10" y1="12" x2="14" y2="12"/>`,

  // Review & Task Status
  task: `<rect x="3" y="4" width="18" height="16" rx="2"/><polyline points="8 12 11 15 16 9"/>`,
  edit: `<path d="M14 3.5l6.5 6.5L7 23.5H1v-6L14 3.5z"/><line x1="12.5" y1="5" x2="19" y2="11.5"/>`,
  check: `<polyline points="20 6 9 17 4 12"/>`,
  reopen: `<path d="M3 10h10a5 5 0 0 1 5 5v1a5 5 0 0 1-5 5H6"/><polyline points="7 6 3 10 7 14"/>`,
  compare: `<rect x="3" y="4" width="8" height="16" rx="1.5"/><rect x="13" y="4" width="8" height="16" rx="1.5"/><circle cx="7" cy="12" r="1.5" fill="currentColor"/><circle cx="17" cy="12" r="1.5" fill="currentColor"/>`,
  sequences: `<rect x="3" y="4" width="18" height="16" rx="2"/><line x1="3" y1="9" x2="21" y2="9"/><line x1="3" y1="15" x2="21" y2="15"/><line x1="8" y1="4" x2="8" y2="9"/><line x1="16" y1="4" x2="16" y2="9"/><line x1="8" y1="15" x2="8" y2="20"/><line x1="16" y1="15" x2="16" y2="20"/>`,
  onset: `<line x1="5" y1="3" x2="5" y2="21"/><polygon points="5 4 17 9 5 14 5 4" fill="currentColor"/>`,
  filmstrip: `<rect x="2" y="6" width="20" height="12" rx="2"/><line x1="2" y1="10" x2="22" y2="10"/><line x1="2" y1="14" x2="22" y2="14"/><line x1="6" y1="6" x2="6" y2="10"/><line x1="10" y1="6" x2="10" y2="10"/><line x1="14" y1="6" x2="14" y2="10"/><line x1="18" y1="6" x2="18" y2="10"/><line x1="6" y1="14" x2="6" y2="18"/><line x1="10" y1="14" x2="10" y2="18"/><line x1="14" y1="14" x2="14" y2="18"/><line x1="18" y1="14" x2="18" y2="18"/>`,

  // Fallback
  help: `<circle cx="12" cy="12" r="9"/><path d="M9.09 9a3 3 0 0 1 5.83 1c0 2-3 3-3 3"/><line x1="12" y1="17" x2="12.01" y2="17"/>`
};

// Aliases for convenience across UI contexts
icons.accept = icons.check;
icons.delete = icons.close;
icons.plus = icons.add;
icons.fix = icons.edit;

export function icon(name, size = 16, className = '') {
  const body = icons[name] || icons.help;
  const cls = `vfx-icon vfx-icon-${name}${className ? ' ' + className : ''}`;
  return `<svg class="${cls}" width="${size}" height="${size}" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true">${body}</svg>`;
}

export function iconSvg(name, size = 24) {
  const body = icons[name] || icons.help;
  return `<?xml version="1.0" encoding="UTF-8"?>
<svg xmlns="http://www.w3.org/2000/svg" width="${size}" height="${size}" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round">
  ${body}
</svg>`;
}
