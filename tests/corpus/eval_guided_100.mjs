#!/usr/bin/env node
/**
 * 100-Frame Guided vs. Unguided Real-World LFA Evaluator & Visual Catalog Generator
 *
 * Evaluates `wasm/dist/lfa_computer.wasm` cold (single-frame) across all 100 frames
 * in `test_data/guided_100/` (20 quantifiable real masters x 5 alignment perturbations)
 * comparing:
 *   - Guided Mode   (user-selected `landscape` or `portrait` + center guideline + Control tick mark)
 *   - Unguided Mode (`guide_orientation: "auto"`, no viewfinder orientation/tick prior)
 *
 * Generates:
 *   - test_data/reports/lfa_guided_100_catalog.html  (interactive visual overlay catalog)
 *   - test_data/reports/lfa_guided_100_summary.md    (head-to-head Markdown benchmark report)
 *   - test_data/reports/lfa_guided_100_results.json  (raw JSON dump)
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
const guidedDir = path.join(testDataDir, 'guided_100');
const reportsDir = path.join(testDataDir, 'reports');
const wasmJsPath = path.join(repoRoot, 'wasm/dist/lfa_computer.js');
const overlayJsPath = path.join(repoRoot, 'wasm/js/fia-overlay.js');

const require = createRequire(import.meta.url);
const createFiaLfaModule = require(wasmJsPath);
const FIAOverlay = require(overlayJsPath);

function decodeImageToRGBA(imagePath) {
  const tmpBmp = path.join(os.tmpdir(), `fia_g100_${process.pid}_${Math.random().toString(36).slice(2)}.bmp`);
  try {
    execFileSync('/usr/bin/sips', ['-s', 'format', 'bmp', imagePath, '--out', tmpBmp], { stdio: 'ignore' });
    const buf = fs.readFileSync(tmpBmp);
    const off = buf.readUInt32LE(10);
    const w = buf.readInt32LE(18);
    const rh = buf.readInt32LE(22);
    const bpp = buf.readUInt16LE(28);
    const topDown = rh < 0;
    const h = Math.abs(rh);
    const step = bpp / 8;
    const stride = Math.floor((bpp * w + 31) / 32) * 4;
    const rgba = new Uint8Array(w * h * 4);
    for (let y = 0; y < h; y++) {
      const sy = topDown ? y : (h - 1 - y);
      const srcRow = off + sy * stride;
      const dstRow = y * w * 4;
      for (let x = 0; x < w; x++) {
        const si = srcRow + x * step;
        const di = dstRow + x * 4;
        rgba[di + 0] = buf[si + 2];
        rgba[di + 1] = buf[si + 1];
        rgba[di + 2] = buf[si + 0];
        rgba[di + 3] = 255;
      }
    }
    return { width: w, height: h, rgba };
  } finally {
    if (fs.existsSync(tmpBmp)) {
      try { fs.unlinkSync(tmpBmp); } catch {}
    }
  }
}

function runRollingSequenceWasm(mod, frames, configObj) {
  const handle = mod._fia_lfa_create();
  if (!handle) throw new Error('fia_lfa_create failed');
  let rgbaPtr = 0;
  let rgbaCap = 0;
  try {
    const cfgStr = JSON.stringify(configObj);
    const cfgLen = mod.lengthBytesUTF8(cfgStr) + 1;
    const cfgPtr = mod._fia_alloc(cfgLen);
    mod.stringToUTF8(cfgStr, cfgPtr, cfgLen);
    const okCfg = mod._fia_configure(handle, cfgPtr);
    mod._fia_free(cfgPtr);
    if (!okCfg) throw new Error(`fia_configure failed: ${mod.UTF8ToString(mod._fia_last_error(handle))}`);

    const packets = [];
    const times = [];
    for (let i = 0; i < frames.length; i++) {
      const f = frames[i];
      if (f.rgba.byteLength > rgbaCap) {
        if (rgbaPtr) mod._fia_free(rgbaPtr);
        rgbaPtr = mod._fia_alloc(f.rgba.byteLength);
        rgbaCap = f.rgba.byteLength;
      }
      mod.HEAPU8.set(f.rgba, rgbaPtr);
      const t0 = performance.now();
      const jsonPtr = mod._fia_compute_rgba(handle, rgbaPtr, f.width, f.height, i + 1, (i + 1) * 33.3, i === frames.length - 1 ? 1 : 0, 180);
      times.push(performance.now() - t0);
      packets.push(JSON.parse(mod.UTF8ToString(jsonPtr)));
    }
    return { packets, times, lastPacket: packets[packets.length - 1] };
  } finally {
    if (rgbaPtr) mod._fia_free(rgbaPtr);
    mod._fia_destroy(handle);
  }
}

function makeNoisyVariant(src, sigma, glareOpt, seed) {
  let a = seed >>> 0;
  const rand = () => {
    a = (a + 0x6D2B79F5) >>> 0;
    let t = Math.imul(a ^ (a >>> 15), 1 | a);
    t = (t + Math.imul(t ^ (t >>> 7), 61 | t)) ^ t;
    return ((t ^ (t >>> 14)) >>> 0) / 4294967296;
  };
  let spare = null;
  const randn = () => {
    if (spare !== null) { const v = spare; spare = null; return v; }
    let u = 0, v = 0;
    while (u <= 1e-12) u = rand();
    while (v <= 1e-12) v = rand();
    const r = Math.sqrt(-2 * Math.log(u));
    const th = 2 * Math.PI * v;
    spare = r * Math.sin(th);
    return r * Math.cos(th);
  };
  const { rgba: s, width: w, height: h } = src;
  const out = new Uint8Array(s.length);
  for (let y = 0; y < h; y++) {
    for (let x = 0; x < w; x++) {
      const i = (y * w + x) * 4;
      let add = 0;
      if (glareOpt) {
        const dx = (x - glareOpt.cx) / glareOpt.rx;
        const dy = (y - glareOpt.cy) / glareOpt.ry;
        const d2 = dx * dx + dy * dy;
        if (d2 < 9) add = glareOpt.delta * Math.exp(-0.5 * d2);
      }
      for (let c = 0; c < 3; c++) {
        const v = Math.round(s[i + c] + add + (sigma > 0 ? randn() * sigma : 0));
        out[i + c] = v <= 0 ? 0 : (v >= 255 ? 255 : v);
      }
      out[i + 3] = 255;
    }
  }
  return { rgba: out, width: w, height: h };
}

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
    if (!okCfg) throw new Error(`fia_configure failed: ${mod.UTF8ToString(mod._fia_last_error(handle))}`);

    rgbaPtr = mod._fia_alloc(rgba.byteLength);
    mod.HEAPU8.set(rgba, rgbaPtr);

    const t0 = performance.now();
    const jsonPtr = mod._fia_compute_rgba(handle, rgbaPtr, width, height, 1, 0.0, 1, 180);
    const elapsedMs = performance.now() - t0;
    const packet = JSON.parse(mod.UTF8ToString(jsonPtr));
    return { elapsedMs, packet };
  } finally {
    if (rgbaPtr) mod._fia_free(rgbaPtr);
    mod._fia_destroy(handle);
  }
}

function angleDiff360(a, b) {
  const d = Math.abs(a - b) % 360;
  return Math.min(d, 360 - d);
}

function angleDiff180(a, b) {
  const d = Math.abs(a - b) % 180;
  return Math.min(d, 180 - d);
}

function evaluateAgainstGT(packet, gt) {
  const st = packet.status || {};
  const ok = Boolean(st.ok);
  const ctrlOv = (packet.overlays || []).find((o) => o.role === 'control_line' && o.coords && o.coords.length >= 4);
  const pose = packet.data?.pose;
  let ctrlErrPx = null;
  let angErr360 = null;
  let angErr180 = null;
  let detCtrl = null;

  if (ctrlOv) {
    detCtrl = {
      x: 0.5 * (ctrlOv.coords[0] + ctrlOv.coords[2]),
      y: 0.5 * (ctrlOv.coords[1] + ctrlOv.coords[3])
    };
    ctrlErrPx = Math.hypot(detCtrl.x - gt.ctrl_x, detCtrl.y - gt.ctrl_y);
  }
  if (pose && Number.isFinite(pose.angle_deg)) {
    angErr360 = angleDiff360(pose.angle_deg, gt.angle_deg);
    angErr180 = angleDiff180(pose.angle_deg, gt.angle_deg);
  }

  const posTolPx = Math.max(26.0, 0.55 * gt.window_w_px);
  const gtHit = ok && ctrlErrPx !== null && ctrlErrPx <= posTolPx && angErr360 !== null && angErr360 <= 12.0;
  const gtHitAnyDir = ok && ctrlErrPx !== null && ctrlErrPx <= posTolPx && angErr180 !== null && angErr180 <= 12.0;
  const flipped180 = gtHitAnyDir && !gtHit;

  return {
    ok,
    state: st.state || 'error',
    codes: st.codes || [],
    detCtrl,
    ctrlErrPx,
    angErr360,
    angErr180,
    posTolPx,
    gtHit,
    gtHitAnyDir,
    flipped180
  };
}

function median(arr) {
  if (!arr.length) return null;
  const s = arr.slice().sort((a, b) => a - b);
  return s[Math.floor(s.length / 2)];
}

function aggregateMetrics(items, modeKey) {
  const n = items.length;
  let tracking = 0, gtHit = 0, gtHitAnyDir = 0, flipped = 0, wrongLock = 0, degraded = 0, searching = 0;
  const ctrlErrs = [], angErrs = [], times = [];

  for (const it of items) {
    const run = it[modeKey];
    const ev = run.eval;
    times.push(run.elapsedMs);
    if (ev.ok) {
      tracking++;
      if (ev.gtHit) {
        gtHit++;
        ctrlErrs.push(ev.ctrlErrPx);
        angErrs.push(ev.angErr360);
      } else if (ev.flipped180) {
        flipped++;
        gtHitAnyDir++;
      } else {
        wrongLock++;
      }
      if (ev.gtHit) gtHitAnyDir++;
    } else if (ev.state === 'degraded') {
      degraded++;
    } else {
      searching++;
    }
  }
  return {
    n,
    tracking,
    gtHit,
    gtHitPct: n ? (100 * gtHit) / n : 0,
    gtHitAnyDir,
    flipped,
    wrongLock,
    degraded,
    searching,
    medCtrlErrPx: median(ctrlErrs),
    medAngErrDeg: median(angErrs),
    meanMs: times.length ? times.reduce((a, b) => a + b, 0) / times.length : 0
  };
}

function escHtml(s) {
  return String(s == null ? '' : s)
    .replace(/&/g, '&amp;')
    .replace(/</g, '&lt;')
    .replace(/>/g, '&gt;')
    .replace(/"/g, '&quot;');
}

function fmt(v, d = 1) {
  return Number.isFinite(v) ? v.toFixed(d) : '—';
}

function buildProfileSvg(packet) {
  const vec = packet && packet.vectors;
  if (!vec || !Array.isArray(vec.x_mm) || vec.x_mm.length < 4 || !Array.isArray(vec.raw)) {
    return `<div class="no-profile">No 1D profile produced on this pass.</div>`;
  }
  const x = vec.x_mm, raw = vec.raw, bg = vec.bg, sig = vec.sig_rel, sm = vec.smooth;
  const W = 460, H = 165, padL = 36, padR = 10, padT = 14, gap = 16, plotW = W - padL - padR, h1 = 58, y2 = padT + h1 + gap, h2 = 58;
  const xMin = Math.min(...x), xMax = Math.max(...x), xSpan = Math.max(1e-6, xMax - xMin);
  const sx = (v) => padL + ((v - xMin) / xSpan) * plotW;
  const pathOf = (ys, yMin, yMax, y0, hh) => {
    const sp = Math.max(1e-6, yMax - yMin);
    return x.map((xv, i) => `${i === 0 ? 'M' : 'L'}${sx(xv).toFixed(1)},${(y0 + hh - ((ys[i] - yMin) / sp) * hh).toFixed(1)}`).join(' ');
  };
  const topVals = bg ? raw.concat(bg) : raw;
  const tMin = Math.min(...topVals) - 4, tMax = Math.max(...topVals) + 4;
  const botVals = (sig || []).concat(sm || []);
  const bMin = Math.min(0, ...(botVals.length ? botVals : [0])) - 2;
  const bMax = Math.max(15, ...(botVals.length ? botVals : [15])) + 4;

  const guides = [];
  const syBot = (v) => y2 + h2 - ((v - bMin) / Math.max(1e-6, bMax - bMin)) * h2;
  const zeroY = syBot(0);

  // Shaded LUMC peak shoulder regions [left_x_mm, right_x_mm] on smoothed curve
  const shadePeak = (ln, fillColor, strokeColor) => {
    if (!ln || !ln.edges_valid || !sm || !Number.isFinite(ln.left_x_mm) || !Number.isFinite(ln.right_x_mm)) return;
    if (ln.right_x_mm <= ln.left_x_mm) return;
    const pts = [];
    let firstX = null, lastX = null;
    for (let i = 0; i < x.length; i++) {
      if (x[i] >= ln.left_x_mm && x[i] <= ln.right_x_mm) {
        const px = sx(x[i]).toFixed(1);
        const py = syBot(sm[i]).toFixed(1);
        if (firstX === null) firstX = px;
        lastX = px;
        pts.push(`${px},${py}`);
      }
    }
    if (pts.length >= 2) {
      const zy = Math.min(y2 + h2, Math.max(y2, zeroY)).toFixed(1);
      guides.push(`<polygon points="${firstX},${zy} ${pts.join(' ')} ${lastX},${zy}" fill="${fillColor}" opacity="0.24"/>`);
      guides.push(`<line x1="${firstX}" y1="${y2}" x2="${firstX}" y2="${y2 + h2}" stroke="${strokeColor}" stroke-width="1" opacity="0.65"/>`);
      guides.push(`<line x1="${lastX}" y1="${y2}" x2="${lastX}" y2="${y2 + h2}" stroke="${strokeColor}" stroke-width="1" opacity="0.65"/>`);
    }
  };
  shadePeak(packet.data?.control, '#ef4444', '#f87171');
  for (const ln of packet.data?.lines || []) shadePeak(ln, '#a855f7', '#c084fc');

  if (xMin <= 0 && xMax >= 0) {
    const x0 = sx(0).toFixed(1);
    guides.push(`<line x1="${x0}" y1="${padT}" x2="${x0}" y2="${padT + h1}" stroke="#ef4444" stroke-width="1" stroke-dasharray="3 2"/>`);
    guides.push(`<line x1="${x0}" y1="${y2}" x2="${x0}" y2="${y2 + h2}" stroke="#ef4444" stroke-width="1" stroke-dasharray="3 2"/>`);
  }
  for (const ln of packet.data?.lines || []) {
    if (Number.isFinite(ln.expected_x_mm) && ln.expected_x_mm >= xMin && ln.expected_x_mm <= xMax) {
      const lx = sx(ln.expected_x_mm).toFixed(1);
      guides.push(`<line x1="${lx}" y1="${y2}" x2="${lx}" y2="${y2 + h2}" stroke="#a855f7" stroke-width="1" stroke-dasharray="3 2"/>`);
    }
  }
  return `<svg class="profile-svg" viewBox="0 0 ${W} ${H}" xmlns="http://www.w3.org/2000/svg">
    <rect x="0" y="0" width="${W}" height="${H}" rx="6" fill="#0f172a"/>
    <rect x="${padL}" y="${padT}" width="${plotW}" height="${h1}" fill="#111827" stroke="#334155"/>
    <text x="${padL + 3}" y="${padT - 3}" fill="#94a3b8" font-size="9">Raw (slate) &amp; ALS Baseline (amber)</text>
    ${guides.join('')}
    <path d="${pathOf(raw, tMin, tMax, padT, h1)}" fill="none" stroke="#cbd5e1" stroke-width="1.2"/>
    ${bg ? `<path d="${pathOf(bg, tMin, tMax, padT, h1)}" fill="none" stroke="#f59e0b" stroke-width="1.2" stroke-dasharray="3 2"/>` : ''}
    <rect x="${padL}" y="${y2}" width="${plotW}" height="${h2}" fill="#111827" stroke="#334155"/>
    <text x="${padL + 3}" y="${y2 - 3}" fill="#94a3b8" font-size="9">Baseline-Subtracted Signal (cyan) &amp; Smoothed (violet)</text>
    ${sig ? `<path d="${pathOf(sig, bMin, bMax, y2, h2)}" fill="none" stroke="#38bdf8" stroke-width="1.1" opacity="0.8"/>` : ''}
    ${sm ? `<path d="${pathOf(sm, bMin, bMax, y2, h2)}" fill="none" stroke="#c084fc" stroke-width="1.6"/>` : ''}
    <text x="${padL}" y="${H - 3}" fill="#64748b" font-size="8.5">${xMin.toFixed(1)} mm</text>
    <text x="${padL + plotW}" y="${H - 3}" fill="#64748b" font-size="8.5" text-anchor="end">${xMax.toFixed(1)} mm</text>
  </svg>`;
}

function buildGtOverlaySvg(gt, w, h) {
  const r = 10;
  return `<svg viewBox="0 0 ${w} ${h}" preserveAspectRatio="xMidYMid meet" style="position:absolute;inset:0;width:100%;height:100%;pointer-events:none;">
    <circle cx="${gt.ctrl_x}" cy="${gt.ctrl_y}" r="${r}" fill="none" stroke="#22d3ee" stroke-width="2" stroke-dasharray="3 2"/>
    <line x1="${gt.ctrl_x - r - 4}" y1="${gt.ctrl_y}" x2="${gt.ctrl_x + r + 4}" y2="${gt.ctrl_y}" stroke="#22d3ee" stroke-width="1.5"/>
    <line x1="${gt.ctrl_x}" y1="${gt.ctrl_y - r - 4}" x2="${gt.ctrl_x}" y2="${gt.ctrl_y + r + 4}" stroke="#22d3ee" stroke-width="1.5"/>
  </svg>`;
}

function renderModeDetails(run, gt) {
  const pkt = run.packet;
  const ev = run.eval;
  const p = pkt.data?.pose;
  const c = pkt.data?.control;
  const ta = pkt.data?.lines?.[0];
  const q = pkt.data?.quality;
  const codes = ev.codes.length ? ev.codes.join(', ') : 'OK';
  const hitBadge = ev.gtHit
    ? `<span class="badge badge-hit">GT C-LOCK PASS</span>`
    : ev.flipped180
      ? `<span class="badge badge-warn">180° FLIPPED</span>`
      : ev.ok
        ? `<span class="badge badge-miss">WRONG FEATURE LOCK</span>`
        : `<span class="badge badge-${escHtml(ev.state)}">${escHtml(ev.state.toUpperCase())}</span>`;

  return `
    <div class="pass-summary">
      ${hitBadge}
      <span class="pill">codes: <code>${escHtml(codes)}</code></span>
      <span class="pill">WASM: <strong>${run.elapsedMs.toFixed(1)} ms</strong></span>
      ${ev.ctrlErrPx !== null ? `<span class="pill">C err: <strong>${ev.ctrlErrPx.toFixed(1)} px</strong></span>` : ''}
      ${ev.angErr360 !== null ? `<span class="pill">ang err: <strong>${ev.angErr360.toFixed(1)}°</strong></span>` : ''}
    </div>
    <div class="metrics-row">
      <div><strong>Pose:</strong> ${p ? `ang=${fmt(p.angle_deg, 1)}° (GT ${fmt(gt.angle_deg, 1)}°), ppm=${fmt(p.px_per_mm, 1)}` : '—'}</div>
      <div><strong>Quant:</strong> C=<strong>${fmt(c?.signal, 1)}</strong> ${c?.edges_valid ? `[${fmt(c.left_x_mm, 1)}, ${fmt(c.right_x_mm, 1)}]` : ''} | T_A=<strong>${fmt(ta?.signal, 1)}</strong> (T_A/C=<strong>${fmt(ta?.ratio_to_control, 3)}</strong>, SNR=${fmt(ta?.snr, 1)}, conf=${fmt(ta?.confidence, 2)}) | MAD=${fmt(q?.bg_noise_mad, 2)}</div>
    </div>
    ${buildProfileSvg(pkt)}
  `;
}

function generateHtmlCatalog(records, summaries, rollingReport) {
  const mkTableRow = (label, g, u) => `
    <tr>
      <td><strong>${escHtml(label)}</strong></td>
      <td>${g.n}</td>
      <td><strong>${g.gtHit}/${g.n} (${g.gtHitPct.toFixed(1)}%)</strong></td>
      <td>${u.gtHit}/${u.n} (${u.gtHitPct.toFixed(1)}%)</td>
      <td>+${(g.gtHitPct - u.gtHitPct).toFixed(1)}%</td>
      <td>${g.wrongLock} vs ${u.wrongLock}</td>
      <td>${g.flipped} vs ${u.flipped}</td>
      <td>${g.medCtrlErrPx !== null ? g.medCtrlErrPx.toFixed(1) + ' px' : '—'}</td>
      <td>${g.medAngErrDeg !== null ? g.medAngErrDeg.toFixed(2) + '°' : '—'}</td>
      <td>${g.meanMs.toFixed(1)} ms</td>
    </tr>`;

  const masterOptions = [...new Set(records.map((r) => r.master_id))]
    .map((id) => `<option value="${escHtml(id)}">${escHtml(id)}</option>`)
    .join('');

  const cardsHtml = records.map((rec, idx) => {
    const svgGuided = FIAOverlay.overlaysToSVGString(rec.guided.packet.overlays || [], rec.width, rec.height);
    const svgUnguided = FIAOverlay.overlaysToSVGString(rec.unguided.packet.overlays || [], rec.width, rec.height);
    const svgGt = buildGtOverlaySvg(rec.gt, rec.width, rec.height);
    const imgHref = `../guided_100/${encodeURIComponent(rec.filename)}`;
    const gHit = rec.guided.eval.gtHit ? 'hit' : 'miss';
    const uHit = rec.unguided.eval.gtHit ? 'hit' : 'miss';

    return `
    <article class="card" data-master="${escHtml(rec.master_id)}" data-type="${escHtml(rec.strip_type)}"
             data-orient="${escHtml(rec.orientation)}" data-tier="${escHtml(rec.variant_tier)}"
             data-assay="${escHtml(rec.assay_status)}" data-ghit="${gHit}" data-uhit="${uHit}">
      <div class="card-header">
        <div>
          <span class="card-idx">#${idx + 1}</span>
          <span class="cat-badge cat-${escHtml(rec.strip_type)}">${rec.strip_type === 'bare_strip' ? 'Bare Strip' : 'Cassette'}</span>
          <span class="cat-badge cat-${escHtml(rec.orientation)}">${escHtml(rec.orientation)}</span>
          <span class="cat-badge cat-assay-${escHtml(rec.assay_status)}">${escHtml(rec.assay_status.replace(/_/g, ' '))}</span>
          <span class="cat-badge cat-tier">${escHtml(rec.variant_label)}</span>
          <h3 class="card-title">${escHtml(rec.filename)}</h3>
        </div>
        <div class="card-meta">${rec.width}&times;${rec.height} | zoom ${rec.perturb.zoom.toFixed(2)}&times;</div>
      </div>
      <div class="card-notes">${escHtml(rec.notes)}</div>
      <div class="pass-tabs">
        <button class="tab-btn active" data-card="${idx}" data-pass="guided">
          Guided (${escHtml(rec.orientation)}) <span class="mini-dot dot-${gHit}"></span>
        </button>
        <button class="tab-btn" data-card="${idx}" data-pass="unguided">
          Unguided (auto) <span class="mini-dot dot-${uHit}"></span>
        </button>
        <button class="tab-btn" data-card="${idx}" data-pass="raw">Raw + GT Crosshair</button>
      </div>
      <div class="card-body">
        <div class="visual-col">
          <div class="overlay-stage" style="aspect-ratio:${rec.width}/${rec.height};">
            <img src="${imgHref}" alt="${escHtml(rec.filename)}" loading="lazy"/>
            <div class="overlay-layer active" data-card="${idx}" data-layer="guided">${svgGuided}${svgGt}</div>
            <div class="overlay-layer" data-card="${idx}" data-layer="unguided">${svgUnguided}${svgGt}</div>
            <div class="overlay-layer" data-card="${idx}" data-layer="raw">${svgGt}</div>
          </div>
          <div class="overlay-legend">
            <span><i style="background:#facc15"></i>C Tick Guide</span>
            <span><i style="background:#22d3ee"></i>GT True C Crosshair</span>
            <span><i style="background:#ef4444"></i>Detected C</span>
            <span><i style="background:#a855f7"></i>Detected T_A</span>
            <span><i style="background:#38bdf8"></i>Tracking Box</span>
          </div>
        </div>
        <div class="details-col">
          <div class="details-pane active" data-card="${idx}" data-pane="guided">${renderModeDetails(rec.guided, rec.gt)}</div>
          <div class="details-pane" data-card="${idx}" data-pane="unguided">${renderModeDetails(rec.unguided, rec.gt)}</div>
          <div class="details-pane" data-card="${idx}" data-pane="raw">
            <div class="no-profile">GT Control Line: (${rec.gt.ctrl_x}, ${rec.gt.ctrl_y}), GT Angle: ${rec.gt.angle_deg}°, Est Scale: ${rec.gt.px_per_mm_est} px/mm</div>
          </div>
        </div>
      </div>
    </article>`;
  }).join('\n');

  const gAll = summaries.overall.guided;
  const uAll = summaries.overall.unguided;

  return `<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="utf-8"/>
<meta name="viewport" content="width=device-width, initial-scale=1"/>
<title>FastImageAnalysis — 100-Frame Guided vs. Unguided Real-World LFA Catalog</title>
<style>
  :root { color-scheme: dark; --bg:#0b1120; --panel:#111827; --panel2:#1e293b; --border:#263248; --text:#e2e8f0; --muted:#94a3b8; }
  * { box-sizing: border-box; }
  body { margin:0; padding:22px; background:var(--bg); color:var(--text); font-family:system-ui,-apple-system,sans-serif; line-height:1.4; }
  .container { max-width:1460px; margin:0 auto; }
  .hero { background:linear-gradient(135deg,#111827,#172554); border:1px solid var(--border); border-radius:14px; padding:20px 24px; margin-bottom:18px; }
  .hero h1 { margin:0 0 6px; font-size:1.5rem; }
  .hero p { margin:0 0 14px; color:#cbd5e1; font-size:0.93rem; }
  .scorecard { display:grid; grid-template-columns:repeat(auto-fit,minmax(175px,1fr)); gap:10px; margin-bottom:14px; }
  .score-box { background:rgba(15,23,42,.82); border:1px solid var(--border); border-radius:10px; padding:10px 14px; }
  .score-val { font-size:1.35rem; font-weight:700; color:#f8fafc; }
  .score-val.good { color:#4ade80; }
  .score-lbl { font-size:0.75rem; color:var(--muted); text-transform:uppercase; letter-spacing:0.04em; }
  .summary-table { width:100%; border-collapse:collapse; font-size:0.83rem; background:#0f172a; border-radius:8px; overflow:hidden; }
  .summary-table th, .summary-table td { border-bottom:1px solid #1e293b; padding:7px 10px; text-align:left; }
  .summary-table th { background:#1e293b; color:#cbd5e1; font-weight:600; }
  .toolbar { display:flex; flex-wrap:wrap; gap:8px; align-items:center; justify-content:space-between; margin-bottom:16px; padding:11px 14px; background:var(--panel); border:1px solid var(--border); border-radius:10px; position:sticky; top:8px; z-index:20; box-shadow:0 8px 24px rgba(0,0,0,.45); }
  .btn-group { display:flex; flex-wrap:wrap; gap:6px; align-items:center; }
  .filter-btn, .gpass-btn, select { background:var(--panel2); color:var(--text); border:1px solid #334155; border-radius:7px; padding:5px 10px; cursor:pointer; font-size:0.82rem; }
  .filter-btn.active, .gpass-btn.active { background:#0284c7; border-color:#38bdf8; color:#fff; }
  .card { background:var(--panel); border:1px solid var(--border); border-radius:12px; padding:14px 16px; margin-bottom:14px; }
  .card.hidden { display:none; }
  .card-header { display:flex; flex-wrap:wrap; justify-content:space-between; align-items:center; gap:6px; margin-bottom:4px; }
  .card-idx { color:var(--muted); font-weight:700; margin-right:4px; }
  .card-title { display:inline; font-size:0.98rem; margin:0 0 0 6px; }
  .card-meta { font-size:0.8rem; color:var(--muted); }
  .card-notes { font-size:0.83rem; color:#cbd5e1; margin-bottom:8px; }
  .cat-badge { display:inline-block; font-size:0.7rem; font-weight:700; text-transform:uppercase; padding:2px 7px; border-radius:999px; margin-right:4px; }
  .cat-bare_strip { background:#1e3a8a; color:#bfdbfe; }
  .cat-cassette { background:#064e3b; color:#a7f3d0; }
  .cat-landscape { background:#334155; color:#e2e8f0; }
  .cat-portrait { background:#581c87; color:#e9d5ff; }
  .cat-tier { background:#1e293b; color:#93c5fd; border:1px solid #334155; }
  .cat-assay-t_darker_than_c { background:#7c2d12; color:#fed7aa; }
  .cat-assay-positive, .cat-assay-faint_positive { background:#701a75; color:#f5d0fe; }
  .cat-assay-negative { background:#1f2937; color:#d1d5db; }
  .pass-tabs { display:flex; flex-wrap:wrap; gap:6px; margin-bottom:10px; }
  .tab-btn { background:#0f172a; color:#cbd5e1; border:1px solid #334155; border-radius:7px; padding:5px 10px; cursor:pointer; font-size:0.81rem; display:inline-flex; align-items:center; gap:6px; }
  .tab-btn.active { background:#1e293b; border-color:#38bdf8; color:#fff; font-weight:600; }
  .mini-dot { width:8px; height:8px; border-radius:50%; display:inline-block; }
  .dot-hit { background:#22c55e; }
  .dot-miss { background:#ef4444; }
  .card-body { display:grid; grid-template-columns:minmax(280px,1.05fr) minmax(300px,1fr); gap:14px; align-items:start; }
  @media (max-width:920px) { .card-body { grid-template-columns:1fr; } }
  .overlay-stage { position:relative; width:100%; max-height:460px; background:#020617; border:1px solid #334155; border-radius:8px; overflow:hidden; }
  .overlay-stage img { display:block; width:100%; height:100%; object-fit:contain; }
  .overlay-layer { position:absolute; inset:0; pointer-events:none; display:none; }
  .overlay-layer.active { display:block; }
  .overlay-layer svg line, .overlay-layer svg polygon, .overlay-layer svg polyline, .overlay-layer svg rect, .overlay-layer svg circle { vector-effect:non-scaling-stroke; stroke-width:2.2px; }
  .overlay-legend { display:flex; flex-wrap:wrap; gap:9px; font-size:0.74rem; color:var(--muted); margin-top:6px; }
  .overlay-legend i { display:inline-block; width:9px; height:9px; border-radius:2px; margin-right:4px; vertical-align:-1px; }
  .details-pane { display:none; }
  .details-pane.active { display:block; }
  .pass-summary { display:flex; flex-wrap:wrap; gap:5px; align-items:center; margin-bottom:7px; }
  .badge { padding:2px 8px; border-radius:6px; font-size:0.75rem; font-weight:700; }
  .badge-hit { background:#14532d; color:#86efac; border:1px solid #22c55e; }
  .badge-warn { background:#78350f; color:#fde68a; border:1px solid #f59e0b; }
  .badge-miss, .badge-error { background:#7f1d1d; color:#fecaca; border:1px solid #ef4444; }
  .badge-degraded { background:#78350f; color:#fde68a; border:1px solid #f59e0b; }
  .badge-searching { background:#334155; color:#e2e8f0; border:1px solid #64748b; }
  .pill { background:#1e293b; border:1px solid #334155; border-radius:6px; padding:2px 7px; font-size:0.78rem; color:#cbd5e1; }
  .metrics-row { background:#0f172a; border:1px solid #1e293b; border-radius:7px; padding:7px 10px; font-size:0.81rem; margin-bottom:8px; display:flex; flex-direction:column; gap:3px; }
  .profile-svg { width:100%; height:auto; display:block; border:1px solid #1e293b; border-radius:6px; }
  .no-profile { background:#0f172a; border:1px dashed #334155; border-radius:7px; padding:12px; font-size:0.81rem; color:var(--muted); text-align:center; }
  code { background:#1e293b; padding:1px 4px; border-radius:4px; color:#e0f2fe; }
</style>
</head>
<body>
<div class="container">
  <header class="hero">
    <h1>100-Frame Guided vs. Unguided Real-World LFA Benchmark Catalog</h1>
    <p>
      <strong>20 quantifiable real LFA masters</strong> (7 bare/open strips + 13 cassettes; zero boxes/swabs/blank strips) &times;
      <strong>5 handheld framing variants</strong> (tight &plusmn;1&deg;/1.5%, nominal &plusmn;5&deg;/5%, loose &plusmn;9&deg;/8%, zoom 0.80&times;&ndash;1.18&times;) = <strong>100 single-frame WASM runs</strong>,
      single Test line <code>T_A</code>, comparing user-selected <strong>Landscape / Portrait Viewfinder Guides + Control Tick Mark</strong> vs. unguided <code>auto</code>.
    </p>
    <div class="scorecard">
      <div class="score-box"><div class="score-val good">${gAll.gtHit} / ${gAll.n} (${gAll.gtHitPct.toFixed(1)}%)</div><div class="score-lbl">Guided GT C-Lock Accuracy</div></div>
      <div class="score-box"><div class="score-val">${uAll.gtHit} / ${uAll.n} (${uAll.gtHitPct.toFixed(1)}%)</div><div class="score-lbl">Unguided GT C-Lock Accuracy</div></div>
      <div class="score-box"><div class="score-val good">+${(gAll.gtHitPct - uAll.gtHitPct).toFixed(1)}%</div><div class="score-lbl">Accuracy Gain from Guides</div></div>
      <div class="score-box"><div class="score-val">${gAll.medCtrlErrPx !== null ? gAll.medCtrlErrPx.toFixed(1) + ' px' : '—'}</div><div class="score-lbl">Guided Median C-Line Error</div></div>
      <div class="score-box"><div class="score-val">${gAll.medAngErrDeg !== null ? gAll.medAngErrDeg.toFixed(2) + '°' : '—'}</div><div class="score-lbl">Guided Median Angle Error</div></div>
      <div class="score-box"><div class="score-val">${gAll.meanMs.toFixed(1)} ms</div><div class="score-lbl">Mean Single-Frame WASM</div></div>
    </div>
    <table class="summary-table">
      <thead>
        <tr>
          <th>Slice</th><th>Frames</th><th>Guided GT C-Lock</th><th>Unguided GT C-Lock</th><th>Gain</th>
          <th>Wrong-Lock (G vs U)</th><th>180° Flip (G vs U)</th><th>Guided Med C-Err</th><th>Guided Med Ang-Err</th><th>WASM ms</th>
        </tr>
      </thead>
      <tbody>
        ${mkTableRow('All 100 Real Frames', summaries.overall.guided, summaries.overall.unguided)}
        ${mkTableRow('Bare / Open Strips', summaries.byType.bare_strip.guided, summaries.byType.bare_strip.unguided)}
        ${mkTableRow('Plastic Cassettes', summaries.byType.cassette.guided, summaries.byType.cassette.unguided)}
        ${mkTableRow('Landscape Viewfinder', summaries.byOrient.landscape.guided, summaries.byOrient.landscape.unguided)}
        ${mkTableRow('Portrait Viewfinder', summaries.byOrient.portrait.guided, summaries.byOrient.portrait.unguided)}
        ${mkTableRow('Tier: Tight (±1°, ~1.5%)', summaries.byTier.tight.guided, summaries.byTier.tight.unguided)}
        ${mkTableRow('Tier: Nominal (±5°, ~5%)', summaries.byTier.nominal.guided, summaries.byTier.nominal.unguided)}
        ${mkTableRow('Tier: Loose (±9°, ~8%)', summaries.byTier.loose.guided, summaries.byTier.loose.unguided)}
        ${mkTableRow('Hard Positive: T_A >= C', summaries.byAssay.t_darker_than_c.guided, summaries.byAssay.t_darker_than_c.unguided)}
      </tbody>
    </table>
    ${rollingReport && rollingReport.length ? `
    <h2 style="font-size:1.05rem;margin:18px 0 8px;">20-Master Rolling Profile Aggregation (N=5 Variants + N=9 Handheld Jitter/Glare, Rosner ESD) &amp; Dual Local BG (ALS vs. Warrick Method)</h2>
    <table class="summary-table">
      <thead>
        <tr>
          <th>Master</th><th>5-Var Roll (n/5)</th><th>ESD Culled</th><th>Key</th>
          <th>C: ALS / Warrick</th><th>C Shoulders (mm)</th><th>T_A: ALS / Warrick</th>
          <th>MAD (1f &rarr; Roll)</th><th>N=9 Jitter+1Glare ESD (0.99)</th><th>Roll ms</th>
        </tr>
      </thead>
      <tbody>
        ${rollingReport.map((r) => `<tr>
          <td><strong>${escHtml(r.master_id)}</strong></td>
          <td>${r.varRoll.bufCount}/5 (${r.varRoll.okFrames}/5 ok)</td>
          <td>${r.varRoll.culled}</td>
          <td>#${r.varRoll.keyFrame}</td>
          <td>${fmt(r.varRoll.cAls, 1)} / ${fmt(r.varRoll.cWauc, 1)}</td>
          <td>${r.varRoll.cEdges || '—'}</td>
          <td>${fmt(r.varRoll.taAls, 1)} / ${fmt(r.varRoll.taWauc, 1)}</td>
          <td>${fmt(r.varRoll.singleMad, 2)} &rarr; <strong>${fmt(r.varRoll.rollMad, 2)}</strong></td>
          <td>${r.glareBurst.ok ? `buf=${r.glareBurst.bufCount}/9, cull=${r.glareBurst.culled}, key=#${r.glareBurst.keyFrame} (${r.glareBurst.keyAvoidedOutlier ? 'clean' : 'OUTLIER!'})` : 'FAIL'}</td>
          <td>${fmt(r.varRoll.meanMs, 1)} ms</td>
        </tr>`).join('')}
      </tbody>
    </table>` : ''}
  </header>

  <div class="toolbar">
    <div class="btn-group">
      <button class="filter-btn active" data-f="all">All (100)</button>
      <button class="filter-btn" data-f="bare_strip">Bare Strips (35)</button>
      <button class="filter-btn" data-f="cassette">Cassettes (65)</button>
      <button class="filter-btn" data-f="landscape">Landscape (50)</button>
      <button class="filter-btn" data-f="portrait">Portrait (50)</button>
      <button class="filter-btn" data-f="t_darker_than_c">T_A &ge; C (15)</button>
      <button class="filter-btn" data-f="tight">Tight</button>
      <button class="filter-btn" data-f="nominal">Nominal</button>
      <button class="filter-btn" data-f="loose">Loose</button>
      <button class="filter-btn" data-f="gmiss">Guided Misses</button>
      <select id="master-select"><option value="">All 20 Masters</option>${masterOptions}</select>
    </div>
    <div class="btn-group">
      <span style="font-size:0.8rem;color:var(--muted);">View:</span>
      <button class="gpass-btn active" data-gp="guided">Guided</button>
      <button class="gpass-btn" data-gp="unguided">Unguided</button>
      <button class="gpass-btn" data-gp="raw">Raw + GT</button>
    </div>
  </div>

  <main id="catalog">${cardsHtml}</main>
</div>
<script>
  let activeFilter = 'all';
  let activeMaster = '';

  function applyFilters() {
    document.querySelectorAll('.card').forEach((c) => {
      let ok = true;
      if (activeMaster && c.dataset.master !== activeMaster) ok = false;
      if (ok && activeFilter !== 'all') {
        if (activeFilter === 'bare_strip' || activeFilter === 'cassette') ok = (c.dataset.type === activeFilter);
        else if (activeFilter === 'landscape' || activeFilter === 'portrait') ok = (c.dataset.orient === activeFilter);
        else if (activeFilter === 'tight' || activeFilter === 'nominal' || activeFilter === 'loose') ok = (c.dataset.tier === activeFilter);
        else if (activeFilter === 't_darker_than_c') ok = (c.dataset.assay === 't_darker_than_c');
        else if (activeFilter === 'gmiss') ok = (c.dataset.ghit === 'miss');
      }
      c.classList.toggle('hidden', !ok);
    });
  }

  function setCardPass(idx, pass) {
    document.querySelectorAll('.overlay-layer[data-card="' + idx + '"]').forEach((el) => el.classList.toggle('active', el.dataset.layer === pass));
    document.querySelectorAll('.details-pane[data-card="' + idx + '"]').forEach((el) => el.classList.toggle('active', el.dataset.pane === pass));
    document.querySelectorAll('.tab-btn[data-card="' + idx + '"]').forEach((el) => el.classList.toggle('active', el.dataset.pass === pass));
  }

  document.querySelectorAll('.tab-btn').forEach((b) => b.addEventListener('click', () => setCardPass(b.dataset.card, b.dataset.pass)));
  document.querySelectorAll('.gpass-btn').forEach((b) => b.addEventListener('click', () => {
    document.querySelectorAll('.gpass-btn').forEach((x) => x.classList.remove('active'));
    b.classList.add('active');
    const p = b.dataset.gp;
    document.querySelectorAll('.card').forEach((_, i) => setCardPass(i, p));
  }));
  document.querySelectorAll('.filter-btn').forEach((b) => b.addEventListener('click', () => {
    document.querySelectorAll('.filter-btn').forEach((x) => x.classList.remove('active'));
    b.classList.add('active');
    activeFilter = b.dataset.f;
    applyFilters();
  }));
  document.getElementById('master-select').addEventListener('change', (e) => {
    activeMaster = e.target.value;
    applyFilters();
  });
</script>
</body>
</html>`;
}

function generateMarkdownSummary(records, summaries, rollingReport) {
  const lines = [];
  lines.push('# 100-Frame Guided vs. Unguided Real-World LFA Benchmark');
  lines.push('');
  lines.push(`- **Generated:** ${new Date().toISOString()}`);
  lines.push(`- **Dataset:** 20 quantifiable real LFA masters (7 bare/open strips + 13 cassettes) × 5 framing variants = **100 real-photo frames**`);
  lines.push(`- **Visual Catalog:** [lfa_guided_100_catalog.html](file://${path.join(reportsDir, 'lfa_guided_100_catalog.html')})`);
  lines.push(`- **Target Lines:** Single Test line \`T_A\` (\`-5.5 mm\` from Control \`C\`)`);
  lines.push('');
  lines.push('## Head-to-Head Summary: Guided Viewfinder vs. Unguided Auto');
  lines.push('');
  lines.push('| Slice | Frames | Guided GT C-Lock | Unguided GT C-Lock | Gain | Wrong-Lock (G vs U) | 180° Flip (G vs U) | Guided Med C-Err | Guided Med Ang-Err | WASM ms |');
  lines.push('|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|');

  const row = (lbl, g, u) =>
    `| ${lbl} | ${g.n} | **${g.gtHit}/${g.n} (${g.gtHitPct.toFixed(1)}%)** | ${u.gtHit}/${u.n} (${u.gtHitPct.toFixed(1)}%) | +${(g.gtHitPct - u.gtHitPct).toFixed(1)}% | ${g.wrongLock} vs ${u.wrongLock} | ${g.flipped} vs ${u.flipped} | ${g.medCtrlErrPx !== null ? g.medCtrlErrPx.toFixed(1) + ' px' : '—'} | ${g.medAngErrDeg !== null ? g.medAngErrDeg.toFixed(2) + '°' : '—'} | ${g.meanMs.toFixed(1)} |`;

  lines.push(row('All 100 Real Frames', summaries.overall.guided, summaries.overall.unguided));
  lines.push(row('Bare / Open Strips', summaries.byType.bare_strip.guided, summaries.byType.bare_strip.unguided));
  lines.push(row('Plastic Cassettes', summaries.byType.cassette.guided, summaries.byType.cassette.unguided));
  lines.push(row('Landscape Viewfinder', summaries.byOrient.landscape.guided, summaries.byOrient.landscape.unguided));
  lines.push(row('Portrait Viewfinder', summaries.byOrient.portrait.guided, summaries.byOrient.portrait.unguided));
  lines.push(row('Tier: Tight (±1°, ~1.5%)', summaries.byTier.tight.guided, summaries.byTier.tight.unguided));
  lines.push(row('Tier: Nominal (±5°, ~5%)', summaries.byTier.nominal.guided, summaries.byTier.nominal.unguided));
  lines.push(row('Tier: Loose (±9°, ~8%)', summaries.byTier.loose.guided, summaries.byTier.loose.unguided));
  lines.push(row('Hard Positive: T_A >= C', summaries.byAssay.t_darker_than_c.guided, summaries.byAssay.t_darker_than_c.unguided));

  lines.push('');
  lines.push('## Per-Master Breakdown (5 Alignment Variants Each)');
  lines.push('');
  lines.push('| Master | Type | Orient | Assay | Guided GT Hits (/5) | Unguided GT Hits (/5) | Guided C / T_A (v0_tight) | Notes / Failure Codes |');
  lines.push('|---|---|---|---|---:|---:|---|---|');

  const masters = [...new Set(records.map((r) => r.master_id))];
  for (const mid of masters) {
    const sub = records.filter((r) => r.master_id === mid);
    const m0 = sub[0];
    const gHits = sub.filter((r) => r.guided.eval.gtHit).length;
    const uHits = sub.filter((r) => r.unguided.eval.gtHit).length;
    const v0 = m0.guided.packet;
    const quantStr = v0.data?.control
      ? `C=${v0.data.control.signal.toFixed(1)}, T_A=${v0.data.lines?.[0]?.signal?.toFixed(1) ?? '—'}`
      : '—';
    const failCodes = [...new Set(sub.filter((r) => !r.guided.eval.gtHit).map((r) =>
      r.guided.eval.ok ? (r.guided.eval.flipped180 ? 'FLIP_180' : 'WRONG_LOCK') : (r.guided.eval.codes.join(',') || r.guided.eval.state)
    ))].join('; ') || '5/5 PASS';
    lines.push(`| \`${mid}\` | ${m0.strip_type} | ${m0.orientation} | ${m0.assay_status} | **${gHits}/5** | ${uHits}/5 | ${quantStr} | ${failCodes} |`);
  }
  if (rollingReport && rollingReport.length) {
    lines.push('');
    lines.push('## 20-Master Rolling Profile Aggregation (N=5 Variants + N=9 Jitter/Glare, Rosner ESD) & ALS vs. Warrick Method');
    lines.push('');
    lines.push('| Master | 5-Var Roll Buf | ESD Culled | Key | C (ALS / Warrick) | C Shoulders (mm) | T_A (ALS / Warrick) | MAD (1f → Roll) | N=9 Jitter+1Glare ESD | Roll ms |');
    lines.push('|---|---|---|---|---|---|---|---:|---|---:|');
    for (const r of rollingReport) {
      const gb = r.glareBurst.ok
        ? `buf=${r.glareBurst.bufCount}/9, cull=${r.glareBurst.culled}, key=#${r.glareBurst.keyFrame} (${r.glareBurst.keyAvoidedOutlier ? 'clean' : 'OUTLIER'})`
        : 'FAIL';
      lines.push(`| \`${r.master_id}\` | ${r.varRoll.bufCount}/5 (${r.varRoll.okFrames} ok) | ${r.varRoll.culled} | #${r.varRoll.keyFrame} | ${fmt(r.varRoll.cAls, 1)} / ${fmt(r.varRoll.cWauc, 1)} | ${r.varRoll.cEdges || '—'} | ${fmt(r.varRoll.taAls, 1)} / ${fmt(r.varRoll.taWauc, 1)} | ${fmt(r.varRoll.singleMad, 2)} → ${fmt(r.varRoll.rollMad, 2)} | ${gb} | ${fmt(r.varRoll.meanMs, 1)} |`);
    }
  }
  lines.push('');
  return lines.join('\n');
}

async function main() {
  const gtPath = path.join(guidedDir, 'ground_truth.json');
  if (!fs.existsSync(gtPath)) {
    console.error('Missing test_data/guided_100/ground_truth.json. Run `node tests/corpus/build_guided_dataset.mjs` first.');
    process.exit(1);
  }
  const gtDoc = JSON.parse(fs.readFileSync(gtPath, 'utf-8'));
  fs.mkdirSync(reportsDir, { recursive: true });
  const mod = await createFiaLfaModule();

  console.log(`Evaluating ${gtDoc.frames.length} guided real-world frames (Guided vs. Unguided) ...\n`);
  const records = [];
  const decodedByFile = new Map();

  for (const entry of gtDoc.frames) {
    const fullPath = path.join(testDataDir, entry.rel_path);
    const decoded = decodeImageToRGBA(fullPath);
    decodedByFile.set(entry.filename, decoded);
    const { width, height, rgba } = decoded;

    const guidedRun = runSingleFrameWasm(mod, rgba, width, height, {
      registration_mode: 'auto_strip',
      guide_orientation: entry.orientation,
      guide_tick_norm: gtDoc.guide_tick_norm ?? 0.65,
      channel: 'G',
      compute_auc: true,
      lock_required_frames: 5
    });
    guidedRun.eval = evaluateAgainstGT(guidedRun.packet, entry.gt);

    const unguidedRun = runSingleFrameWasm(mod, rgba, width, height, {
      registration_mode: 'auto_strip',
      guide_orientation: 'auto',
      channel: 'G',
      compute_auc: true,
      lock_required_frames: 5
    });
    unguidedRun.eval = evaluateAgainstGT(unguidedRun.packet, entry.gt);

    records.push({
      ...entry,
      width,
      height,
      guided: guidedRun,
      unguided: unguidedRun
    });
  }

  const slicePair = (arr) => ({
    guided: aggregateMetrics(arr, 'guided'),
    unguided: aggregateMetrics(arr, 'unguided')
  });

  const summaries = {
    overall: slicePair(records),
    byType: {
      bare_strip: slicePair(records.filter((r) => r.strip_type === 'bare_strip')),
      cassette: slicePair(records.filter((r) => r.strip_type === 'cassette'))
    },
    byOrient: {
      landscape: slicePair(records.filter((r) => r.orientation === 'landscape')),
      portrait: slicePair(records.filter((r) => r.orientation === 'portrait'))
    },
    byTier: {
      tight: slicePair(records.filter((r) => r.variant_tier === 'tight')),
      nominal: slicePair(records.filter((r) => r.variant_tier === 'nominal')),
      loose: slicePair(records.filter((r) => r.variant_tier === 'loose'))
    },
    byAssay: {
      t_darker_than_c: slicePair(records.filter((r) => r.assay_status === 't_darker_than_c'))
    }
  };

  // Print clean console scorecard
  const gA = summaries.overall.guided;
  const uA = summaries.overall.unguided;
  console.log(`=== 100-FRAME REAL-WORLD BENCHMARK SCORECARD ===`);
  console.log(`  OVERALL    : Guided=${gA.gtHit}/${gA.n} (${gA.gtHitPct.toFixed(1)}%) vs Unguided=${uA.gtHit}/${uA.n} (${uA.gtHitPct.toFixed(1)}%) | Gain=+${(gA.gtHitPct - uA.gtHitPct).toFixed(1)}% | WASM=${gA.meanMs.toFixed(1)}ms`);
  console.log(`  Bare Strips: Guided=${summaries.byType.bare_strip.guided.gtHit}/${summaries.byType.bare_strip.guided.n} vs Unguided=${summaries.byType.bare_strip.unguided.gtHit}/${summaries.byType.bare_strip.unguided.n}`);
  console.log(`  Cassettes  : Guided=${summaries.byType.cassette.guided.gtHit}/${summaries.byType.cassette.guided.n} vs Unguided=${summaries.byType.cassette.unguided.gtHit}/${summaries.byType.cassette.unguided.n}`);
  console.log(`  T_A >= C   : Guided=${summaries.byAssay.t_darker_than_c.guided.gtHit}/${summaries.byAssay.t_darker_than_c.guided.n} vs Unguided=${summaries.byAssay.t_darker_than_c.unguided.gtHit}/${summaries.byAssay.t_darker_than_c.unguided.n}`);
  console.log(`  Tiers (G)  : Tight=${summaries.byTier.tight.guided.gtHit}/${summaries.byTier.tight.guided.n}, Nominal=${summaries.byTier.nominal.guided.gtHit}/${summaries.byTier.nominal.guided.n}, Loose=${summaries.byTier.loose.guided.gtHit}/${summaries.byTier.loose.guided.n}\n`);

  const masters = [...new Set(records.map((r) => r.master_id))];
  for (const mid of masters) {
    const sub = records.filter((r) => r.master_id === mid);
    const gh = sub.filter((r) => r.guided.eval.gtHit).length;
    const uh = sub.filter((r) => r.unguided.eval.gtHit).length;
    const errs = sub.filter((r) => !r.guided.eval.gtHit).map((r) => {
      const e = r.guided.eval;
      return `${r.variant_id.slice(0,2)}:${e.ok ? (e.flipped180 ? 'FLIP' : `WRONG(${e.ctrlErrPx?.toFixed(0)}px)`) : (e.codes.join('+') || e.state)}`;
    });
    console.log(`  ${mid.padEnd(24)} (${sub[0].strip_type.padEnd(10)}, ${sub[0].orientation.padEnd(9)}) | G:${gh}/5  U:${uh}/5 | ${errs.length ? errs.join(' ') : '5/5 PASS'}`);
  }

  // 20-Master Rolling Profile Aggregation (N=5 Variants + N=9 Jitter/Glare) + ALS vs. Warrick Method
  console.log('\n=== 20-MASTER ROLLING PROFILE (N=5 VARIANTS & N=9 JITTER+GLARE, ROSNER ESD) & ALS vs. WARRICK ===');
  const rollingReport = [];
  for (let mi = 0; mi < masters.length; mi++) {
    const mid = masters[mi];
    const sub = records.filter((r) => r.master_id === mid);
    const orient = sub[0].orientation;
    const varFrames = sub.map((r) => decodedByFile.get(r.filename));

    const rollBaseCfg = {
      registration_mode: 'auto_strip',
      guide_orientation: orient,
      guide_tick_norm: gtDoc.guide_tick_norm ?? 0.65,
      channel: 'G',
      compute_auc: true,
      rolling_frames: 5,
      burst_agg_mode: 'profile_mean',
      rolling_outlier_confidence: 0.95
    };

    const rollAls = runRollingSequenceWasm(mod, varFrames, { ...rollBaseCfg, local_bg_mode: 'als' });
    const rollWauc = runRollingSequenceWasm(mod, varFrames, { ...rollBaseCfg, local_bg_mode: 'warrick' });

    const okAlsPkts = rollAls.packets.filter((p) => p.status?.ok);
    const okWaucPkts = rollWauc.packets.filter((p) => p.status?.ok);
    const lastOkAls = okAlsPkts.length ? okAlsPkts[okAlsPkts.length - 1] : null;
    const lastOkWauc = okWaucPkts.length ? okWaucPkts[okWaucPkts.length - 1] : null;
    const singleMads = sub.map((r) => r.guided.packet?.data?.quality?.bg_noise_mad).filter(Number.isFinite);
    const singleMadMean = singleMads.length ? singleMads.reduce((a, b) => a + b, 0) / singleMads.length : NaN;

    const cObj = lastOkAls?.data?.control;
    const cEdges = cObj?.edges_valid ? `[${fmt(cObj.left_x_mm, 2)}, ${fmt(cObj.right_x_mm, 2)}]` : '';

    // Sequence B: N=9 noisy frames from v0_tight (sigma=7) with 1 localized dark smudge on frame #5 (index 4)
    const v0Img = decodedByFile.get(sub[0].filename);
    const gt0 = sub[0].gt;
    const angRad = (gt0.angle_deg * Math.PI) / 180;
    const ux = Math.cos(angRad), uy = Math.sin(angRad);
    const smearOffPx = -5.5 * (gt0.px_per_mm_est || 15);
    const glareOpt = {
      cx: gt0.ctrl_x + smearOffPx * ux,
      cy: gt0.ctrl_y + smearOffPx * uy,
      rx: Math.max(12, 0.35 * gt0.window_w_px),
      ry: Math.max(12, 0.35 * gt0.window_w_px),
      delta: -85
    };
    const burst9 = [];
    for (let k = 0; k < 9; k++) {
      burst9.push(makeNoisyVariant(v0Img, 7.0, k === 4 ? glareOpt : null, 9000 + mi * 31 + k));
    }
    const glareEsd = runRollingSequenceWasm(mod, burst9, {
      ...rollBaseCfg,
      rolling_frames: 9,
      rolling_outlier_confidence: 0.99,
      local_bg_mode: 'als'
    });
    const gLast = glareEsd.lastPacket;
    const gOk = Boolean(gLast?.status?.ok);

    const row = {
      master_id: mid,
      varRoll: {
        okFrames: okAlsPkts.length,
        bufCount: lastOkAls?.data?.quality?.rolling_buffer_count ?? 0,
        culled: lastOkAls?.data?.quality?.rolling_culled ?? 0,
        keyFrame: lastOkAls?.data?.quality?.key_frame_index ?? 0,
        cAls: lastOkAls?.data?.control?.signal ?? NaN,
        cWauc: lastOkWauc?.data?.control?.signal ?? NaN,
        cEdges,
        taAls: lastOkAls?.data?.lines?.[0]?.signal ?? NaN,
        taWauc: lastOkWauc?.data?.lines?.[0]?.signal ?? NaN,
        singleMad: singleMadMean,
        rollMad: lastOkAls?.data?.quality?.bg_noise_mad ?? NaN,
        meanMs: rollAls.times.reduce((a, b) => a + b, 0) / rollAls.times.length
      },
      glareBurst: {
        ok: gOk,
        bufCount: gLast?.data?.quality?.rolling_buffer_count ?? 0,
        culled: gLast?.data?.quality?.rolling_culled ?? 0,
        keyFrame: gLast?.data?.quality?.key_frame_index ?? 0,
        keyAvoidedOutlier: gOk && (gLast?.data?.quality?.key_frame_index !== 5),
        mad: gLast?.data?.quality?.bg_noise_mad ?? NaN
      }
    };
    rollingReport.push(row);
    console.log(
      `  ${mid.padEnd(24)} | 5-Var buf=${row.varRoll.bufCount}/5 (ok=${row.varRoll.okFrames}) cull=${row.varRoll.culled} key=#${row.varRoll.keyFrame} | ` +
      `C=${fmt(row.varRoll.cAls, 1)}/${fmt(row.varRoll.cWauc, 1)} TA=${fmt(row.varRoll.taAls, 1)}/${fmt(row.varRoll.taWauc, 1)} ` +
      `MAD:${fmt(row.varRoll.singleMad, 2)}->${fmt(row.varRoll.rollMad, 2)} | ` +
      `Glare9: ${row.glareBurst.ok ? `buf=${row.glareBurst.bufCount}/9 cull=${row.glareBurst.culled} key=#${row.glareBurst.keyFrame}` : 'FAIL'} | ${fmt(row.varRoll.meanMs, 1)}ms`
    );
  }

  const htmlOut = path.join(reportsDir, 'lfa_guided_100_catalog.html');
  const mdOut = path.join(reportsDir, 'lfa_guided_100_summary.md');
  const jsonOut = path.join(reportsDir, 'lfa_guided_100_results.json');

  fs.writeFileSync(htmlOut, generateHtmlCatalog(records, summaries, rollingReport), 'utf-8');
  fs.writeFileSync(mdOut, generateMarkdownSummary(records, summaries, rollingReport), 'utf-8');
  fs.writeFileSync(jsonOut, JSON.stringify({ generated_at: new Date().toISOString(), summaries, rollingReport, records }, null, 2), 'utf-8');

  console.log(`\nReports generated:`);
  console.log(`  HTML Catalog : ${htmlOut}`);
  console.log(`  MD Summary   : ${mdOut}`);
}

main().catch((err) => {
  console.error('[FAIL]', err);
  process.exit(1);
});
