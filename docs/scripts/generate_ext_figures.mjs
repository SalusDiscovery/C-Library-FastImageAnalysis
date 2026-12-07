#!/usr/bin/env node
/**
 * generate_ext_figures.mjs
 *
 * Generates 6 crisp, publication-grade standalone vector SVG "master figures"
 * (one per Chrome Extension Settings section) for docs/CHROME_EXTENSION_GUIDE.md
 * and future in-extension Help tab embedding.
 *
 * Zero external dependencies — curves are computed directly from the exact
 * C++ engine equations in computers/lfa/src/lfa_computer.cpp.
 */

import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const __filename = fileURLToPath(import.meta.url);
const __dirname = path.dirname(__filename);
const OUT_DIR = path.resolve(__dirname, '../figures');
fs.mkdirSync(OUT_DIR, { recursive: true });

const FONT = '-apple-system, BlinkMacSystemFont, "Segoe UI", Roboto, Helvetica, Arial, sans-serif';
const MONO = 'ui-monospace, SFMono-Regular, Menlo, Monaco, Consolas, monospace';

const C = {
  bg: '#ffffff',
  panel: '#f8fafc',
  border: '#cbd5e1',
  borderLight: '#e2e8f0',
  ink: '#0f172a',
  sub: '#475569',
  muted: '#64748b',
  blue: '#0284c7',
  blueLight: '#e0f2fe',
  blueMid: '#38bdf8',
  teal: '#0d9488',
  tealLight: '#ccfbf1',
  green: '#16a34a',
  greenLight: '#dcfce7',
  amber: '#d97706',
  amberLight: '#fef3c7',
  red: '#dc2626',
  redLight: '#fee2e2',
  purple: '#7c3aed',
  purpleLight: '#ede9fe',
  magenta: '#be185d',
  magentaLight: '#fce7f3',
  slate: '#334155'
};

function esc(s) {
  return String(s).replace(/&/g, '&amp;').replace(/</g, '&lt;').replace(/>/g, '&gt;').replace(/"/g, '&quot;');
}

function svgWrap(w, h, title, body, defs = '') {
  return `<?xml version="1.0" encoding="UTF-8"?>
<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 ${w} ${h}" width="${w}" height="${h}" role="img" aria-label="${esc(title)}">
  <defs>
    <style>
      .t { font-family: ${FONT}; fill: ${C.ink}; }
      .sub { font-family: ${FONT}; fill: ${C.sub}; }
      .m { font-family: ${MONO}; fill: ${C.ink}; }
      .title { font-family: ${FONT}; font-size: 14px; font-weight: 700; fill: ${C.ink}; }
      .sec { font-family: ${FONT}; font-size: 11.5px; font-weight: 700; fill: ${C.ink}; }
      .lbl { font-family: ${FONT}; font-size: 10px; font-weight: 600; fill: ${C.ink}; }
      .sm { font-family: ${FONT}; font-size: 9.2px; fill: ${C.sub}; }
      .xs { font-family: ${FONT}; font-size: 8.5px; fill: ${C.muted}; }
      .badge { font-family: ${FONT}; font-size: 9px; font-weight: 700; }
      .code { font-family: ${MONO}; font-size: 9px; font-weight: 600; fill: ${C.ink}; }
    </style>
    <marker id="arr" viewBox="0 0 10 10" refX="8.5" refY="5" markerWidth="6" markerHeight="6" orient="auto-start-reverse">
      <path d="M 0 1.2 L 9 5 L 0 8.8 z" fill="${C.slate}"/>
    </marker>
    <marker id="arr-blue" viewBox="0 0 10 10" refX="8.5" refY="5" markerWidth="6" markerHeight="6" orient="auto-start-reverse">
      <path d="M 0 1.2 L 9 5 L 0 8.8 z" fill="${C.blue}"/>
    </marker>
    <marker id="arr-green" viewBox="0 0 10 10" refX="8.5" refY="5" markerWidth="6" markerHeight="6" orient="auto-start-reverse">
      <path d="M 0 1.2 L 9 5 L 0 8.8 z" fill="${C.green}"/>
    </marker>
    <marker id="arr-red" viewBox="0 0 10 10" refX="8.5" refY="5" markerWidth="6" markerHeight="6" orient="auto-start-reverse">
      <path d="M 0 1.2 L 9 5 L 0 8.8 z" fill="${C.red}"/>
    </marker>
    ${defs}
  </defs>
  <rect x="0.5" y="0.5" width="${w - 1}" height="${h - 1}" rx="10" fill="${C.bg}" stroke="${C.borderLight}"/>
${body}
</svg>
`;
}

function pill(x, y, text, bg, fg, stroke = null) {
  const padX = 7;
  const approxW = Math.max(38, text.length * 5.6 + padX * 2);
  const h = 17;
  const st = stroke ? ` stroke="${stroke}" stroke-width="1"` : '';
  return `<rect x="${x}" y="${y}" width="${approxW.toFixed(1)}" height="${h}" rx="8.5" fill="${bg}"${st}/>` +
         `<text x="${(x + approxW / 2).toFixed(1)}" y="${(y + 11.8).toFixed(1)}" text-anchor="middle" class="badge" fill="${fg}">${esc(text)}</text>`;
}

function box(x, y, w, h, fill = C.panel, stroke = C.border, rx = 7) {
  return `<rect x="${x}" y="${y}" width="${w}" height="${h}" rx="${rx}" fill="${fill}" stroke="${stroke}" stroke-width="1.2"/>`;
}

function pathFromPoints(pts) {
  return pts.map((p, i) => `${i === 0 ? 'M' : 'L'}${p[0].toFixed(1)},${p[1].toFixed(1)}`).join(' ');
}

function areaFromPoints(pts, yBase) {
  if (!pts.length) return '';
  const head = `M${pts[0][0].toFixed(1)},${yBase.toFixed(1)} ` +
    pts.map((p) => `L${p[0].toFixed(1)},${p[1].toFixed(1)}`).join(' ') +
    ` L${pts[pts.length - 1][0].toFixed(1)},${yBase.toFixed(1)} Z`;
  return head;
}

// ============================================================================
// FIGURE 1: Assay Presets, Persistence & Capture / Quick-Key Workflow
// ============================================================================
function buildFig1() {
  const W = 860, H = 315;
  let b = '';
  b += `<text x="20" y="26" class="title">Master Figure 1 — Assay Presets, Local Persistence &amp; Capture Quick-Key Workflow</text>`;
  b += `<text x="20" y="42" class="sm">Version-controlled JSON presets set assay defaults; local changes persist across restarts and sync live to the paired phone.</text>`;

  // Left Zone: Presets & Persistence
  b += box(18, 56, 395, 240, C.panel, C.border, 8);
  b += `<text x="32" y="76" class="sec" fill="${C.blue}">A. Assay Presets &amp; State Badges (Section 1)</text>`;

  // Repo JSON box
  b += box(32, 88, 152, 66, '#ffffff', C.blue, 6);
  b += `<text x="42" y="106" class="lbl">Repo Preset JSON</text>`;
  b += `<text x="42" y="120" class="code" fill="${C.blue}">presets/*.json</text>`;
  b += `<text x="42" y="134" class="xs">default-lfa · narrow · broad</text>`;
  b += `<text x="42" y="146" class="xs">Version-controlled in Git</text>`;

  // Local Storage box
  b += box(236, 88, 162, 66, '#ffffff', C.teal, 6);
  b += `<text x="246" y="106" class="lbl">Active Local Settings</text>`;
  b += `<text x="246" y="120" class="code" fill="${C.teal}">chrome.storage.local</text>`;
  b += `<text x="246" y="134" class="xs">Survives Chrome restarts</text>`;
  b += `<text x="246" y="146" class="xs">&amp; extension Reloads</text>`;

  // Arrows between Repo and Local
  b += `<line x1="184" y1="110" x2="233" y2="110" stroke="${C.blue}" stroke-width="1.6" marker-end="url(#arr-blue)"/>`;
  b += `<text x="209" y="104" text-anchor="middle" class="xs" fill="${C.blue}">Reload</text>`;
  b += `<line x1="236" y1="134" x2="187" y2="134" stroke="${C.teal}" stroke-width="1.6" marker-end="url(#arr)"/>`;
  b += `<text x="211" y="147" text-anchor="middle" class="xs" fill="${C.teal}">Save JSON</text>`;

  // Three Status Pills explanation
  b += `<text x="32" y="177" class="lbl">Live Parameter Drift Indicator:</text>`;
  b += pill(32, 186, 'PRESET CLEAN', C.greenLight, C.green, '#86efac');
  b += `<text x="128" y="198" class="sm">Local settings match the loaded preset file.</text>`;

  b += pill(32, 212, 'EDITED (N)', C.amberLight, C.amber, '#fcd34d');
  b += `<text x="128" y="224" class="sm">N fields changed locally — Save JSON or Reload Preset.</text>`;

  b += pill(32, 238, 'REPO UPDATED', C.blueLight, C.blue, '#7dd3fc');
  b += `<text x="128" y="250" class="sm">Git pull updated the preset file; click Reload to adopt.</text>`;

  b += `<text x="32" y="280" class="xs">Load JSON lets you import any assay file from disk without committing first.</text>`;

  // Right Zone: Capture & Quick-Key Loop
  b += box(430, 56, 412, 240, C.panel, C.border, 8);
  b += `<text x="444" y="76" class="sec" fill="${C.purple}">B. Capture Triggers, Lock Gate &amp; Auto-Advance (Section 2)</text>`;

  // Step 1: Trigger
  b += box(444, 90, 114, 72, '#ffffff', C.purple, 6);
  b += `<text x="501" y="108" text-anchor="middle" class="lbl">1. Trigger</text>`;
  b += `<text x="501" y="123" text-anchor="middle" class="code" fill="${C.purple}">Shift+Space</text>`;
  b += `<text x="501" y="137" text-anchor="middle" class="xs">Custom quick-key,</text>`;
  b += `<text x="501" y="149" text-anchor="middle" class="xs">button, or phone tap</text>`;

  // Step 2: Lock Gate
  b += box(580, 90, 114, 72, '#ffffff', C.amber, 6);
  b += `<text x="637" y="108" text-anchor="middle" class="lbl">2. Lock Gate</text>`;
  b += `<text x="637" y="123" text-anchor="middle" class="xs" font-weight="600" fill="${C.amber}">Require LOCKED</text>`;
  b += `<text x="637" y="137" text-anchor="middle" class="xs">ON: waits for steady</text>`;
  b += `<text x="637" y="149" text-anchor="middle" class="xs">OFF: instant capture</text>`;

  // Step 3: Sheet Insert
  b += box(716, 90, 114, 72, '#ffffff', C.green, 6);
  b += `<text x="773" y="108" text-anchor="middle" class="lbl">3. Sheet Insert</text>`;
  b += `<text x="773" y="123" text-anchor="middle" class="xs" font-weight="600" fill="${C.green}">Auto-Insert + ↓</text>`;
  b += `<text x="773" y="137" text-anchor="middle" class="xs">Pastes 32-col row</text>`;
  b += `<text x="773" y="149" text-anchor="middle" class="xs">Esc → ArrowDown</text>`;

  b += `<line x1="558" y1="126" x2="577" y2="126" stroke="${C.slate}" stroke-width="1.6" marker-end="url(#arr)"/>`;
  b += `<line x1="694" y1="126" x2="713" y2="126" stroke="${C.slate}" stroke-width="1.6" marker-end="url(#arr)"/>`;

  // Round-trip Confirmation bar
  b += box(444, 180, 386, 48, C.greenLight, '#86efac', 6);
  b += `<text x="456" y="199" class="lbl" fill="#14532d">Round-Trip Confirmation Chime (Audio confirmation chime = ON)</text>`;
  b += `<text x="456" y="215" class="sm" fill="#166534">Phone plays one chime ONLY after PC confirms the row landed in Google Sheets.</text>`;

  // Grid safety note
  b += box(444, 238, 386, 46, '#ffffff', C.borderLight, 6);
  b += `<text x="456" y="255" class="lbl">Foreground &amp; Background Chrome Safety</text>`;
  b += `<text x="456" y="270" class="xs">Quick-key ignores formula-bar typing; auto-insert works even in background Chrome.</text>`;

  fs.writeFileSync(path.join(OUT_DIR, 'ext_fig1_presets_capture.svg'), svgWrap(W, H, 'Assay Presets and Capture Workflow', b));
}

// ============================================================================
// FIGURE 2: Spreadsheet Output, Max Spans & Single-Cell Profile_Vector
// ============================================================================
function buildFig2() {
  const W = 860, H = 355;
  let b = '';
  b += `<text x="20" y="26" class="title">Master Figure 2 — Fixed 32-Column Export, Max Pixel Spans &amp; Single-Cell Profile_Vector</text>`;
  b += `<text x="20" y="42" class="sm">Every header and data row has exactly 32 columns. Zero blank padding is emitted; Px_Test_Side marks exact Control pixel 0.</text>`;

  // Top Band: 32-column spreadsheet row anatomy
  b += `<text x="22" y="66" class="sec">A. Constant 32-Column Spreadsheet Row Layout (Single Test Line T_A)</text>`;
  const blocks = [
    { x: 22,  w: 150, bg: C.blueLight,    st: C.blue,   hdr: 'Cols 1–6 · KPIs',          sub: 'T_Peak, C_Peak, TC_Peak,', sub2: 'T_AUC, C_AUC, TC_AUC' },
    { x: 178, w: 145, bg: C.panel,        st: C.slate,  hdr: 'Cols 7–15 · QC Meta',      sub: 'CaptureID, Timestamp,',    sub2: 'Status, Scale_px_mm, MAD' },
    { x: 329, w: 145, bg: C.purpleLight,  st: C.purple, hdr: 'Cols 16–27 · Features',    sub: 'C_Peak/Left/Right_px,',    sub2: 'T_A_Peak/Left/Right, SNR' },
    { x: 480, w: 136, bg: C.amberLight,   st: C.amber,  hdr: 'Cols 28–30 · Span Meta',   sub: 'Vec_Source (smooth),',     sub2: 'Px_Test_Side, Px_Other' },
    { x: 622, w: 48,  bg: C.magentaLight, st: C.magenta,hdr: 'Col 31',                   sub: 'Vector_',                  sub2: 'Marker *' },
    { x: 676, w: 162, bg: C.greenLight,   st: C.green,  hdr: 'Col 32 · Profile_Vector',  sub: '[-0.12,0.05,…,181.3,…]',   sub2: 'Single JSON array cell' }
  ];
  for (const bl of blocks) {
    b += box(bl.x, 74, bl.w, 62, bl.bg, bl.st, 5);
    b += `<text x="${bl.x + bl.w / 2}" y="91" text-anchor="middle" class="lbl" fill="${bl.st}">${esc(bl.hdr)}</text>`;
    b += `<text x="${bl.x + bl.w / 2}" y="108" text-anchor="middle" class="code">${esc(bl.sub)}</text>`;
    b += `<text x="${bl.x + bl.w / 2}" y="122" text-anchor="middle" class="xs">${esc(bl.sub2)}</text>`;
  }

  // Bottom Left: How Max Span + Zero-Padding Trim work on a real 1D profile
  b += box(22, 154, 486, 182, C.panel, C.border, 8);
  b += `<text x="36" y="174" class="sec">B. Max Test-Side &amp; Opposite-Side Span Caps (No Blank Padding)</text>`;

  // Plot axes inside B
  const px0 = 56, py0 = 194, pw = 432, ph = 92;
  const xMin = -180, xMax = 65;
  const mapX = (k) => px0 + ((k - xMin) / (xMax - xMin)) * pw;
  const mapY = (v) => py0 + ph - (v / 200) * ph;

  // Shade clipped regions beyond max caps (-160, +50)
  b += `<rect x="${px0}" y="${py0}" width="${(mapX(-160) - px0).toFixed(1)}" height="${ph}" fill="#e2e8f0" opacity="0.65"/>`;
  b += `<rect x="${mapX(50).toFixed(1)}" y="${py0}" width="${(px0 + pw - mapX(50)).toFixed(1)}" height="${ph}" fill="#e2e8f0" opacity="0.65"/>`;

  // Captured valid profile region (-132 .. +44, shorter than 160 / 50 -> zero blanks!)
  b += `<rect x="${mapX(-132).toFixed(1)}" y="${py0}" width="${(mapX(44) - mapX(-132)).toFixed(1)}" height="${ph}" fill="${C.blueLight}" opacity="0.45"/>`;

  // Axes
  b += `<line x1="${px0}" y1="${py0 + ph}" x2="${px0 + pw}" y2="${py0 + ph}" stroke="${C.slate}" stroke-width="1"/>`;

  // Synthetic realistic 1D profile (Control at k=0 height 180, Test at k=-96 height 125)
  const pts = [];
  for (let k = -132; k <= 44; k += 2) {
    const cPeak = 180 * Math.exp(-0.5 * (k / 11) ** 2);
    const tPeak = 122 * Math.exp(-0.5 * ((k + 96) / 13) ** 2);
    const y = Math.max(0, cPeak + tPeak + 2 * Math.sin(k * 0.17));
    pts.push([mapX(k), mapY(y)]);
  }
  b += `<path d="${pathFromPoints(pts)}" fill="none" stroke="${C.blue}" stroke-width="2.2"/>`;

  // Vertical markers: Max cap -160, Actual start -132, Control 0, Actual end +44, Max cap +50
  b += `<line x1="${mapX(-160).toFixed(1)}" y1="${py0}" x2="${mapX(-160).toFixed(1)}" y2="${py0 + ph}" stroke="${C.muted}" stroke-dasharray="3,3"/>`;
  b += `<line x1="${mapX(50).toFixed(1)}" y1="${py0}" x2="${mapX(50).toFixed(1)}" y2="${py0 + ph}" stroke="${C.muted}" stroke-dasharray="3,3"/>`;
  b += `<line x1="${mapX(0).toFixed(1)}" y1="${py0 - 4}" x2="${mapX(0).toFixed(1)}" y2="${py0 + ph}" stroke="${C.magenta}" stroke-width="1.5" stroke-dasharray="4,2"/>`;
  b += `<circle cx="${mapX(0).toFixed(1)}" cy="${mapY(180).toFixed(1)}" r="3.5" fill="${C.magenta}"/>`;
  b += `<circle cx="${mapX(-96).toFixed(1)}" cy="${mapY(122).toFixed(1)}" r="3.5" fill="${C.blue}"/>`;

  b += `<text x="${mapX(0).toFixed(1)}" y="${py0 - 7}" text-anchor="middle" class="badge" fill="${C.magenta}">Control (px_0)</text>`;
  b += `<text x="${mapX(-96).toFixed(1)}" y="${mapY(122) - 7}" text-anchor="middle" class="badge" fill="${C.blue}">Test Peak</text>`;

  // Span dimension arrows underneath
  const dimY = py0 + ph + 15;
  b += `<line x1="${mapX(-132).toFixed(1)}" y1="${dimY}" x2="${mapX(0).toFixed(1)}" y2="${dimY}" stroke="${C.amber}" stroke-width="1.5" marker-start="url(#arr)" marker-end="url(#arr)"/>`;
  b += `<text x="${mapX(-66).toFixed(1)}" y="${dimY + 13}" text-anchor="middle" class="xs" fill="${C.amber}" font-weight="600">Px_Test_Side = 132 (≤ max 160)</text>`;

  b += `<line x1="${mapX(0).toFixed(1)}" y1="${dimY}" x2="${mapX(44).toFixed(1)}" y2="${dimY}" stroke="${C.teal}" stroke-width="1.5" marker-start="url(#arr)" marker-end="url(#arr)"/>`;
  b += `<text x="${mapX(22).toFixed(1)}" y="${dimY + 13}" text-anchor="middle" class="xs" fill="${C.teal}" font-weight="600">Other = 44</text>`;

  b += `<text x="${mapX(-160).toFixed(1)}" y="${py0 + 11}" text-anchor="middle" class="xs">cap −160</text>`;
  b += `<text x="${mapX(50).toFixed(1)}" y="${py0 + 11}" text-anchor="middle" class="xs">+50</text>`;

  // Bottom Right: Raw profile signal choices + R / Plotting compatibility
  b += box(522, 154, 316, 182, C.panel, C.border, 8);
  b += `<text x="536" y="174" class="sec">C. Raw Profile Signal &amp; Downstream Use</text>`;

  b += box(536, 184, 288, 66, '#ffffff', C.borderLight, 6);
  b += `<text x="546" y="200" class="lbl">Raw profile signal (Vec_Source)</text>`;
  b += `<text x="546" y="214" class="xs"><tspan font-weight="700" fill="${C.blue}">smooth</tspan> (default): Illumination-scaled ALS + Gaussian smooth</text>`;
  b += `<text x="546" y="227" class="xs"><tspan font-weight="700" fill="${C.slate}">sig_rel</tspan>: Step-1 ALS scaled [bg(x), 255] → [0, 255]</text>`;
  b += `<text x="546" y="240" class="xs"><tspan font-weight="700" fill="${C.slate}">raw</tspan>: Unscaled inverted green intensity (255 − G)</text>`;

  b += box(536, 258, 288, 66, C.greenLight, '#86efac', 6);
  b += `<text x="546" y="274" class="lbl" fill="#14532d">Headerless &amp; R data.table Ready</text>`;
  b += `<text x="546" y="288" class="xs" fill="#166534">• Side Panel plots by finding <tspan font-family="${MONO}" font-weight="700">*</tspan> (even with 0 headers</text>`;
  b += `<text x="546" y="300" class="xs" fill="#166534">  or extra experimental columns prepended on left).</text>`;
  b += `<text x="546" y="313" class="xs" fill="#166534">• Index of px_0 = <tspan font-family="${MONO}">Px_Test_Side</tspan> (0-based) / <tspan font-family="${MONO}">+1</tspan> in R.</text>`;

  fs.writeFileSync(path.join(OUT_DIR, 'ext_fig2_spreadsheet_export.svg'), svgWrap(W, H, 'Spreadsheet Export Format', b));
}

// ============================================================================
// FIGURE 3: LFA Detection, Viewfinder Guide & Skewed Beta Prior (Exact C++ Math)
// ============================================================================
function evalBetaWeight(dMm, dMin, dMode, modeT, sigmaMm) {
  const winLen = (dMode - dMin) / modeT;
  const dMax = dMin + winLen;
  if (dMm <= dMin || dMm >= dMax) return 0;
  const t = (dMm - dMin) / winLen;
  const ratio = winLen / Math.max(0.25, sigmaMm);
  const k = Math.max(2.0, Math.min(40.0, modeT * (1 - modeT) * ratio * ratio));
  return Math.exp(k * (modeT * Math.log(t / modeT) + (1 - modeT) * Math.log((1 - t) / (1 - modeT))));
}

function buildFig3() {
  const W = 860, H = 385;
  let b = '';
  b += `<text x="20" y="26" class="title">Master Figure 3 — LFA Detection, Viewfinder Guide &amp; Finite-Support Beta Prior</text>`;
  b += `<text x="20" y="42" class="sm">Exact skewed Beta positional weighting from lfa_computer.cpp, combined with magenta color discrimination and MAD noise floor.</text>`;

  // Left Panel: Viewfinder Guide + Search Box Geometry
  b += box(18, 56, 268, 312, C.panel, C.border, 8);
  b += `<text x="32" y="76" class="sec">A. Viewfinder Guide &amp; 18 mm ROI</text>`;

  // Landscape mock viewfinder
  b += box(32, 86, 240, 108, '#0f172a', '#334155', 7);
  b += `<text x="42" y="102" class="badge" fill="#94a3b8">LANDSCAPE (Search Left · 2× View)</text>`;
  // White LFA strip
  b += `<rect x="46" y="122" width="212" height="32" rx="3" fill="#f8fafc" stroke="#cbd5e1"/>`;
  // 18mm ROI box (4mm right of C, 14mm left of C)
  b += `<rect x="58" y="116" width="178" height="44" rx="3" fill="none" stroke="${C.blueMid}" stroke-width="1.5" stroke-dasharray="4,3"/>`;
  // Test & Control dye lines
  b += `<rect x="134" y="123" width="6" height="30" fill="${C.magenta}" opacity="0.65"/>`;
  b += `<rect x="192" y="123" width="7" height="30" fill="${C.magenta}"/>`;
  // Yellow dashed centerline & symmetric blue dashed Control guide line (same thickness)
  b += `<line x1="195.5" y1="138" x2="62" y2="138" stroke="#facc15" stroke-width="2.6" stroke-dasharray="6,4"/>`;
  b += `<line x1="195.5" y1="138" x2="246" y2="138" stroke="#facc15" stroke-width="2.6" stroke-dasharray="6,4"/>`;
  b += `<line x1="195.5" y1="120" x2="195.5" y2="128.5" stroke="#38bdf8" stroke-width="2.6"/>`;
  b += `<line x1="195.5" y1="133.5" x2="195.5" y2="142.5" stroke="#38bdf8" stroke-width="2.6"/>`;
  b += `<line x1="195.5" y1="147.5" x2="195.5" y2="156" stroke="#38bdf8" stroke-width="2.6"/>`;
  b += `<text x="195.5" y="113" text-anchor="middle" class="xs" fill="#38bdf8" font-weight="600">Control (x=0)</text>`;
  b += `<text x="112" y="174" text-anchor="middle" class="xs" fill="#7dd3fc">14 mm Test side</text>`;
  b += `<text x="228" y="174" text-anchor="middle" class="xs" fill="#cbd5e1">4 mm</text>`;
  b += `<text x="137" y="113" text-anchor="middle" class="xs" fill="#f9a8d4">Test</text>`;

  // Guide modes summary
  b += box(32, 204, 240, 68, '#ffffff', C.borderLight, 6);
  b += `<text x="42" y="220" class="lbl">Viewfinder Guide Options</text>`;
  b += `<text x="42" y="234" class="xs"><tspan font-weight="700" fill="${C.blue}">Landscape</tspan>: Control right, search Test left</text>`;
  b += `<text x="42" y="247" class="xs"><tspan font-weight="700" fill="${C.blue}">Portrait</tspan>: Control top, search Test down</text>`;
  b += `<text x="42" y="260" class="xs"><tspan font-weight="700" fill="${C.slate}">Auto</tspan>: Unguided strip box detection</text>`;

  // Magenta Color Penalty box
  b += box(32, 280, 240, 76, C.magentaLight, '#f9a8d4', 6);
  b += `<text x="42" y="296" class="lbl" fill="${C.magenta}">Conjugate Color &amp; Penalty (p = 2.0)</text>`;
  b += `<text x="42" y="311" class="xs" fill="#831843">Measures relative green dip G / max(R,B):</text>`;
  b += `<text x="42" y="324" class="xs" fill="#831843">• Magenta/Red/Gold dye: strong dip → full score</text>`;
  b += `<text x="42" y="337" class="xs" fill="#831843">• Gray cassette shadow: neutral → suppressed!</text>`;
  b += `<text x="42" y="349" class="xs" fill="#831843">(Set "Any" or p = 0 for black/carbon/blue lines)</text>`;

  // Right Panel: Exact Beta Prior Curve
  b += box(300, 56, 542, 312, C.panel, C.border, 8);
  b += `<text x="314" y="76" class="sec">B. Finite-Support Skewed Beta Prior W_Beta(d) &amp; Noise Floor</text>`;

  const gx = 352, gy = 98, gw = 468, gh = 178;
  const dLo = 0, dHi = 14;
  const mx = (d) => gx + ((d - dLo) / (dHi - dLo)) * gw;
  const my = (w) => gy + gh - w * gh;

  // Grid lines
  for (const wv of [0, 0.25, 0.5, 0.75, 1.0]) {
    b += `<line x1="${gx}" y1="${my(wv).toFixed(1)}" x2="${gx + gw}" y2="${my(wv).toFixed(1)}" stroke="${C.borderLight}" stroke-width="1"/>`;
    b += `<text x="${gx - 8}" y="${(my(wv) + 3.5).toFixed(1)}" text-anchor="end" class="xs">${wv.toFixed(2)}</text>`;
  }
  for (let d = 0; d <= 14; d += 2) {
    b += `<line x1="${mx(d).toFixed(1)}" y1="${gy}" x2="${mx(d).toFixed(1)}" y2="${gy + gh}" stroke="${C.borderLight}" stroke-width="1"/>`;
    b += `<text x="${mx(d).toFixed(1)}" y="${gy + gh + 14}" text-anchor="middle" class="xs">${d}</text>`;
  }

  // Excluded zones (0..3.5 mm and 11..14 mm)
  b += `<rect x="${mx(0).toFixed(1)}" y="${gy}" width="${(mx(3.5) - mx(0)).toFixed(1)}" height="${gh}" fill="${C.redLight}" opacity="0.55"/>`;
  b += `<rect x="${mx(11.0).toFixed(1)}" y="${gy}" width="${(mx(14.0) - mx(11.0)).toFixed(1)}" height="${gh}" fill="${C.redLight}" opacity="0.55"/>`;
  b += `<text x="${mx(1.75).toFixed(1)}" y="${gy + 16}" text-anchor="middle" class="xs" fill="${C.red}" font-weight="600">Weight = 0</text>`;
  b += `<text x="${mx(1.75).toFixed(1)}" y="${gy + 28}" text-anchor="middle" class="xs" fill="${C.red}">(Control zone)</text>`;
  b += `<text x="${mx(12.5).toFixed(1)}" y="${gy + 16}" text-anchor="middle" class="xs" fill="${C.red}" font-weight="600">Weight = 0</text>`;
  b += `<text x="${mx(12.5).toFixed(1)}" y="${gy + 28}" text-anchor="middle" class="xs" fill="${C.red}">(Pad / edge)</text>`;

  // Compute exact Beta curves: default sigma=1.0, tighter sigma=0.6, broader sigma=1.8
  const makeCurve = (sig) => {
    const out = [];
    for (let d = 3.5; d <= 11.0; d += 0.08) {
      out.push([mx(d), my(evalBetaWeight(d, 3.5, 5.0, 0.2, sig))]);
    }
    return out;
  };
  const cDef = makeCurve(1.0);
  const cTight = makeCurve(0.6);
  const cBroad = makeCurve(1.8);

  b += `<path d="${areaFromPoints(cDef, my(0))}" fill="${C.blue}" opacity="0.13"/>`;
  b += `<path d="${pathFromPoints(cBroad)}" fill="none" stroke="${C.teal}" stroke-width="1.5" stroke-dasharray="5,3"/>`;
  b += `<path d="${pathFromPoints(cTight)}" fill="none" stroke="${C.purple}" stroke-width="1.5" stroke-dasharray="2,2"/>`;
  b += `<path d="${pathFromPoints(cDef)}" fill="none" stroke="${C.blue}" stroke-width="2.6"/>`;

  // Key vertical callouts: d_min=3.5, d_mode=5.0, d_max=11.0
  b += `<line x1="${mx(3.5).toFixed(1)}" y1="${gy}" x2="${mx(3.5).toFixed(1)}" y2="${gy + gh}" stroke="${C.red}" stroke-width="1.4" stroke-dasharray="4,2"/>`;
  b += `<line x1="${mx(5.0).toFixed(1)}" y1="${gy}" x2="${mx(5.0).toFixed(1)}" y2="${gy + gh}" stroke="${C.blue}" stroke-width="1.4" stroke-dasharray="4,2"/>`;
  b += `<line x1="${mx(11.0).toFixed(1)}" y1="${gy}" x2="${mx(11.0).toFixed(1)}" y2="${gy + gh}" stroke="${C.amber}" stroke-width="1.4" stroke-dasharray="4,2"/>`;

  b += `<circle cx="${mx(3.5).toFixed(1)}" cy="${my(0).toFixed(1)}" r="4" fill="${C.red}"/>`;
  b += `<circle cx="${mx(5.0).toFixed(1)}" cy="${my(1.0).toFixed(1)}" r="4.5" fill="${C.blue}"/>`;
  b += `<circle cx="${mx(11.0).toFixed(1)}" cy="${my(0).toFixed(1)}" r="4" fill="${C.amber}"/>`;

  // Parameter callout label (offset right with crisp leader line so it never crosses the curve)
  b += `<line x1="${(mx(5.0) + 5).toFixed(1)}" y1="${my(1.0).toFixed(1)}" x2="${(mx(5.0) + 34).toFixed(1)}" y2="${(gy + 10).toFixed(1)}" stroke="${C.blue}" stroke-width="1.2"/>`;
  b += `<text x="${(mx(5.0) + 38).toFixed(1)}" y="${gy + 12}" class="lbl" fill="${C.blue}">Test peak distance = 5.0 mm</text>`;
  b += `<text x="${(mx(5.0) + 38).toFixed(1)}" y="${gy + 24}" class="xs" fill="${C.blue}">(Peak weight = 1.0 at t = 0.2)</text>`;

  // Sigma legend box inside plot top-right
  b += box(622, 134, 188, 60, '#ffffff', C.borderLight, 5);
  b += `<text x="631" y="149" class="lbl">Test search SD (σ)</text>`;
  b += `<line x1="631" y1="159" x2="651" y2="159" stroke="${C.blue}" stroke-width="2.5"/><text x="657" y="162" class="xs">1.0 mm (default)</text>`;
  b += `<line x1="631" y1="172" x2="651" y2="172" stroke="${C.purple}" stroke-width="1.6" stroke-dasharray="2,2"/><text x="657" y="175" class="xs">0.6 mm (tighter)</text>`;
  b += `<line x1="631" y1="185" x2="651" y2="185" stroke="${C.teal}" stroke-width="1.6" stroke-dasharray="5,3"/><text x="657" y="188" class="xs">1.8 mm (broader)</text>`;

  // Axes borders & labels
  b += `<line x1="${gx}" y1="${gy}" x2="${gx}" y2="${gy + gh}" stroke="${C.slate}" stroke-width="1.2"/>`;
  b += `<line x1="${gx}" y1="${gy + gh}" x2="${gx + gw}" y2="${gy + gh}" stroke="${C.slate}" stroke-width="1.2"/>`;
  b += `<text x="${gx + gw / 2}" y="${gy + gh + 30}" text-anchor="middle" class="lbl">Distance from Control Line (mm)</text>`;
  b += `<text x="315" y="${gy + gh / 2}" text-anchor="middle" class="lbl" transform="rotate(-90 315 ${gy + gh / 2})">Prior Weight W</text>`;

  // Bottom Formula & Noise Floor Strip
  b += box(314, 314, 514, 42, '#ffffff', C.borderLight, 6);
  b += `<text x="324" y="331" class="xs"><tspan font-weight="700" fill="${C.red}">Beta min (d_min = 3.5 mm)</tspan> &amp; <tspan font-weight="700" fill="${C.amber}">Beta peak pos (t_m = 0.2)</tspan> set <tspan font-family="${MONO}">d_max = d_min + (d_mode − d_min)/t_m = 11.0 mm</tspan></text>`;
  b += `<text x="324" y="346" class="xs"><tspan font-weight="700" fill="${C.slate}">Peak noise floor (3.5 × MAD)</tspan>: peaks below 3.5× background noise MAD are treated as absent (negative strip).</text>`;

  fs.writeFileSync(path.join(OUT_DIR, 'ext_fig3_detection_beta_prior.svg'), svgWrap(W, H, 'LFA Detection and Beta Prior', b));
}

// ============================================================================
// FIGURE 4: Background, Peak & Shoulder Analysis (2-Step ALS + Warrick + Knee)
// ============================================================================
function buildFig4() {
  const W = 860, H = 370;
  let b = '';
  b += `<text x="20" y="26" class="title">Master Figure 4 — 2-Step ALS Background, Warrick Shoulders &amp; Adaptive Window Knee</text>`;
  b += `<text x="20" y="42" class="sm">Step-1 ALS rescales [bg(x), 255] → [0, 255] for illumination invariance; Step-2 Local ALS sets y = 0 for Peak &amp; AUC.</text>`;

  // Panel A: 2-Step ALS + Peak Smoothing + Warrick Shoulders
  b += box(18, 56, 444, 298, C.panel, C.border, 8);
  b += `<text x="32" y="76" class="sec">A. 2-Step ALS Baseline, Smoothing &amp; Warrick Shoulders</text>`;

  // Sub-plot 1 (top): Raw + Step-1 Global ALS
  const ax = 54, ay1 = 88, aw = 392, ah1 = 88;
  const mapAX = (x) => ax + (x / 100) * aw;
  const mapAY1 = (y) => ay1 + ah1 - ((y - 10) / 190) * ah1;

  b += `<rect x="${ax}" y="${ay1}" width="${aw}" height="${ah1}" fill="#ffffff" stroke="${C.borderLight}"/>`;
  const rawPts = [], als1Pts = [];
  for (let x = 0; x <= 100; x += 1) {
    const bg = 32 + 18 * Math.sin(x * 0.032) + 0.14 * x;
    const tPk = 82 * Math.exp(-0.5 * ((x - 35) / 5.2) ** 2);
    const cPk = 135 * Math.exp(-0.5 * ((x - 74) / 4.6) ** 2);
    rawPts.push([mapAX(x), mapAY1(bg + tPk + cPk)]);
    als1Pts.push([mapAX(x), mapAY1(bg - 1.5)]);
  }
  b += `<path d="${pathFromPoints(rawPts)}" fill="none" stroke="${C.slate}" stroke-width="1.8"/>`;
  b += `<path d="${pathFromPoints(als1Pts)}" fill="none" stroke="${C.amber}" stroke-width="2" stroke-dasharray="5,3"/>`;
  b += `<text x="${ax + 8}" y="${ay1 + 13}" class="xs" font-weight="700" fill="${C.slate}">1. Raw Inverted Green z(x) = 255 − G</text>`;
  b += `<text x="${ax + 8}" y="${ay1 + 25}" class="xs" font-weight="700" fill="${C.amber}">— Step-1 ALS bg(x) → rescale [bg, 255] → [0, 255]</text>`;

  // Sub-plot 2 (bottom): Step-2 Local ALS + Warrick Shoulders + Shaded AUC to y=0
  const ay2 = 192, ah2 = 114;
  const mapAY2 = (y) => ay2 + ah2 - ((y + 12) / 184) * ah2;
  b += `<rect x="${ax}" y="${ay2}" width="${aw}" height="${ah2}" fill="#ffffff" stroke="${C.borderLight}"/>`;
  const yZero = mapAY2(0);
  b += `<line x1="${ax}" y1="${yZero.toFixed(1)}" x2="${ax + aw}" y2="${yZero.toFixed(1)}" stroke="${C.teal}" stroke-width="1.5" stroke-dasharray="4,2"/>`;

  const sigPts = [], aucT = [], aucC = [];
  for (let x = 0; x <= 100; x += 0.8) {
    const tPk = 82 * Math.exp(-0.5 * ((x - 35) / 5.2) ** 2);
    const cPk = 135 * Math.exp(-0.5 * ((x - 74) / 4.6) ** 2);
    const y = tPk + cPk;
    const pt = [mapAX(x), mapAY2(y)];
    sigPts.push(pt);
    if (x >= 23 && x <= 47) aucT.push(pt);
    if (x >= 63.5 && x <= 84.5) aucC.push(pt);
  }
  b += `<path d="${areaFromPoints(aucT, yZero)}" fill="${C.blue}" opacity="0.22"/>`;
  b += `<path d="${areaFromPoints(aucC, yZero)}" fill="${C.magenta}" opacity="0.20"/>`;
  b += `<path d="${pathFromPoints(sigPts)}" fill="none" stroke="${C.blue}" stroke-width="2.2"/>`;

  // Warrick shoulder endpoints & rolling chord visualization on Control peak
  const cL = [mapAX(63.5), mapAY2(135 * Math.exp(-0.5 * (10.5 / 4.6) ** 2))];
  const cR = [mapAX(84.5), mapAY2(135 * Math.exp(-0.5 * (10.5 / 4.6) ** 2))];
  const tL = [mapAX(23), mapAY2(82 * Math.exp(-0.5 * (12 / 5.2) ** 2))];
  const tR = [mapAX(47), mapAY2(82 * Math.exp(-0.5 * (12 / 5.2) ** 2))];

  b += `<line x1="${tL[0].toFixed(1)}" y1="${tL[1].toFixed(1)}" x2="${tR[0].toFixed(1)}" y2="${tR[1].toFixed(1)}" stroke="${C.purple}" stroke-width="1.4" stroke-dasharray="2,2"/>`;
  b += `<line x1="${cL[0].toFixed(1)}" y1="${cL[1].toFixed(1)}" x2="${cR[0].toFixed(1)}" y2="${cR[1].toFixed(1)}" stroke="${C.purple}" stroke-width="1.4" stroke-dasharray="2,2"/>`;
  for (const pt of [tL, tR, cL, cR]) {
    b += `<circle cx="${pt[0].toFixed(1)}" cy="${pt[1].toFixed(1)}" r="3.6" fill="#ffffff" stroke="${C.purple}" stroke-width="2"/>`;
  }

  // Height arrow on Control
  b += `<line x1="${mapAX(74).toFixed(1)}" y1="${yZero.toFixed(1)}" x2="${mapAX(74).toFixed(1)}" y2="${mapAY2(135).toFixed(1)}" stroke="${C.magenta}" stroke-width="1.3" stroke-dasharray="2,2"/>`;
  b += `<text x="${mapAX(74).toFixed(1)}" y="${mapAY2(135) - 6}" text-anchor="middle" class="badge" fill="${C.magenta}">C_Peak</text>`;
  b += `<text x="${mapAX(35).toFixed(1)}" y="${mapAY2(82) - 6}" text-anchor="middle" class="badge" fill="${C.blue}">T_Peak</text>`;
  b += `<text x="${mapAX(35).toFixed(1)}" y="${mapAY2(28).toFixed(1)}" text-anchor="middle" class="xs" font-weight="700" fill="${C.blue}">T_AUC</text>`;
  b += `<text x="${mapAX(74).toFixed(1)}" y="${mapAY2(45).toFixed(1)}" text-anchor="middle" class="xs" font-weight="700" fill="${C.magenta}">C_AUC</text>`;

  b += `<text x="${ax + 8}" y="${ay2 + 13}" class="xs" font-weight="700" fill="${C.teal}">2. Scaled sig_rel + Step-2 ALS (2.0×) + Gaussian</text>`;
  b += `<text x="32" y="321" class="xs"><tspan font-weight="700" fill="${C.purple}">Purple circles</tspan>: Warrick rolling-chord shoulders [x_L, x_R] bracket each peak cleanly.</text>`;
  b += `<text x="32" y="336" class="xs">Higher <tspan font-weight="700">λ</tspan> = stiffer/flatter baseline · More negative <tspan font-weight="700">log10(p)</tspan> = stronger trough hugging.</text>`;

  // Panel B: Adaptive Window Width (Control Knee)
  b += box(478, 56, 364, 298, C.panel, C.border, 8);
  b += `<text x="492" y="76" class="sec">B. Adaptive Window Width (Control Knee)</text>`;

  const kx = 528, ky = 96, kw = 296, kh = 164;
  const wLo = 20, wHi = 110;
  const gHi = 0.45;
  const mkx = (w) => kx + ((w - wLo) / (wHi - wLo)) * kw;
  const mky = (g) => ky + kh - (Math.min(gHi, Math.max(0, g)) / gHi) * kh;

  b += `<rect x="${kx}" y="${ky}" width="${kw}" height="${kh}" fill="#ffffff" stroke="${C.borderLight}"/>`;
  for (const gv of [0, 0.1, 0.2, 0.3, 0.4]) {
    b += `<line x1="${kx}" y1="${mky(gv).toFixed(1)}" x2="${kx + kw}" y2="${mky(gv).toFixed(1)}" stroke="${C.borderLight}"/>`;
    b += `<text x="${kx - 6}" y="${(mky(gv) + 3).toFixed(1)}" text-anchor="end" class="xs">${Math.round(gv * 100)}%</text>`;
  }
  for (let w = 20; w <= 110; w += 15) {
    b += `<line x1="${mkx(w).toFixed(1)}" y1="${ky}" x2="${mkx(w).toFixed(1)}" y2="${ky + kh}" stroke="${C.borderLight}"/>`;
    b += `<text x="${mkx(w).toFixed(1)}" y="${ky + kh + 14}" text-anchor="middle" class="xs">${w}</text>`;
  }

  // Sharp strip g(W) curve (stops at ~41 px) vs Broad strip g(W) curve (stops at ~77 px)
  const sharpPts = [], broadPts = [];
  for (let w = 22; w <= 106; w += 2) {
    const gSharp = 0.58 * Math.exp(-0.115 * (w - 20));
    const gBroad = 0.72 * Math.exp(-0.045 * (w - 20));
    sharpPts.push([mkx(w), mky(gSharp)]);
    broadPts.push([mkx(w), mky(gBroad)]);
  }
  b += `<path d="${pathFromPoints(sharpPts)}" fill="none" stroke="${C.teal}" stroke-width="2.3"/>`;
  b += `<path d="${pathFromPoints(broadPts)}" fill="none" stroke="${C.blue}" stroke-width="2.3"/>`;

  // Horizontal 5.5% knee threshold line
  const yKnee = mky(0.055);
  b += `<line x1="${kx}" y1="${yKnee.toFixed(1)}" x2="${kx + kw}" y2="${yKnee.toFixed(1)}" stroke="${C.amber}" stroke-width="1.8" stroke-dasharray="5,3"/>`;
  b += `<text x="${kx + kw - 4}" y="${(yKnee - 5).toFixed(1)}" text-anchor="end" class="badge" fill="${C.amber}">Knee threshold = 5.5%</text>`;

  // Fixed window fallback marker (3.2 × sw ≈ 69 px)
  b += `<line x1="${mkx(69).toFixed(1)}" y1="${ky}" x2="${mkx(69).toFixed(1)}" y2="${ky + kh}" stroke="${C.muted}" stroke-width="1.3" stroke-dasharray="2,2"/>`;
  b += `<text x="${mkx(69) + 4}" y="${ky + 14}" class="xs" fill="${C.muted}">Fixed (3.2×sw)</text>`;

  // Knee stopping dots
  b += `<circle cx="${mkx(41).toFixed(1)}" cy="${yKnee.toFixed(1)}" r="4.5" fill="${C.teal}" stroke="#fff" stroke-width="1.5"/>`;
  b += `<circle cx="${mkx(77).toFixed(1)}" cy="${yKnee.toFixed(1)}" r="4.5" fill="${C.blue}" stroke="#fff" stroke-width="1.5"/>`;
  b += `<text x="${mkx(41) + 5}" y="${(yKnee - 16).toFixed(1)}" class="xs" font-weight="700" fill="${C.teal}">Sharp: 41 px</text>`;
  b += `<text x="${mkx(77) - 3}" y="${(yKnee + 17).toFixed(1)}" text-anchor="middle" class="xs" font-weight="700" fill="${C.blue}">Broad: 77 px</text>`;

  b += `<text x="${kx + kw / 2}" y="${ky + kh + 29}" text-anchor="middle" class="lbl">Shoulder Window Width W (px @ 24 px/mm)</text>`;
  b += `<text x="493" y="${ky + kh / 2}" text-anchor="middle" class="lbl" transform="rotate(-90 493 ${ky + kh / 2})">Marginal AUC Gain g(W)</text>`;

  // Summary box below B
  b += box(492, 298, 336, 44, '#ffffff', C.borderLight, 6);
  b += `<text x="502" y="315" class="xs"><tspan font-weight="700" fill="${C.ink}">Adaptive ON</tspan>: auto-sizes W (~2.1–2.5× FWHM) on Control &amp; applies to Test.</text>`;
  b += `<text x="502" y="330" class="xs"><tspan font-weight="700" fill="${C.ink}">Adaptive OFF</tspan>: uses <tspan font-family="${MONO}">Fixed shoulder window (3.2×sw)</tspan> directly.</text>`;

  fs.writeFileSync(path.join(OUT_DIR, 'ext_fig4_background_warrick_knee.svg'), svgWrap(W, H, 'Background and Warrick Shoulders', b));
}

// ============================================================================
// FIGURE 5: Rolling Filter (N), Rosner ESD Outlier Culling & Lock Gate
// ============================================================================
function buildFig5() {
  const W = 860, H = 325;
  let b = '';
  b += `<text x="20" y="26" class="title">Master Figure 5 — Rolling Profile Buffer (N), Rosner ESD Outlier Culling &amp; Lock Stability</text>`;
  b += `<text x="20" y="42" class="sm">Sub-pixel aligned 1D profiles are aggregated in a rolling window; transient glare/motion spikes are culled before locking.</text>`;

  // Left: 9-frame Control peak stability chart
  b += box(18, 56, 476, 250, C.panel, C.border, 8);
  b += `<text x="32" y="76" class="sec">A. Rolling Frames (N = 9), ±6% Control Band &amp; Rosner ESD (0.99)</text>`;

  const cx = 64, cy = 96, cw = 412, ch = 152;
  const vLo = 135, vHi = 225;
  const mcx = (i) => cx + ((i - 0.5) / 9) * cw;
  const mcy = (v) => cy + ch - ((v - vLo) / (vHi - vLo)) * ch;

  b += `<rect x="${cx}" y="${cy}" width="${cw}" height="${ch}" fill="#ffffff" stroke="${C.borderLight}"/>`;

  // ±6% Control stability band around median = 175 -> [164.5, 185.5]
  const med = 175;
  const hiBand = med * 1.06, loBand = med * 0.94;
  b += `<rect x="${cx}" y="${mcy(hiBand).toFixed(1)}" width="${cw}" height="${(mcy(loBand) - mcy(hiBand)).toFixed(1)}" fill="${C.greenLight}" opacity="0.75"/>`;
  b += `<line x1="${cx}" y1="${mcy(med).toFixed(1)}" x2="${cx + cw}" y2="${mcy(med).toFixed(1)}" stroke="${C.green}" stroke-width="1.4" stroke-dasharray="4,3"/>`;
  b += `<text x="${cx + cw - 5}" y="${(mcy(hiBand) - 4).toFixed(1)}" text-anchor="end" class="xs" fill="${C.green}" font-weight="700">Lock max Control dev (±6%)</text>`;

  const frames = [
    { f: 1, v: 174, ok: true },
    { f: 2, v: 177, ok: true },
    { f: 3, v: 214, ok: false, tag: 'Glare spike' },
    { f: 4, v: 173, ok: true },
    { f: 5, v: 176, ok: true },
    { f: 6, v: 175, ok: true },
    { f: 7, v: 146, ok: false, tag: 'Motion blur' },
    { f: 8, v: 178, ok: true },
    { f: 9, v: 174, ok: true }
  ];

  // Y ticks
  for (const tv of [140, 160, 180, 200, 220]) {
    b += `<text x="${cx - 6}" y="${(mcy(tv) + 3).toFixed(1)}" text-anchor="end" class="xs">${tv}</text>`;
  }

  for (const fr of frames) {
    const px = mcx(fr.f), py = mcy(fr.v);
    b += `<line x1="${px.toFixed(1)}" y1="${mcy(med).toFixed(1)}" x2="${px.toFixed(1)}" y2="${py.toFixed(1)}" stroke="${fr.ok ? '#86efac' : '#fca5a5'}" stroke-width="1.6"/>`;
    if (fr.ok) {
      b += `<circle cx="${px.toFixed(1)}" cy="${py.toFixed(1)}" r="5.5" fill="${C.green}" stroke="#ffffff" stroke-width="1.5"/>`;
    } else {
      b += `<circle cx="${px.toFixed(1)}" cy="${py.toFixed(1)}" r="6" fill="${C.redLight}" stroke="${C.red}" stroke-width="2"/>`;
      b += `<path d="M${(px - 3).toFixed(1)},${(py - 3).toFixed(1)} L${(px + 3).toFixed(1)},${(py + 3).toFixed(1)} M${(px + 3).toFixed(1)},${(py - 3).toFixed(1)} L${(px - 3).toFixed(1)},${(py + 3).toFixed(1)}" stroke="${C.red}" stroke-width="1.6"/>`;
      b += `<text x="${px.toFixed(1)}" y="${(py + (fr.v > med ? -10 : 16)).toFixed(1)}" text-anchor="middle" class="xs" font-weight="700" fill="${C.red}">${fr.tag}</text>`;
    }
    b += `<text x="${px.toFixed(1)}" y="${cy + ch + 14}" text-anchor="middle" class="xs">F${fr.f}</text>`;
  }

  b += `<text x="${cx + cw / 2}" y="${cy + ch + 30}" text-anchor="middle" class="lbl">Rolling Window Buffer (N = 9 frames · 7 kept, 2 culled by ESD)</text>`;
  b += `<text x="32" y="${cy + ch / 2}" text-anchor="middle" class="lbl" transform="rotate(-90 32 ${cy + ch / 2})">Control Peak</text>`;

  // Right: Lock Stability Gate & Output
  b += box(512, 56, 330, 250, C.panel, C.border, 8);
  b += `<text x="526" y="76" class="sec">B. Lock Decision &amp; Median Profile Output</text>`;

  // Condition 1
  b += box(526, 88, 302, 50, '#ffffff', C.green, 6);
  b += `<text x="538" y="106" class="lbl" fill="${C.green}">1. Control Stability Check</text>`;
  b += `<text x="538" y="122" class="xs">Kept frames within <tspan font-weight="700">±6.0%</tspan> of median Control peak.</text>`;
  b += `<text x="538" y="133" class="xs">(Raise to 8–10% if handheld lighting flickers.)</text>`;

  // Condition 2
  b += box(526, 148, 302, 50, '#ffffff', C.amber, 6);
  b += `<text x="538" y="166" class="lbl" fill="${C.amber}">2. Outlier Cull Budget</text>`;
  b += `<text x="538" y="182" class="xs">Culled frames ≤ <tspan font-weight="700">Lock max culled outliers (2)</tspan></text>`;
  b += `<text x="538" y="193" class="xs">→ 7/9, 8/9, or 9/9 clean frames all reach LOCKED.</text>`;

  // Outcome pills
  b += `<line x1="677" y1="198" x2="677" y2="218" stroke="${C.green}" stroke-width="1.8" marker-end="url(#arr-green)"/>`;
  b += box(526, 222, 302, 70, C.greenLight, '#86efac', 6);
  b += pill(538, 232, 'LOCKED · N=9/9 (-2)', C.green, '#ffffff');
  b += `<text x="538" y="264" class="xs" fill="#14532d">Outputs sub-pixel registered <tspan font-weight="700">ProfileMedian</tspan>:</text>`;
  b += `<text x="538" y="279" class="xs" fill="#166534">&gt;2× lower background noise MAD &amp; glare immunity.</text>`;

  fs.writeFileSync(path.join(OUT_DIR, 'ext_fig5_rolling_esd_lock.svg'), svgWrap(W, H, 'Rolling Filter and Lock Stability', b));
}

// ============================================================================
// FIGURE 6: Connection, Live Auto-Follow Sheet Plotter & 1D Re-Analyzer
// ============================================================================
function buildFig6() {
  const W = 860, H = 305;
  let b = '';
  b += `<text x="20" y="26" class="title">Master Figure 6 — Encrypted Phone Link, Auto-Follow Sheet Plotter &amp; Live 1D Re-Analyzer</text>`;
  b += `<text x="20" y="42" class="sm">Phone runs full C++ WASM locally; PC Side Panel manages pairing, live row inspection, and instant parameter tuning.</text>`;

  // Left: Phone PWA <-> PC Side Panel Connection
  b += box(18, 56, 404, 230, C.panel, C.border, 8);
  b += `<text x="32" y="76" class="sec">A. Encrypted Phone-to-PC Session (Section 6)</text>`;

  // Phone node
  b += box(32, 92, 134, 96, '#ffffff', C.blue, 7);
  b += `<text x="99" y="111" text-anchor="middle" class="lbl" fill="${C.blue}">Smartphone PWA</text>`;
  b += `<text x="99" y="126" text-anchor="middle" class="xs">Hosted Phone App URL</text>`;
  b += `<text x="99" y="139" text-anchor="middle" class="code" fill="${C.sub}">GitHub Pages /docs</text>`;
  b += `<text x="99" y="156" text-anchor="middle" class="xs">• On-phone WASM engine</text>`;
  b += `<text x="99" y="169" text-anchor="middle" class="xs">• 2× view zoom &amp; torch</text>`;
  b += `<text x="99" y="181" text-anchor="middle" class="xs">• Scans QR to pair</text>`;

  // PC node
  b += box(274, 92, 134, 96, '#ffffff', C.purple, 7);
  b += `<text x="341" y="111" text-anchor="middle" class="lbl" fill="${C.purple}">Chrome Side Panel</text>`;
  b += `<text x="341" y="126" text-anchor="middle" class="xs">PC Spreadsheet Host</text>`;
  b += `<text x="341" y="139" text-anchor="middle" class="code" fill="${C.sub}">Manifest V3</text>`;
  b += `<text x="341" y="156" text-anchor="middle" class="xs">• Generates QR room</text>`;
  b += `<text x="341" y="169" text-anchor="middle" class="xs">• Pushes live settings</text>`;
  b += `<text x="341" y="181" text-anchor="middle" class="xs">• Auto-inserts Sheets</text>`;

  // P2P / Relay arrows
  b += `<line x1="166" y1="120" x2="271" y2="120" stroke="${C.green}" stroke-width="2" marker-start="url(#arr-green)" marker-end="url(#arr-green)"/>`;
  b += pill(180, 98, 'P2P WI-FI', C.greenLight, C.green, '#86efac');

  b += `<line x1="166" y1="160" x2="271" y2="160" stroke="${C.blue}" stroke-width="1.6" stroke-dasharray="4,2" marker-start="url(#arr-blue)" marker-end="url(#arr-blue)"/>`;
  b += pill(178, 166, 'E2E RELAY', C.blueLight, C.blue, '#7dd3fc');

  // Broker & Session tools note
  b += box(32, 204, 376, 68, '#ffffff', C.borderLight, 6);
  b += `<text x="42" y="221" class="lbl">Signaling Broker &amp; Session Tools</text>`;
  b += `<text x="42" y="236" class="xs">• <tspan font-weight="700">Signaling Broker</tspan>: MQTT WSS (<tspan font-family="${MONO}">broker.emqx.io</tspan>) — E2E AES-GCM offers/relay.</text>`;
  b += `<text x="42" y="250" class="xs">• <tspan font-weight="700">Local Test Tab</tspan>: opens phone UI in a local tab for camera-free testing.</text>`;
  b += `<text x="42" y="263" class="xs">• <tspan font-weight="700">Clear History</tspan>: clears session buffer used by <tspan font-weight="700">Copy All</tspan>.</text>`;

  // Right: Auto-Follow Sheet Plotter + Interactive 1D Re-Analyzer
  b += box(438, 56, 404, 230, C.panel, C.border, 8);
  b += `<text x="452" y="76" class="sec">B. Live Auto-Follow Sheet Plotter &amp; 1D Re-Analyzer</text>`;

  // Step 1: Select any cell
  b += box(452, 92, 114, 72, '#ffffff', C.teal, 6);
  b += `<text x="509" y="110" text-anchor="middle" class="lbl" fill="${C.teal}">1. Select Row</text>`;
  b += `<text x="509" y="125" text-anchor="middle" class="xs">Click any column in</text>`;
  b += `<text x="509" y="137" text-anchor="middle" class="xs">Google Sheets (even</text>`;
  b += `<text x="509" y="149" text-anchor="middle" class="xs">prepended notes).</text>`;

  // Step 2: Auto-Plot
  b += box(584, 92, 114, 72, '#ffffff', C.blue, 6);
  b += `<text x="641" y="110" text-anchor="middle" class="lbl" fill="${C.blue}">2. Auto-Plot</text>`;
  b += `<text x="641" y="125" text-anchor="middle" class="xs">Finds <tspan font-family="${MONO}" font-weight="700">*</tspan> → unpacks</text>`;
  b += `<text x="641" y="137" text-anchor="middle" class="xs">Profile_Vector &amp;</text>`;
  b += `<text x="641" y="149" text-anchor="middle" class="xs">blanks empty rows.</text>`;

  // Step 3: Tune & Push
  b += box(716, 92, 112, 72, '#ffffff', C.amber, 6);
  b += `<text x="772" y="110" text-anchor="middle" class="lbl" fill="${C.amber}">3. Tune &amp; Push</text>`;
  b += `<text x="772" y="125" text-anchor="middle" class="xs">Adjust ALS, smooth,</text>`;
  b += `<text x="772" y="137" text-anchor="middle" class="xs">or knee live; click</text>`;
  b += `<text x="772" y="149" text-anchor="middle" class="xs" font-weight="700">Apply to Phone.</text>`;

  b += `<line x1="566" y1="128" x2="581" y2="128" stroke="${C.slate}" stroke-width="1.6" marker-end="url(#arr)"/>`;
  b += `<line x1="698" y1="128" x2="713" y2="128" stroke="${C.slate}" stroke-width="1.6" marker-end="url(#arr)"/>`;

  // Feedback loop arrow from Tune back to Phone
  b += box(452, 182, 376, 90, '#ffffff', C.borderLight, 6);
  b += `<text x="464" y="200" class="lbl">Rapid Assay Optimization Loop</text>`;
  b += `<text x="464" y="216" class="xs">1. Capture 2–3 representative strips (negative, weak positive, strong positive).</text>`;
  b += `<text x="464" y="230" class="xs">2. Click each row in Google Sheets — the plot follows automatically (Linear / Asinh).</text>`;
  b += `<text x="464" y="244" class="xs">3. Expand <tspan font-weight="700">Tune Background, Peak &amp; Shoulder Parameters</tspan> to test settings offline on</text>`;
  b += `<text x="464" y="258" class="xs">   stored vectors, click <tspan font-weight="700" fill="${C.blue}">Apply to Phone</tspan>, then <tspan font-weight="700" fill="${C.teal}">Save JSON</tspan> to lock in your preset!</text>`;

  fs.writeFileSync(path.join(OUT_DIR, 'ext_fig6_connection_reanalyze.svg'), svgWrap(W, H, 'Connection and Sheet Plotter Workflow', b));
}

buildFig1();
buildFig2();
buildFig3();
buildFig4();
buildFig5();
buildFig6();

console.log('Generated 6 master SVG figures in', OUT_DIR);
for (let i = 1; i <= 6; i++) {
  const files = fs.readdirSync(OUT_DIR).filter((f) => f.startsWith(`ext_fig${i}_`));
  for (const f of files) {
    const kb = (fs.statSync(path.join(OUT_DIR, f)).size / 1024).toFixed(1);
    console.log(`  - ${f} (${kb} KB)`);
  }
}
