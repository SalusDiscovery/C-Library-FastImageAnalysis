#!/usr/bin/env node
/**
 * Builds the 100-Frame Guided Real-World LFA Benchmark Dataset
 * (20 Curated Quantifiable Real Masters x 5 Handheld Alignment Variants = 100 Images)
 *
 * Output (gitignored):
 *   test_data/guided_100/<master_id>_<variant_id>.jpg   (100 real-photo frames)
 *   test_data/guided_100/ground_truth.json              (exact GT ctrl_x, ctrl_y, angle, px_per_mm)
 *
 * Usage:
 *   node tests/corpus/build_guided_dataset.mjs
 */

import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { execFileSync } from 'node:child_process';
import { fileURLToPath } from 'node:url';

const __dirname = path.dirname(fileURLToPath(import.meta.url));
const repoRoot = path.resolve(__dirname, '../..');
const testDataDir = path.join(repoRoot, 'test_data');
const mastersPath = path.join(__dirname, 'guided_masters.json');
const outDir = path.join(testDataDir, 'guided_100');

const VARIANTS = [
  { id: 'v0_tight',       tier: 'tight',   label: 'Tight (+1.0°, ~1.5%)',        dangle: +1.0, dx_frac: +0.012, dy_frac: -0.010, zoom: 1.00 },
  { id: 'v1_nom_ccw',     tier: 'nominal', label: 'Nominal (-4.5°, ~4.8%)',      dangle: -4.5, dx_frac: -0.038, dy_frac: +0.030, zoom: 0.92 },
  { id: 'v2_nom_cw',      tier: 'nominal', label: 'Nominal (+5.0°, ~5.3%)',      dangle: +5.0, dx_frac: +0.042, dy_frac: -0.032, zoom: 1.08 },
  { id: 'v3_loose_far',   tier: 'loose',   label: 'Loose Far (-8.5°, ~7.6%)',    dangle: -8.5, dx_frac: +0.058, dy_frac: +0.050, zoom: 0.80 },
  { id: 'v4_loose_close', tier: 'loose',   label: 'Loose Close (+9.0°, ~7.5%)',  dangle: +9.0, dx_frac: -0.058, dy_frac: -0.048, zoom: 1.18 }
];

function normalizeAngle180(deg) {
  let a = deg;
  while (a <= -180) a += 360;
  while (a > 180) a -= 360;
  return a;
}

function decodeImageToRGB(imgPath) {
  const tmpBmp = path.join(os.tmpdir(), `fia_gd_in_${process.pid}_${Math.random().toString(36).slice(2)}.bmp`);
  try {
    execFileSync('/usr/bin/sips', ['-s', 'format', 'bmp', imgPath, '--out', tmpBmp], { stdio: 'ignore' });
    const buf = fs.readFileSync(tmpBmp);
    const off = buf.readUInt32LE(10);
    const w = buf.readInt32LE(18);
    const rh = buf.readInt32LE(22);
    const bpp = buf.readUInt16LE(28);
    const topDown = rh < 0;
    const h = Math.abs(rh);
    const step = bpp / 8;
    const stride = Math.floor((bpp * w + 31) / 32) * 4;
    const rgb = new Uint8Array(w * h * 3);
    for (let y = 0; y < h; y++) {
      const sy = topDown ? y : (h - 1 - y);
      const srcRow = off + sy * stride;
      const dstRow = y * w * 3;
      for (let x = 0; x < w; x++) {
        const si = srcRow + x * step;
        const di = dstRow + x * 3;
        rgb[di + 0] = buf[si + 2];
        rgb[di + 1] = buf[si + 1];
        rgb[di + 2] = buf[si + 0];
      }
    }
    return { width: w, height: h, rgb };
  } finally {
    if (fs.existsSync(tmpBmp)) {
      try { fs.unlinkSync(tmpBmp); } catch {}
    }
  }
}

function writeRgbAsJpeg(rgb, width, height, destJpg) {
  const rowStride = Math.floor((24 * width + 31) / 32) * 4;
  const pixelBytes = rowStride * height;
  const bmp = Buffer.alloc(54 + pixelBytes);
  bmp.write('BM', 0, 'ascii');
  bmp.writeUInt32LE(54 + pixelBytes, 2);
  bmp.writeUInt32LE(54, 10);
  bmp.writeUInt32LE(40, 14);
  bmp.writeInt32LE(width, 18);
  bmp.writeInt32LE(-height, 22); // top-down
  bmp.writeUInt16LE(1, 26);
  bmp.writeUInt16LE(24, 28);
  bmp.writeUInt32LE(0, 30);
  bmp.writeUInt32LE(pixelBytes, 34);

  for (let y = 0; y < height; y++) {
    const srcRow = y * width * 3;
    const dstRow = 54 + y * rowStride;
    for (let x = 0; x < width; x++) {
      const si = srcRow + x * 3;
      const di = dstRow + x * 3;
      bmp[di + 0] = rgb[si + 2];
      bmp[di + 1] = rgb[si + 1];
      bmp[di + 2] = rgb[si + 0];
    }
  }

  const tmpBmp = path.join(os.tmpdir(), `fia_gd_out_${process.pid}_${Math.random().toString(36).slice(2)}.bmp`);
  try {
    fs.writeFileSync(tmpBmp, bmp);
    execFileSync('/usr/bin/sips', ['-s', 'format', 'jpeg', '-s', 'formatOptions', '90', tmpBmp, '--out', destJpg], {
      stdio: 'ignore'
    });
  } finally {
    if (fs.existsSync(tmpBmp)) {
      try { fs.unlinkSync(tmpBmp); } catch {}
    }
  }
}

function warpMasterToGuidedFrame(src, master, variant, guideTickNorm) {
  const portrait = master.orientation === 'portrait';
  const outW = portrait ? 640 : 960;
  const outH = portrait ? 960 : 640;
  const minDim = Math.min(outW, outH);

  const guideAngle = portrait ? -90.0 : 0.0;
  const tickX = portrait ? 0.5 * (outW - 1) : guideTickNorm * (outW - 1);
  const tickY = portrait ? (1.0 - guideTickNorm) * (outH - 1) : 0.5 * (outH - 1);

  // Target realistic handheld membrane width (~66 px at 1.0x -> ~14.7 px/mm, varying 0.80x..1.18x across variants)
  const targetWindowW = 66.0;
  const scale = (targetWindowW / master.window_w_px) * variant.zoom;

  const gtCtrlX = tickX + variant.dx_frac * minDim;
  const gtCtrlY = tickY + variant.dy_frac * minDim;
  const gtAngle = normalizeAngle180(guideAngle + variant.dangle);
  const rotRad = ((gtAngle - master.flow_angle_deg) * Math.PI) / 180.0;
  const cosR = Math.cos(rotRad);
  const sinR = Math.sin(rotRad);

  const out = new Uint8Array(outW * outH * 3);
  const sw = src.width;
  const sh = src.height;
  const srgb = src.rgb;
  const padBench = Boolean(master.pad_bench);

  // Deterministic lightweight noise for synthetic matte bench padding on pre-cropped Valeri strips
  let rng = (master.id.charCodeAt(0) * 131 + variant.id.charCodeAt(1) * 977) >>> 0;
  const nextGrain = () => {
    rng = (1664525 * rng + 1013904223) >>> 0;
    return ((rng / 4294967296) - 0.5) * 6.0;
  };

  for (let oy = 0; oy < outH; oy++) {
    const dy = (oy - gtCtrlY) / scale;
    const dstRow = oy * outW * 3;
    for (let ox = 0; ox < outW; ox++) {
      const dx = (ox - gtCtrlX) / scale;
      const sx = master.ctrl_x + dx * cosR + dy * sinR;
      const sy = master.ctrl_y - dx * sinR + dy * cosR;
      const di = dstRow + ox * 3;

      if (padBench && (sx < -1.5 || sy < -1.5 || sx > sw + 0.5 || sy > sh + 0.5)) {
        const g = nextGrain();
        out[di + 0] = Math.max(0, Math.min(255, Math.round(46 + g)));
        out[di + 1] = Math.max(0, Math.min(255, Math.round(49 + g)));
        out[di + 2] = Math.max(0, Math.min(255, Math.round(55 + g)));
        continue;
      }

      const csx = Math.max(0, Math.min(sw - 1, sx));
      const csy = Math.max(0, Math.min(sh - 1, sy));
      const x0 = Math.floor(csx);
      const y0 = Math.floor(csy);
      const x1 = Math.min(x0 + 1, sw - 1);
      const y1 = Math.min(y0 + 1, sh - 1);
      const ax = csx - x0;
      const ay = csy - y0;

      const i00 = (y0 * sw + x0) * 3;
      const i10 = (y0 * sw + x1) * 3;
      const i01 = (y1 * sw + x0) * 3;
      const i11 = (y1 * sw + x1) * 3;

      let r = (1 - ay) * ((1 - ax) * srgb[i00 + 0] + ax * srgb[i10 + 0]) +
              ay * ((1 - ax) * srgb[i01 + 0] + ax * srgb[i11 + 0]);
      let g = (1 - ay) * ((1 - ax) * srgb[i00 + 1] + ax * srgb[i10 + 1]) +
              ay * ((1 - ax) * srgb[i01 + 1] + ax * srgb[i11 + 1]);
      let b = (1 - ay) * ((1 - ax) * srgb[i00 + 2] + ax * srgb[i10 + 2]) +
              ay * ((1 - ax) * srgb[i01 + 2] + ax * srgb[i11 + 2]);

      if (padBench) {
        // Soft 1.5px anti-aliased edge against the matte lab bench
        const ex = Math.min(sx + 1.0, (sw - 1) - sx + 1.0);
        const ey = Math.min(sy + 1.0, (sh - 1) - sy + 1.0);
        const alpha = Math.max(0, Math.min(1, Math.min(ex, ey) / 1.5));
        const gr = nextGrain();
        r = alpha * r + (1 - alpha) * (46 + gr);
        g = alpha * g + (1 - alpha) * (49 + gr);
        b = alpha * b + (1 - alpha) * (55 + gr);
      }

      out[di + 0] = Math.max(0, Math.min(255, Math.round(r)));
      out[di + 1] = Math.max(0, Math.min(255, Math.round(g)));
      out[di + 2] = Math.max(0, Math.min(255, Math.round(b)));
    }
  }

  return {
    rgb: out,
    width: outW,
    height: outH,
    gt: {
      tick_x: Number(tickX.toFixed(2)),
      tick_y: Number(tickY.toFixed(2)),
      ctrl_x: Number(gtCtrlX.toFixed(2)),
      ctrl_y: Number(gtCtrlY.toFixed(2)),
      angle_deg: Number(gtAngle.toFixed(2)),
      window_w_px: Number((master.window_w_px * scale).toFixed(2)),
      px_per_mm_est: Number(((master.window_w_px * scale) / 4.5).toFixed(2))
    }
  };
}

function main() {
  const cfg = JSON.parse(fs.readFileSync(mastersPath, 'utf-8'));
  const guideTickNorm = cfg.guide_tick_norm ?? 0.65;
  fs.mkdirSync(outDir, { recursive: true });

  const entries = [];
  console.log(`Building 100-frame guided real-photo benchmark (${cfg.masters.length} masters x ${VARIANTS.length} variants) ...`);

  for (const master of cfg.masters) {
    const srcPath = path.join(testDataDir, master.rel_path);
    if (!fs.existsSync(srcPath)) {
      throw new Error(`Missing master image: ${srcPath}`);
    }
    const src = decodeImageToRGB(srcPath);

    for (const variant of VARIANTS) {
      const filename = `${master.id}_${variant.id}.jpg`;
      const destPath = path.join(outDir, filename);
      const warped = warpMasterToGuidedFrame(src, master, variant, guideTickNorm);
      writeRgbAsJpeg(warped.rgb, warped.width, warped.height, destPath);

      entries.push({
        filename,
        rel_path: path.join('guided_100', filename),
        master_id: master.id,
        master_rel_path: master.rel_path,
        strip_type: master.strip_type,
        assay_status: master.assay_status,
        orientation: master.orientation,
        notes: master.notes,
        variant_id: variant.id,
        variant_tier: variant.tier,
        variant_label: variant.label,
        perturb: {
          dangle_deg: variant.dangle,
          dx_frac: variant.dx_frac,
          dy_frac: variant.dy_frac,
          zoom: variant.zoom
        },
        width: warped.width,
        height: warped.height,
        gt: warped.gt
      });
    }
    console.log(`  + ${master.id.padEnd(24)} (${master.strip_type.padEnd(10)}, ${master.orientation.padEnd(9)}, ${master.assay_status}) -> 5 variants`);
  }

  const gtPath = path.join(outDir, 'ground_truth.json');
  fs.writeFileSync(
    gtPath,
    JSON.stringify(
      {
        schema_version: '1.0',
        generated_at: new Date().toISOString(),
        guide_tick_norm: guideTickNorm,
        total_frames: entries.length,
        masters_count: cfg.masters.length,
        variants_per_master: VARIANTS.length,
        frames: entries
      },
      null,
      2
    ),
    'utf-8'
  );

  console.log(`\nDone! Generated ${entries.length} real-photo frames in ${outDir}`);
  console.log(`Ground truth written to ${gtPath}`);
}

main();
