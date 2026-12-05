#!/usr/bin/env node
/**
 * Single-Frame Real-World LFA Corpus Evaluator & Visual Catalog Generator
 *
 * Runs the compiled WebAssembly LfaComputer (`wasm/dist/lfa_computer.wasm`) on every
 * real image found in `test_data/` (strictly cold single-frame evaluation per image,
 * zero temporal carryover) and generates:
 *   1. `test_data/reports/lfa_corpus_catalog.html`  (self-contained visual catalog with 1:1 SVG overlays & 1D profiles)
 *   2. `test_data/reports/lfa_corpus_summary.md`    (structured Markdown report & metrics table)
 *   3. `test_data/reports/lfa_corpus_results.json`  (raw machine-readable evaluation dump)
 *
 * Usage:
 *   node tests/corpus/run_corpus_eval.mjs
 *   make eval_corpus
 */

import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { execFileSync } from 'node:child_process';
import { createRequire } from 'node:module';
import { fileURLToPath } from 'node:url';

const __dirname = path.dirname(fileURLToPath(import.meta.url));
const repoRoot = path.resolve(__dirname, '../..');
const testDataDir = path.join(repoRoot, 'test_data');
const reportsDir = path.join(testDataDir, 'reports');
const wasmJsPath = path.join(repoRoot, 'wasm/dist/lfa_computer.js');
const overlayJsPath = path.join(repoRoot, 'wasm/js/fia-overlay.js');

const require = createRequire(import.meta.url);
const createFiaLfaModule = require(wasmJsPath);
const FIAOverlay = require(overlayJsPath);

const IMAGE_EXTS = new Set(['.jpg', '.jpeg', '.png', '.bmp', '.tif', '.tiff']);

// ---------------------------------------------------------------------------
// Image Decoding (macOS /usr/bin/sips -> uncompressed BMP -> RGBA8 Uint8Array)
// Zero npm / Python / ImageMagick dependencies!
// ---------------------------------------------------------------------------
function decodeImageToRGBA(imagePath) {
  const tmpBmp = path.join(
    os.tmpdir(),
    `fia_eval_${process.pid}_${Math.random().toString(36).slice(2)}.bmp`
  );
  try {
    execFileSync('/usr/bin/sips', ['-s', 'format', 'bmp', imagePath, '--out', tmpBmp], {
      stdio: 'ignore'
    });
    const buf = fs.readFileSync(tmpBmp);
    if (buf.length < 54 || buf.toString('ascii', 0, 2) !== 'BM') {
      throw new Error(`Invalid BMP generated for ${imagePath}`);
    }
    const pixelOffset = buf.readUInt32LE(10);
    const width = buf.readInt32LE(18);
    const rawHeight = buf.readInt32LE(22);
    const bpp = buf.readUInt16LE(28);
    const compression = buf.readUInt32LE(30);
    if (compression !== 0 && compression !== 3) {
      throw new Error(`Unsupported BMP compression ${compression} for ${imagePath}`);
    }
    if (bpp !== 24 && bpp !== 32) {
      throw new Error(`Unsupported BMP bpp=${bpp} for ${imagePath}`);
    }
    const topDown = rawHeight < 0;
    const height = Math.abs(rawHeight);
    const bytesPerPixel = bpp / 8;
    const rowStride = Math.floor((bpp * width + 31) / 32) * 4;
    const rgba = new Uint8Array(width * height * 4);

    for (let y = 0; y < height; y++) {
      const srcY = topDown ? y : (height - 1 - y);
      const srcRow = pixelOffset + srcY * rowStride;
      const dstRow = y * width * 4;
      for (let x = 0; x < width; x++) {
        const si = srcRow + x * bytesPerPixel;
        const di = dstRow + x * 4;
        rgba[di + 0] = buf[si + 2]; // R
        rgba[di + 1] = buf[si + 1]; // G
        rgba[di + 2] = buf[si + 0]; // B
        rgba[di + 3] = bytesPerPixel === 4 ? buf[si + 3] : 255;
      }
    }
    return { width, height, rgba };
  } finally {
    if (fs.existsSync(tmpBmp)) {
      try { fs.unlinkSync(tmpBmp); } catch {}
    }
  }
}

// ---------------------------------------------------------------------------
// Corpus Discovery & Metadata Loading
// ---------------------------------------------------------------------------
function loadManifestFileMeta() {
  const map = new Map();
  const manifestPath = path.join(__dirname, 'manifest.json');
  if (!fs.existsSync(manifestPath)) return map;
  const manifest = JSON.parse(fs.readFileSync(manifestPath, 'utf-8'));
  for (const ds of manifest.tiers?.tier1_public?.datasets || []) {
    for (const f of ds.files || []) {
      const clean = f.title
        .replace('File:', '')
        .trim()
        .replace(/[^A-Za-z0-9._-]+/g, '_')
        .replace(/_+/g, '_')
        .replace(/^_|_$/g, '');
      map.set(clean, f);
    }
  }
  return map;
}

function loadAttributionMaps() {
  const byRel = new Map();
  const manifestMeta = loadManifestFileMeta();
  const publicDir = path.join(testDataDir, 'public');
  if (!fs.existsSync(publicDir)) return byRel;
  for (const ds of fs.readdirSync(publicDir)) {
    const attrFile = path.join(publicDir, ds, 'attribution.json');
    if (fs.existsSync(attrFile)) {
      const entries = JSON.parse(fs.readFileSync(attrFile, 'utf-8'));
      for (const e of entries) {
        const m = manifestMeta.get(e.filename);
        byRel.set(path.join('public', ds, e.filename), {
          ...e,
          category: (m && m.category) || e.category,
          notes: (m && m.notes) || e.notes
        });
      }
    }
  }
  return byRel;
}

function discoverImages() {
  const results = [];
  const walk = (dir) => {
    if (!fs.existsSync(dir)) return;
    for (const entry of fs.readdirSync(dir, { withFileTypes: true })) {
      const full = path.join(dir, entry.name);
      if (entry.isDirectory()) {
        if (entry.name === 'reports') continue;
        walk(full);
      } else if (entry.isFile() && IMAGE_EXTS.has(path.extname(entry.name).toLowerCase())) {
        results.push(full);
      }
    }
  };
  walk(testDataDir);
  results.sort();
  return results;
}

function inferMetadata(fullPath, attrMap) {
  const rel = path.relative(testDataDir, fullPath);
  const parts = rel.split(path.sep);
  const dataset = parts[0] === 'public' && parts[1] ? parts[1] : parts[0];
  const filename = path.basename(fullPath);
  const attr = attrMap.get(rel);

  if (attr) {
    return {
      rel,
      dataset,
      filename,
      category: attr.category || 'real_world',
      notes: attr.notes || '',
      license: attr.license || 'Unknown',
      author: attr.author || '',
      source_url: attr.source_url || ''
    };
  }
  if (dataset === 'valeri_lfa_quant') {
    return {
      rel,
      dataset,
      filename,
      category: 'bare_strip',
      notes: 'Pre-cropped vertical bare nitrocellulose strip (Valeri et al. sample)',
      license: 'MIT / Open Source',
      author: 'jackievaleri/lateral_flow_quantification_app',
      source_url: 'https://github.com/jackievaleri/lateral_flow_quantification_app'
    };
  }
  return {
    rel,
    dataset,
    filename,
    category: dataset === 'lab_dinolite' ? 'lab_dinolite' : 'real_world',
    notes: '',
    license: 'Local / Lab',
    author: '',
    source_url: ''
  };
}

// ---------------------------------------------------------------------------
// Single-Frame WASM Runner
// ---------------------------------------------------------------------------
function runSingleFrameWasm(mod, rgba, width, height, configObj) {
  const handle = mod._fia_lfa_create();
  if (!handle) throw new Error('fia_lfa_create failed');
  let rgbaPtr = 0;
  try {
    const cfgStr = JSON.stringify(configObj);
    const cfgLen = mod.lengthBytesUTF8(cfgStr) + 1;
    const cfgPtr = mod._fia_alloc(cfgLen);
    mod.stringToUTF8(cfgStr, cfgPtr, cfgLen);
    const okCfg = mod._fia_configure(handle, cfgPtr);
    mod._fia_free(cfgPtr);
    if (!okCfg) {
      const errMsg = mod.UTF8ToString(mod._fia_last_error(handle));
      throw new Error(`fia_configure failed: ${errMsg}`);
    }

    rgbaPtr = mod._fia_alloc(rgba.byteLength);
    mod.HEAPU8.set(rgba, rgbaPtr);

    const t0 = performance.now();
    // vector_mode = 1 (downsampled to 256 pts) for crisp inline profile charts
    const jsonPtr = mod._fia_compute_rgba(handle, rgbaPtr, width, height, 1, 0.0, 1, 256);
    const elapsedMs = performance.now() - t0;
    const packet = JSON.parse(mod.UTF8ToString(jsonPtr));
    return { elapsedMs, packet };
  } finally {
    if (rgbaPtr) mod._fia_free(rgbaPtr);
    mod._fia_destroy(handle);
  }
}

// ---------------------------------------------------------------------------
// SVG Helpers for Inline 1D Profile Plots & HTML Escaping
// ---------------------------------------------------------------------------
function escHtml(s) {
  return String(s == null ? '' : s)
    .replace(/&/g, '&amp;')
    .replace(/</g, '&lt;')
    .replace(/>/g, '&gt;')
    .replace(/"/g, '&quot;');
}

function fmtNum(v, digits = 2) {
  return Number.isFinite(v) ? v.toFixed(digits) : '—';
}

function buildProfileSvg(packet) {
  const vec = packet && packet.vectors;
  if (!vec || !Array.isArray(vec.x_mm) || vec.x_mm.length < 4 || !Array.isArray(vec.raw)) {
    return `<div class="no-profile">No 1D intensity profile produced for this pass (strip or control anchor not available).</div>`;
  }
  const x = vec.x_mm;
  const raw = vec.raw;
  const bg = Array.isArray(vec.bg) ? vec.bg : null;
  const sig = Array.isArray(vec.sig_rel) ? vec.sig_rel : null;
  const sm = Array.isArray(vec.smooth) ? vec.smooth : null;

  const W = 520;
  const H = 210;
  const padL = 42;
  const padR = 14;
  const padT = 16;
  const midGap = 20;
  const plotW = W - padL - padR;
  const topH = 74;
  const botY0 = padT + topH + midGap;
  const botH = 74;

  const xMin = Math.min(...x);
  const xMax = Math.max(...x);
  const xSpan = Math.max(1e-6, xMax - xMin);
  const sx = (xv) => padL + ((xv - xMin) / xSpan) * plotW;

  const makePath = (ys, yMin, yMax, y0, h) => {
    const span = Math.max(1e-6, yMax - yMin);
    const pts = [];
    for (let i = 0; i < x.length && i < ys.length; i++) {
      const px = sx(x[i]).toFixed(1);
      const py = (y0 + h - ((ys[i] - yMin) / span) * h).toFixed(1);
      pts.push(`${i === 0 ? 'M' : 'L'}${px},${py}`);
    }
    return pts.join(' ');
  };

  // Top subplot: Raw Intensity + Global ALS Baseline
  const topVals = bg ? raw.concat(bg) : raw;
  const topMin = Math.min(...topVals) - 4;
  const topMax = Math.max(...topVals) + 4;

  // Bottom subplot: Baseline-subtracted signal (sig_rel) + smoothed
  const botVals = (sig || []).concat(sm || []);
  const botMin = Math.min(0, ...(botVals.length ? botVals : [0])) - 2;
  const botMax = Math.max(15, ...(botVals.length ? botVals : [15])) + 4;

  const xZero = (xMin <= 0 && xMax >= 0) ? sx(0) : null;
  const lines = (packet.data && Array.isArray(packet.data.lines)) ? packet.data.lines : [];

  const guides = [];
  if (xZero !== null) {
    guides.push(`<line x1="${xZero.toFixed(1)}" y1="${padT}" x2="${xZero.toFixed(1)}" y2="${padT + topH}" stroke="#22c55e" stroke-width="1" stroke-dasharray="3 3" opacity="0.8"/>`);
    guides.push(`<line x1="${xZero.toFixed(1)}" y1="${botY0}" x2="${xZero.toFixed(1)}" y2="${botY0 + botH}" stroke="#22c55e" stroke-width="1" stroke-dasharray="3 3" opacity="0.8"/>`);
    guides.push(`<text x="${(xZero + 3).toFixed(1)}" y="${botY0 + 10}" fill="#4ade80" font-size="9">C (0mm)</text>`);
  }
  for (const ln of lines) {
    if (Number.isFinite(ln.expected_x_mm) && ln.expected_x_mm >= xMin && ln.expected_x_mm <= xMax) {
      const lx = sx(ln.expected_x_mm);
      guides.push(`<line x1="${lx.toFixed(1)}" y1="${botY0}" x2="${lx.toFixed(1)}" y2="${botY0 + botH}" stroke="#38bdf8" stroke-width="1" stroke-dasharray="3 3" opacity="0.7"/>`);
      guides.push(`<text x="${(lx + 2).toFixed(1)}" y="${botY0 + 10}" fill="#7dd3fc" font-size="9">${escHtml(ln.id)}</text>`);
    }
  }

  return `<svg class="profile-svg" viewBox="0 0 ${W} ${H}" xmlns="http://www.w3.org/2000/svg">
    <rect x="0" y="0" width="${W}" height="${H}" rx="6" fill="#0f172a"/>
    <!-- Top subplot -->
    <rect x="${padL}" y="${padT}" width="${plotW}" height="${topH}" fill="#111827" stroke="#334155" stroke-width="1"/>
    <text x="${padL + 4}" y="${padT - 4}" fill="#94a3b8" font-size="10">Raw Green Profile (slate) &amp; Global ALS Baseline (amber)</text>
    <text x="${padL - 4}" y="${padT + 8}" fill="#64748b" font-size="9" text-anchor="end">${topMax.toFixed(0)}</text>
    <text x="${padL - 4}" y="${padT + topH}" fill="#64748b" font-size="9" text-anchor="end">${topMin.toFixed(0)}</text>
    ${guides.join('')}
    <path d="${makePath(raw, topMin, topMax, padT, topH)}" fill="none" stroke="#cbd5e1" stroke-width="1.3"/>
    ${bg ? `<path d="${makePath(bg, topMin, topMax, padT, topH)}" fill="none" stroke="#f59e0b" stroke-width="1.3" stroke-dasharray="4 2"/>` : ''}
    <!-- Bottom subplot -->
    <rect x="${padL}" y="${botY0}" width="${plotW}" height="${botH}" fill="#111827" stroke="#334155" stroke-width="1"/>
    <text x="${padL + 4}" y="${botY0 - 4}" fill="#94a3b8" font-size="10">Baseline-Subtracted Signal (cyan) &amp; Smoothed (violet)</text>
    <text x="${padL - 4}" y="${botY0 + 8}" fill="#64748b" font-size="9" text-anchor="end">${botMax.toFixed(0)}</text>
    <text x="${padL - 4}" y="${botY0 + botH}" fill="#64748b" font-size="9" text-anchor="end">${botMin.toFixed(0)}</text>
    ${sig ? `<path d="${makePath(sig, botMin, botMax, botY0, botH)}" fill="none" stroke="#38bdf8" stroke-width="1.2" opacity="0.8"/>` : ''}
    ${sm ? `<path d="${makePath(sm, botMin, botMax, botY0, botH)}" fill="none" stroke="#c084fc" stroke-width="1.7"/>` : ''}
    <text x="${padL}" y="${H - 4}" fill="#64748b" font-size="9">${xMin.toFixed(1)} mm</text>
    <text x="${padL + plotW}" y="${H - 4}" fill="#64748b" font-size="9" text-anchor="end">${xMax.toFixed(1)} mm</text>
  </svg>`;
}

function stateBadgeClass(state) {
  switch (state) {
    case 'locked': return 'badge-locked';
    case 'tracking': return 'badge-tracking';
    case 'degraded': return 'badge-degraded';
    case 'searching': return 'badge-searching';
    default: return 'badge-error';
  }
}

function renderPassPanel(passObj, width, height) {
  const pkt = passObj.packet;
  const st = pkt.status || {};
  const d = pkt.data || {};
  const pose = d.pose || {};
  const ctrl = d.control || {};
  const q = d.quality || {};
  const lines = Array.isArray(d.lines) ? d.lines : [];
  const codes = Array.isArray(st.codes) && st.codes.length ? st.codes.join(', ') : 'OK';

  const lineRows = lines.length
    ? lines.map((ln) => `
      <tr>
        <td><code>${escHtml(ln.id)}</code> (${fmtNum(ln.expected_x_mm, 1)} mm)</td>
        <td><strong>${fmtNum(ln.signal, 1)}</strong></td>
        <td>${fmtNum(ln.ratio_to_control, 3)}</td>
        <td>${fmtNum(ln.peak_x_mm, 2)} mm</td>
      </tr>`).join('')
    : `<tr><td colspan="4" class="muted">No target test lines quantified</td></tr>`;

  return `
    <div class="pass-summary">
      <span class="badge ${stateBadgeClass(st.state)}">${escHtml((st.state || 'unknown').toUpperCase())}</span>
      <span class="pill">ok: <strong>${st.ok ? 'true' : 'false'}</strong></span>
      <span class="pill">codes: <code>${escHtml(codes)}</code></span>
      <span class="pill">WASM: <strong>${passObj.elapsedMs.toFixed(1)} ms</strong></span>
      <span class="pill">overlays: <strong>${(pkt.overlays || []).length}</strong></span>
    </div>
    <div class="status-msg">${escHtml(st.message || '')}</div>
    <div class="metrics-grid">
      <div class="metric-box">
        <div class="metric-title">Detected Pose</div>
        <div>cx, cy: <strong>${fmtNum(pose.cx, 1)}, ${fmtNum(pose.cy, 1)}</strong> px</div>
        <div>angle: <strong>${fmtNum(pose.angle_deg, 2)}°</strong></div>
        <div>scale: <strong>${fmtNum(pose.px_per_mm, 2)}</strong> px/mm</div>
      </div>
      <div class="metric-box">
        <div class="metric-title">Control Line &amp; Quality</div>
        <div>Control signal: <strong>${fmtNum(ctrl.signal, 1)}</strong> (resp ${fmtNum(ctrl.response, 1)})</div>
        <div>Edge/Focus: <strong>${fmtNum(q.focus_var, 3)}</strong> | Glare: <strong>${Number.isFinite(q.glare_fraction) ? (q.glare_fraction * 100).toFixed(1) + '%' : '—'}</strong></div>
        <div>BG Noise MAD: <strong>${fmtNum(q.bg_noise_mad, 2)}</strong></div>
      </div>
    </div>
    <table class="lines-table">
      <thead><tr><th>Target Line</th><th>Signal</th><th>T / C Ratio</th><th>Peak X</th></tr></thead>
      <tbody>${lineRows}</tbody>
    </table>
    ${buildProfileSvg(pkt)}
  `;
}

// ---------------------------------------------------------------------------
// HTML Catalog Generation
// ---------------------------------------------------------------------------
function generateHtmlCatalog(records, summaryStats) {
  const catLabels = {
    bare_strip: 'Bare Strip',
    bare_strip_on_surface: 'Strip on Surface',
    single_cassette_landscape: 'Cassette (Landscape)',
    single_cassette_portrait: 'Cassette (Portrait)',
    multi_cassette: 'Multi-Cassette',
    busy_desk_clutter: 'Busy Desk / Clutter',
    negative_distractor: 'Negative Distractor',
    lab_dinolite: 'Lab Dino-Lite',
    real_world: 'Real-World'
  };

  const cardsHtml = records.map((rec, idx) => {
    const ext = path.extname(rec.filename).toLowerCase();
    const mime = ext === '.png' ? 'image/png' : 'image/jpeg';
    const b64 = fs.readFileSync(rec.fullPath).toString('base64');
    const dataUri = `data:${mime};base64,${b64}`;

    const svgPassA = FIAOverlay.overlaysToSVGString(rec.passes.default_auto.packet.overlays || [], rec.width, rec.height);
    const svgPassB = FIAOverlay.overlaysToSVGString(rec.passes.relaxed_auto.packet.overlays || [], rec.width, rec.height);
    const svgPassC = rec.passes.fixed_roi
      ? FIAOverlay.overlaysToSVGString(rec.passes.fixed_roi.packet.overlays || [], rec.width, rec.height)
      : '';

    const defaultState = rec.passes.default_auto.packet.status?.state || 'error';
    const relaxedState = rec.passes.relaxed_auto.packet.status?.state || 'error';

    return `
    <article class="card" data-category="${escHtml(rec.meta.category)}" data-state-a="${escHtml(defaultState)}" data-state-b="${escHtml(relaxedState)}">
      <div class="card-header">
        <div>
          <span class="card-idx">#${idx + 1}</span>
          <span class="cat-badge cat-${escHtml(rec.meta.category)}">${escHtml(catLabels[rec.meta.category] || rec.meta.category)}</span>
          <h2 class="card-title">${escHtml(rec.meta.filename)}</h2>
        </div>
        <div class="card-meta-right">
          <span>${rec.width} &times; ${rec.height} px</span>
          <span>&bull;</span>
          <span>${escHtml(rec.meta.dataset)}</span>
          <span>&bull;</span>
          <span>${escHtml(rec.meta.license)}</span>
          ${rec.meta.source_url ? `<span>&bull;</span> <a href="${escHtml(rec.meta.source_url)}" target="_blank" rel="noopener">source</a>` : ''}
        </div>
      </div>
      ${rec.meta.notes ? `<div class="card-notes">${escHtml(rec.meta.notes)}${rec.meta.author ? ` &mdash; <em>${escHtml(rec.meta.author)}</em>` : ''}</div>` : ''}

      <div class="pass-tabs" role="tablist">
        <button class="tab-btn active" data-card="${idx}" data-pass="default_auto">
          Pass A: Default <code>auto_strip</code>
          <span class="mini-dot dot-${escHtml(defaultState)}"></span>
        </button>
        <button class="tab-btn" data-card="${idx}" data-pass="relaxed_auto">
          Pass B: Relaxed Tilt/Scale
          <span class="mini-dot dot-${escHtml(relaxedState)}"></span>
        </button>
        ${rec.passes.fixed_roi ? `
        <button class="tab-btn" data-card="${idx}" data-pass="fixed_roi">
          Pass C: <code>fixed_roi</code> (Bare Strip)
          <span class="mini-dot dot-${escHtml(rec.passes.fixed_roi.packet.status?.state || 'error')}"></span>
        </button>` : ''}
        <button class="tab-btn" data-card="${idx}" data-pass="raw_only">Raw Image (No Overlay)</button>
      </div>

      <div class="card-body">
        <div class="visual-col">
          <div class="overlay-stage" style="aspect-ratio: ${rec.width} / ${rec.height};">
            <img src="${dataUri}" alt="${escHtml(rec.meta.filename)}" loading="lazy"/>
            <div class="overlay-layer active" data-card="${idx}" data-layer="default_auto">${svgPassA}</div>
            <div class="overlay-layer" data-card="${idx}" data-layer="relaxed_auto">${svgPassB}</div>
            ${rec.passes.fixed_roi ? `<div class="overlay-layer" data-card="${idx}" data-layer="fixed_roi">${svgPassC}</div>` : ''}
            <div class="overlay-layer" data-card="${idx}" data-layer="raw_only"></div>
          </div>
          <div class="overlay-legend">
            <span><i style="background:#22c55e"></i>Tracking/OK Strip Box &amp; Control (C)</span>
            <span><i style="background:#f59e0b"></i>Degraded Strip Box</span>
            <span><i style="background:#ef4444"></i>Error / Rejected Box</span>
            <span><i style="background:#38bdf8"></i>Expected Test Lines (T_B / T_A)</span>
            <span><i style="background:#e2e8f0"></i>Centerline Axis</span>
          </div>
        </div>

        <div class="details-col">
          <div class="details-pane active" data-card="${idx}" data-pane="default_auto">
            ${renderPassPanel(rec.passes.default_auto, rec.width, rec.height)}
          </div>
          <div class="details-pane" data-card="${idx}" data-pane="relaxed_auto">
            ${renderPassPanel(rec.passes.relaxed_auto, rec.width, rec.height)}
          </div>
          ${rec.passes.fixed_roi ? `
          <div class="details-pane" data-card="${idx}" data-pane="fixed_roi">
            ${renderPassPanel(rec.passes.fixed_roi, rec.width, rec.height)}
          </div>` : ''}
          <div class="details-pane" data-card="${idx}" data-pane="raw_only">
            <div class="no-profile">Showing unannotated source photograph for visual comparison against detected overlays.</div>
          </div>
        </div>
      </div>
    </article>`;
  }).join('\n');

  const codeRows = Object.entries(summaryStats.passACodes)
    .sort((a, b) => b[1] - a[1])
    .map(([code, n]) => `<span class="pill"><code>${escHtml(code)}</code>: <strong>${n}</strong></span>`)
    .join(' ');

  return `<!DOCTYPE html>
<html lang="en">
<head>
  <meta charset="utf-8"/>
  <meta name="viewport" content="width=device-width, initial-scale=1"/>
  <title>FastImageAnalysis — Real-World LFA Single-Frame Evaluation Catalog</title>
  <style>
    :root {
      color-scheme: dark;
      --bg: #0b1120;
      --panel: #111827;
      --panel-2: #1e293b;
      --border: #263248;
      --text: #e2e8f0;
      --muted: #94a3b8;
      --accent: #38bdf8;
    }
    * { box-sizing: border-box; }
    body {
      margin: 0; padding: 24px;
      background: var(--bg); color: var(--text);
      font-family: system-ui, -apple-system, BlinkMacSystemFont, "Segoe UI", sans-serif;
      line-height: 1.45;
    }
    a { color: var(--accent); text-decoration: none; }
    a:hover { text-decoration: underline; }
    code { background: #1e293b; padding: 1px 5px; border-radius: 4px; font-size: 0.88em; color: #e0f2fe; }
    .container { max-width: 1440px; margin: 0 auto; }
    header.hero {
      background: linear-gradient(135deg, #111827, #172554);
      border: 1px solid var(--border);
      border-radius: 14px;
      padding: 20px 24px;
      margin-bottom: 20px;
    }
    header.hero h1 { margin: 0 0 6px; font-size: 1.55rem; }
    header.hero p { margin: 0 0 14px; color: #cbd5e1; font-size: 0.95rem; }
    .scorecard {
      display: grid;
      grid-template-columns: repeat(auto-fit, minmax(170px, 1fr));
      gap: 12px;
      margin-bottom: 14px;
    }
    .score-box {
      background: rgba(15, 23, 42, 0.78);
      border: 1px solid var(--border);
      border-radius: 10px;
      padding: 10px 14px;
    }
    .score-val { font-size: 1.35rem; font-weight: 700; color: #f8fafc; }
    .score-lbl { font-size: 0.78rem; color: var(--muted); text-transform: uppercase; letter-spacing: 0.04em; }
    .codes-bar { display: flex; flex-wrap: wrap; gap: 6px; align-items: center; font-size: 0.85rem; }
    .toolbar {
      display: flex; flex-wrap: wrap; gap: 8px; align-items: center; justify-content: space-between;
      margin-bottom: 18px; padding: 12px 16px;
      background: var(--panel); border: 1px solid var(--border); border-radius: 10px;
      position: sticky; top: 8px; z-index: 20;
      box-shadow: 0 8px 24px rgba(0,0,0,0.4);
    }
    .btn-group { display: flex; flex-wrap: wrap; gap: 6px; align-items: center; }
    .filter-btn, .global-pass-btn {
      background: var(--panel-2); color: var(--text); border: 1px solid #334155;
      border-radius: 7px; padding: 6px 11px; cursor: pointer; font-size: 0.84rem; font-weight: 500;
    }
    .filter-btn.active, .global-pass-btn.active {
      background: #0284c7; border-color: #38bdf8; color: #fff;
    }
    .card {
      background: var(--panel);
      border: 1px solid var(--border);
      border-radius: 14px;
      padding: 16px 18px;
      margin-bottom: 18px;
    }
    .card.hidden { display: none; }
    .card-header {
      display: flex; flex-wrap: wrap; justify-content: space-between; align-items: baseline; gap: 8px;
      margin-bottom: 6px;
    }
    .card-idx { color: var(--muted); font-weight: 700; margin-right: 6px; }
    .card-title { display: inline; font-size: 1.08rem; margin: 0 0 0 6px; word-break: break-all; }
    .card-meta-right { font-size: 0.82rem; color: var(--muted); display: flex; gap: 6px; flex-wrap: wrap; }
    .card-notes { font-size: 0.86rem; color: #cbd5e1; margin-bottom: 10px; }
    .cat-badge {
      display: inline-block; font-size: 0.74rem; font-weight: 700; text-transform: uppercase;
      padding: 2px 8px; border-radius: 999px; letter-spacing: 0.03em;
    }
    .cat-bare_strip, .cat-bare_strip_on_surface { background: #1e3a8a; color: #bfdbfe; }
    .cat-single_cassette_landscape { background: #064e3b; color: #a7f3d0; }
    .cat-single_cassette_portrait { background: #581c87; color: #e9d5ff; }
    .cat-multi_cassette { background: #155e75; color: #cffafe; }
    .cat-busy_desk_clutter { background: #7c2d12; color: #fed7aa; }
    .cat-negative_distractor { background: #3f3f46; color: #e4e4e7; }
    .pass-tabs { display: flex; flex-wrap: wrap; gap: 6px; margin-bottom: 12px; }
    .tab-btn {
      background: #0f172a; color: #cbd5e1; border: 1px solid #334155;
      border-radius: 8px; padding: 6px 11px; cursor: pointer; font-size: 0.83rem;
      display: inline-flex; align-items: center; gap: 6px;
    }
    .tab-btn.active { background: #1e293b; border-color: #38bdf8; color: #f8fafc; font-weight: 600; }
    .mini-dot { width: 8px; height: 8px; border-radius: 50%; display: inline-block; }
    .dot-locked, .dot-tracking { background: #22c55e; }
    .dot-degraded { background: #f59e0b; }
    .dot-searching { background: #64748b; }
    .dot-error { background: #ef4444; }
    .card-body {
      display: grid;
      grid-template-columns: minmax(300px, 1.05fr) minmax(320px, 1fr);
      gap: 18px;
      align-items: start;
    }
    @media (max-width: 960px) {
      .card-body { grid-template-columns: 1fr; }
    }
    .visual-col { display: flex; flex-direction: column; gap: 8px; }
    .overlay-stage {
      position: relative;
      width: 100%;
      max-height: 540px;
      background: #020617;
      border: 1px solid #334155;
      border-radius: 10px;
      overflow: hidden;
      display: flex;
      align-items: center;
      justify-content: center;
    }
    .overlay-stage img {
      display: block;
      width: 100%;
      height: 100%;
      object-fit: contain;
    }
    .overlay-layer {
      position: absolute; inset: 0; pointer-events: none; display: none;
    }
    .overlay-layer.active { display: block; }
    .overlay-layer svg line,
    .overlay-layer svg polygon,
    .overlay-layer svg polyline,
    .overlay-layer svg rect,
    .overlay-layer svg circle {
      vector-effect: non-scaling-stroke;
      stroke-width: 2.5px;
    }
    .overlay-legend {
      display: flex; flex-wrap: wrap; gap: 10px; font-size: 0.77rem; color: var(--muted);
    }
    .overlay-legend i {
      display: inline-block; width: 10px; height: 10px; border-radius: 2px;
      margin-right: 4px; vertical-align: -1px;
    }
    .details-pane { display: none; }
    .details-pane.active { display: block; }
    .pass-summary { display: flex; flex-wrap: wrap; gap: 6px; align-items: center; margin-bottom: 8px; }
    .badge {
      padding: 3px 9px; border-radius: 6px; font-size: 0.78rem; font-weight: 700; letter-spacing: 0.04em;
    }
    .badge-locked, .badge-tracking { background: #14532d; color: #86efac; border: 1px solid #22c55e; }
    .badge-degraded { background: #78350f; color: #fde68a; border: 1px solid #f59e0b; }
    .badge-searching { background: #334155; color: #e2e8f0; border: 1px solid #64748b; }
    .badge-error { background: #7f1d1d; color: #fecaca; border: 1px solid #ef4444; }
    .pill {
      background: #1e293b; border: 1px solid #334155; border-radius: 6px;
      padding: 2px 8px; font-size: 0.8rem; color: #cbd5e1;
    }
    .status-msg {
      font-size: 0.86rem; color: #f1f5f9; background: #0f172a; border-left: 3px solid #38bdf8;
      padding: 6px 10px; border-radius: 4px; margin-bottom: 10px;
    }
    .metrics-grid {
      display: grid; grid-template-columns: 1fr 1fr; gap: 8px; margin-bottom: 10px;
    }
    .metric-box {
      background: #0f172a; border: 1px solid #1e293b; border-radius: 8px;
      padding: 8px 10px; font-size: 0.82rem; color: #cbd5e1;
    }
    .metric-title {
      font-size: 0.74rem; text-transform: uppercase; letter-spacing: 0.04em;
      color: var(--muted); margin-bottom: 4px; font-weight: 600;
    }
    .lines-table {
      width: 100%; border-collapse: collapse; font-size: 0.82rem; margin-bottom: 10px;
    }
    .lines-table th, .lines-table td {
      border-bottom: 1px solid #1e293b; padding: 5px 8px; text-align: left;
    }
    .lines-table th { color: var(--muted); font-weight: 600; background: #0f172a; }
    .muted { color: var(--muted); }
    .profile-svg { width: 100%; height: auto; display: block; border: 1px solid #1e293b; border-radius: 6px; }
    .no-profile {
      background: #0f172a; border: 1px dashed #334155; border-radius: 8px;
      padding: 14px; font-size: 0.84rem; color: var(--muted); text-align: center;
    }
  </style>
</head>
<body>
<div class="container">
  <header class="hero">
    <h1>Real-World LFA Single-Frame Evaluation Catalog</h1>
    <p>
      Cold single-frame execution of <code>wasm/dist/lfa_computer.wasm</code> across <strong>${records.length}</strong> real public LFA images
      (bare strips, single cassettes in portrait &amp; landscape, and cluttered desks/kits). Every overlay is rendered 1:1 in native sensor pixel coordinates.
    </p>
    <div class="scorecard">
      <div class="score-box"><div class="score-val">${records.length}</div><div class="score-lbl">Real Images Tested</div></div>
      <div class="score-box"><div class="score-val">${summaryStats.passAStates.tracking || 0} / ${records.length}</div><div class="score-lbl">Pass A Tracking (ok)</div></div>
      <div class="score-box"><div class="score-val">${summaryStats.passAStates.degraded || 0} / ${records.length}</div><div class="score-lbl">Pass A Degraded</div></div>
      <div class="score-box"><div class="score-val">${summaryStats.passAStates.searching || 0} / ${records.length}</div><div class="score-lbl">Pass A Searching</div></div>
      <div class="score-box"><div class="score-val">${summaryStats.passBStates.tracking || 0} / ${records.length}</div><div class="score-lbl">Pass B Relaxed Tracking</div></div>
      <div class="score-box"><div class="score-val">${summaryStats.avgMsA.toFixed(1)} ms</div><div class="score-lbl">Mean Single-Frame WASM</div></div>
    </div>
    <div class="codes-bar">
      <span class="muted">Pass A Diagnostic Codes:</span> ${codeRows}
    </div>
  </header>

  <div class="toolbar">
    <div class="btn-group">
      <span class="muted" style="font-size:0.82rem;">Filter:</span>
      <button class="filter-btn active" data-filter="all">All (${records.length})</button>
      <button class="filter-btn" data-filter="bare">Bare Strips</button>
      <button class="filter-btn" data-filter="cassette_land">Cassette (Landscape)</button>
      <button class="filter-btn" data-filter="cassette_port">Cassette (Portrait)</button>
      <button class="filter-btn" data-filter="multi">Multi-Cassette</button>
      <button class="filter-btn" data-filter="clutter">Busy Desk / Clutter</button>
      <button class="filter-btn" data-filter="distractor">Negative Distractors</button>
    </div>
    <div class="btn-group">
      <span class="muted" style="font-size:0.82rem;">Show All Cards:</span>
      <button class="global-pass-btn active" data-gpass="default_auto">Pass A (Default)</button>
      <button class="global-pass-btn" data-gpass="relaxed_auto">Pass B (Relaxed)</button>
      <button class="global-pass-btn" data-gpass="raw_only">Raw Images</button>
    </div>
  </div>

  <main id="catalog">
    ${cardsHtml}
  </main>
</div>

<script>
  function setCardPass(cardIdx, passName) {
    const layers = document.querySelectorAll('.overlay-layer[data-card="' + cardIdx + '"]');
    const panes = document.querySelectorAll('.details-pane[data-card="' + cardIdx + '"]');
    const btns = document.querySelectorAll('.tab-btn[data-card="' + cardIdx + '"]');
    let hasTarget = false;
    btns.forEach((b) => { if (b.dataset.pass === passName) hasTarget = true; });
    if (!hasTarget) return;
    layers.forEach((el) => el.classList.toggle('active', el.dataset.layer === passName));
    panes.forEach((el) => el.classList.toggle('active', el.dataset.pane === passName));
    btns.forEach((el) => el.classList.toggle('active', el.dataset.pass === passName));
  }

  document.querySelectorAll('.tab-btn').forEach((btn) => {
    btn.addEventListener('click', () => setCardPass(btn.dataset.card, btn.dataset.pass));
  });

  document.querySelectorAll('.global-pass-btn').forEach((btn) => {
    btn.addEventListener('click', () => {
      document.querySelectorAll('.global-pass-btn').forEach((b) => b.classList.remove('active'));
      btn.classList.add('active');
      const pass = btn.dataset.gpass;
      const cards = document.querySelectorAll('.card');
      cards.forEach((_, idx) => setCardPass(idx, pass));
    });
  });

  document.querySelectorAll('.filter-btn').forEach((btn) => {
    btn.addEventListener('click', () => {
      document.querySelectorAll('.filter-btn').forEach((b) => b.classList.remove('active'));
      btn.classList.add('active');
      const f = btn.dataset.filter;
      document.querySelectorAll('.card').forEach((card) => {
        const cat = card.dataset.category;
        let show = true;
        if (f === 'bare') show = (cat === 'bare_strip' || cat === 'bare_strip_on_surface');
        else if (f === 'cassette_land') show = (cat === 'single_cassette_landscape');
        else if (f === 'cassette_port') show = (cat === 'single_cassette_portrait');
        else if (f === 'multi') show = (cat === 'multi_cassette');
        else if (f === 'clutter') show = (cat === 'busy_desk_clutter');
        else if (f === 'distractor') show = (cat === 'negative_distractor');
        card.classList.toggle('hidden', !show);
      });
    });
  });
</script>
</body>
</html>`;
}

// ---------------------------------------------------------------------------
// Markdown Summary Generation
// ---------------------------------------------------------------------------
function generateMarkdownSummary(records, summaryStats) {
  const lines = [];
  lines.push('# Real-World LFA Single-Frame Evaluation Summary');
  lines.push('');
  lines.push(`- **Generated:** ${new Date().toISOString()}`);
  lines.push(`- **Engine:** \`wasm/dist/lfa_computer.wasm\` (cold single-frame evaluation per image)`);
  lines.push(`- **Visual Overlay Catalog:** [lfa_corpus_catalog.html](file://${path.join(reportsDir, 'lfa_corpus_catalog.html')})`);
  lines.push(`- **Images Evaluated:** ${records.length}`);
  lines.push(`- **Mean Single-Frame WASM Time:** ${summaryStats.avgMsA.toFixed(1)} ms (Pass A) / ${summaryStats.avgMsB.toFixed(1)} ms (Pass B)`);
  lines.push('');
  lines.push('## Pass A (Default `auto_strip`: `allow_portrait_90=true`, `max_tilt_deg=40`, `px_per_mm ∈ [6.5, 80]`) State Counts');
  lines.push('');
  for (const [k, v] of Object.entries(summaryStats.passAStates)) {
    lines.push(`- **${k}**: ${v}`);
  }
  lines.push('');
  lines.push('### Pass A Diagnostic Code Histogram');
  lines.push('');
  for (const [code, n] of Object.entries(summaryStats.passACodes).sort((a, b) => b[1] - a[1])) {
    lines.push(`- \`${code}\`: ${n}`);
  }
  lines.push('');
  lines.push('## Per-Image Results Table');
  lines.push('');
  lines.push('| # | Category | Image | Res | Pass A State (Codes) | Pass A Pose (ang, px/mm) | Pass A C / T_B | Pass B Relaxed State (Codes) | Pass B Pose (ang, px/mm) | Pass B C / T_B | WASM ms |');
  lines.push('|---:|---|---|---|---|---|---|---|---|---|---:|');

  records.forEach((rec, i) => {
    const a = rec.passes.default_auto.packet;
    const b = rec.passes.relaxed_auto.packet;
    const fmtState = (p) => {
      const st = p.status || {};
      const codes = (st.codes && st.codes.length) ? st.codes.join(',') : 'OK';
      return `${st.state || '?'} (${codes})`;
    };
    const fmtPose = (p) => {
      const po = p.data && p.data.pose;
      if (!po || !Number.isFinite(po.px_per_mm)) return '—';
      return `${po.angle_deg.toFixed(1)}°, ${po.px_per_mm.toFixed(1)}`;
    };
    const fmtSig = (p) => {
      const c = p.data && p.data.control;
      const t0 = p.data && p.data.lines && p.data.lines[0];
      if (!c || !Number.isFinite(c.signal)) return '—';
      return `${c.signal.toFixed(1)} / ${t0 && Number.isFinite(t0.signal) ? t0.signal.toFixed(1) : '—'}`;
    };
    lines.push(
      `| ${i + 1} | ${rec.meta.category} | \`${rec.meta.filename}\` | ${rec.width}×${rec.height} | ` +
      `${fmtState(a)} | ${fmtPose(a)} | ${fmtSig(a)} | ` +
      `${fmtState(b)} | ${fmtPose(b)} | ${fmtSig(b)} | ${rec.passes.default_auto.elapsedMs.toFixed(1)} |`
    );
  });

  const fixedRecs = records.filter((r) => r.passes.fixed_roi);
  if (fixedRecs.length) {
    lines.push('');
    lines.push('## Pass C (`fixed_roi` Reference Quantification on Pre-Cropped Bare Strips)');
    lines.push('');
    lines.push('| Image | Res | Rotate | State (Codes) | Control Signal | T_B Signal (ratio) | T_A Signal (ratio) | BG Noise MAD |');
    lines.push('|---|---|---|---|---:|---|---|---:|');
    for (const r of fixedRecs) {
      const p = r.passes.fixed_roi.packet;
      const c = p.data?.control;
      const tb = p.data?.lines?.[0];
      const ta = p.data?.lines?.[1];
      const q = p.data?.quality;
      const codes = (p.status?.codes || []).join(',') || 'OK';
      lines.push(
        `| \`${r.meta.filename}\` | ${r.width}×${r.height} | ${r.passes.fixed_roi.rotateDeg}° | ` +
        `${p.status?.state} (${codes}) | ${fmtNum(c?.signal, 1)} | ` +
        `${fmtNum(tb?.signal, 1)} (${fmtNum(tb?.ratio_to_control, 3)}) | ` +
        `${fmtNum(ta?.signal, 1)} (${fmtNum(ta?.ratio_to_control, 3)}) | ${fmtNum(q?.bg_noise_mad, 2)} |`
      );
    }
  }
  lines.push('');
  return lines.join('\n');
}

// ---------------------------------------------------------------------------
// Main
// ---------------------------------------------------------------------------
async function main() {
  const images = discoverImages();
  if (images.length === 0) {
    console.error('No images found in test_data/. Run `python3 tests/corpus/fetch_corpus.py --fetch` first.');
    process.exit(1);
  }
  fs.mkdirSync(reportsDir, { recursive: true });
  const attrMap = loadAttributionMaps();
  const mod = await createFiaLfaModule();

  const cfgDefaultAuto = {
    registration_mode: 'auto_strip',
    channel: 'G',
    lock_required_frames: 5
  };

  const cfgRelaxedAuto = {
    registration_mode: 'auto_strip',
    channel: 'G',
    max_tilt_deg: 95.0,
    min_px_per_mm: 4.0,
    max_px_per_mm: 180.0,
    edge_margin_px: 2.0,
    lock_required_frames: 5
  };

  const records = [];
  console.log(`Evaluating ${images.length} real image(s) with wasm/dist/lfa_computer.wasm ...\n`);

  for (const fullPath of images) {
    const meta = inferMetadata(fullPath, attrMap);
    const { width, height, rgba } = decodeImageToRGBA(fullPath);

    const passA = runSingleFrameWasm(mod, rgba, width, height, cfgDefaultAuto);
    const passB = runSingleFrameWasm(mod, rgba, width, height, cfgRelaxedAuto);

    const passes = {
      default_auto: passA,
      relaxed_auto: passB
    };

    if (meta.category === 'bare_strip') {
      const rotateDeg = height > width ? 90 : 0;
      const longSide = Math.max(width, height);
      const fixedPpm = Math.max(8.0, longSide / 22.0);
      const cfgFixed = {
        registration_mode: 'fixed_roi',
        channel: 'G',
        rotate_cw_deg: rotateDeg,
        fixed_px_per_mm: fixedPpm,
        min_focus_var: 1.0,
        lock_required_frames: 5
      };
      const passC = runSingleFrameWasm(mod, rgba, width, height, cfgFixed);
      passC.rotateDeg = rotateDeg;
      passes.fixed_roi = passC;
    }

    records.push({
      fullPath,
      filename: meta.filename,
      width,
      height,
      meta,
      passes
    });

    const stA = passA.packet.status;
    const stB = passB.packet.status;
    const codesA = (stA.codes || []).join(',') || 'OK';
    const codesB = (stB.codes || []).join(',') || 'OK';
    console.log(
      `  [${meta.category.padEnd(25)}] ${meta.filename.slice(0, 44).padEnd(44)} ` +
      `${String(width).padStart(4)}x${String(height).padEnd(4)} | ` +
      `A:${stA.state.padEnd(9)} (${codesA.padEnd(24)}) | ` +
      `B:${stB.state.padEnd(9)} (${codesB}) | ${passA.elapsedMs.toFixed(1)}ms`
    );
  }

  // Compute summary stats
  const passAStates = {};
  const passBStates = {};
  const passACodes = {};
  let sumMsA = 0;
  let sumMsB = 0;
  for (const r of records) {
    const sa = r.passes.default_auto.packet.status?.state || 'error';
    const sb = r.passes.relaxed_auto.packet.status?.state || 'error';
    passAStates[sa] = (passAStates[sa] || 0) + 1;
    passBStates[sb] = (passBStates[sb] || 0) + 1;
    const codes = r.passes.default_auto.packet.status?.codes || [];
    if (codes.length === 0) {
      passACodes.OK = (passACodes.OK || 0) + 1;
    } else {
      for (const c of codes) passACodes[c] = (passACodes[c] || 0) + 1;
    }
    sumMsA += r.passes.default_auto.elapsedMs;
    sumMsB += r.passes.relaxed_auto.elapsedMs;
  }

  const summaryStats = {
    passAStates,
    passBStates,
    passACodes,
    avgMsA: sumMsA / records.length,
    avgMsB: sumMsB / records.length
  };

  const htmlOut = path.join(reportsDir, 'lfa_corpus_catalog.html');
  const mdOut = path.join(reportsDir, 'lfa_corpus_summary.md');
  const jsonOut = path.join(reportsDir, 'lfa_corpus_results.json');

  fs.writeFileSync(htmlOut, generateHtmlCatalog(records, summaryStats), 'utf-8');
  fs.writeFileSync(mdOut, generateMarkdownSummary(records, summaryStats), 'utf-8');
  fs.writeFileSync(
    jsonOut,
    JSON.stringify(
      {
        generated_at: new Date().toISOString(),
        summary: summaryStats,
        results: records.map((r) => ({
          filename: r.filename,
          rel: r.meta.rel,
          category: r.meta.category,
          width: r.width,
          height: r.height,
          pass_a: { elapsed_ms: r.passes.default_auto.elapsedMs, packet: r.passes.default_auto.packet },
          pass_b: { elapsed_ms: r.passes.relaxed_auto.elapsedMs, packet: r.passes.relaxed_auto.packet },
          pass_c_fixed: r.passes.fixed_roi
            ? { elapsed_ms: r.passes.fixed_roi.elapsedMs, rotate_deg: r.passes.fixed_roi.rotateDeg, packet: r.passes.fixed_roi.packet }
            : null
        }))
      },
      null,
      2
    ),
    'utf-8'
  );

  console.log('\nCatalog generated successfully:');
  console.log(`  HTML Visual Catalog : ${htmlOut}`);
  console.log(`  Markdown Summary    : ${mdOut}`);
  console.log(`  JSON Results Dump   : ${jsonOut}`);
}

main().catch((err) => {
  console.error('[FAIL]', err);
  process.exit(1);
});
