#!/usr/bin/env node
/**
 * Offline Replay & Diagnostic CLI for 9-frame Phone Debug Bundles (`lfa-debug-9f-*.json`)
 *
 * Usage:
 *   node tests/wasm/replay_debug_bundle.mjs <bundle.json> [--config '{"..."}'] [--dump-pngs <out_dir>]
 *
 * Decodes the lossless PNG raw frames captured on the phone (zero external npm dependencies),
 * displays every recorded fiducial/glare/calibration metric, and replays the exact 9-frame
 * sequence through local `wasm/dist/lfa_computer.js` for bit-exact diagnosis & regression testing.
 */

import fs from 'node:fs';
import path from 'node:path';
import zlib from 'node:zlib';
import { fileURLToPath } from 'node:url';
import { createRequire } from 'node:module';

const __dirname = path.dirname(fileURLToPath(import.meta.url));
const ROOT = path.resolve(__dirname, '..', '..');
const require = createRequire(import.meta.url);

function paethPredictor(a, b, c) {
  const p = a + b - c;
  const pa = Math.abs(p - a);
  const pb = Math.abs(p - b);
  const pc = Math.abs(p - c);
  return (pa <= pb && pa <= pc) ? a : (pb <= pc ? b : c);
}

/**
 * Pure-Node lossless 8-bit RGB/RGBA PNG -> RGBA Uint8Array decoder.
 */
export function decodePngDataUrlToRgba(dataUrl) {
  const comma = dataUrl.indexOf(',');
  const b64 = comma >= 0 ? dataUrl.slice(comma + 1) : dataUrl;
  const buf = Buffer.from(b64, 'base64');
  if (buf.length < 33 || buf.readUInt32BE(0) !== 0x89504e47) {
    throw new Error('Invalid PNG header');
  }
  let offset = 8;
  let width = 0;
  let height = 0;
  let bitDepth = 0;
  let colorType = 0;
  const idatChunks = [];
  while (offset + 8 <= buf.length) {
    const len = buf.readUInt32BE(offset);
    const type = buf.toString('ascii', offset + 4, offset + 8);
    const data = buf.subarray(offset + 8, offset + 8 + len);
    if (type === 'IHDR') {
      width = data.readUInt32BE(0);
      height = data.readUInt32BE(4);
      bitDepth = data[8];
      colorType = data[9];
    } else if (type === 'IDAT') {
      idatChunks.push(data);
    } else if (type === 'IEND') {
      break;
    }
    offset += 12 + len;
  }
  if (bitDepth !== 8 || (colorType !== 2 && colorType !== 6 && colorType !== 0)) {
    throw new Error(`Unsupported PNG bitDepth=${bitDepth} colorType=${colorType}`);
  }
  const bpp = colorType === 6 ? 4 : (colorType === 2 ? 3 : 1);
  const raw = zlib.inflateSync(Buffer.concat(idatChunks));
  const stride = width * bpp;
  const recon = Buffer.alloc(height * stride);

  for (let y = 0; y < height; y++) {
    const filter = raw[y * (stride + 1)];
    const srcOff = y * (stride + 1) + 1;
    const dstOff = y * stride;
    const prevOff = (y - 1) * stride;
    for (let x = 0; x < stride; x++) {
      const xv = raw[srcOff + x];
      const a = x >= bpp ? recon[dstOff + x - bpp] : 0;
      const b = y > 0 ? recon[prevOff + x] : 0;
      const c = (x >= bpp && y > 0) ? recon[prevOff + x - bpp] : 0;
      let v = xv;
      if (filter === 1) v = (xv + a) & 0xff;
      else if (filter === 2) v = (xv + b) & 0xff;
      else if (filter === 3) v = (xv + ((a + b) >> 1)) & 0xff;
      else if (filter === 4) v = (xv + paethPredictor(a, b, c)) & 0xff;
      recon[dstOff + x] = v;
    }
  }

  const rgba = new Uint8Array(width * height * 4);
  if (bpp === 4) {
    rgba.set(recon);
  } else if (bpp === 3) {
    for (let i = 0, j = 0; i < recon.length; i += 3, j += 4) {
      rgba[j] = recon[i];
      rgba[j + 1] = recon[i + 1];
      rgba[j + 2] = recon[i + 2];
      rgba[j + 3] = 255;
    }
  } else {
    for (let i = 0, j = 0; i < recon.length; i++, j += 4) {
      rgba[j] = recon[i];
      rgba[j + 1] = recon[i];
      rgba[j + 2] = recon[i];
      rgba[j + 3] = 255;
    }
  }
  return { width, height, rgba, pngBuffer: buf };
}

function fmtNum(v, d = 1) {
  return (typeof v === 'number' && Number.isFinite(v)) ? v.toFixed(d) : '  -  ';
}

function formatPacketRow(seq, pkt) {
  const st = pkt?.status || {};
  const d = pkt?.data || null;
  const cal = d?.calibration || {};
  const q = d?.quality || {};
  const line0 = Array.isArray(d?.lines) && d.lines.length ? d.lines[0] : null;
  const state = String(st.state || '?').toUpperCase().slice(0, 8).padEnd(8);
  const fids = cal.fiducials_found != null ? `${cal.fiducials_found}/4` : '-/4';
  const gl = cal.glare_warning ? 'YES' : ' no';
  const wcode = (cal.warning_code || (Array.isArray(st.codes) && st.codes[0]) || '-').slice(0, 24).padEnd(24);
  const w90 = fmtNum(cal.w90_max_rgb, 1).padStart(5);
  const p98 = fmtNum(cal.strip_p98_rgb, 1).padStart(5);
  const tw = fmtNum(cal.w90_twist_pct, 1).padStart(5);
  const k05 = fmtNum(cal.k05_spread_pct, 1).padStart(5);
  const rbg = fmtNum(cal.blank_reflectance, 3).padStart(5);
  const tilt = fmtNum(cal.perspective_tilt_deg, 1).padStart(5);
  const sOff = (typeof cal.strip_offset_u_mm === 'number')
    ? `${cal.strip_offset_u_mm >= 0 ? '+' : ''}${cal.strip_offset_u_mm.toFixed(2)},${cal.strip_offset_v_mm >= 0 ? '+' : ''}${cal.strip_offset_v_mm.toFixed(2)},${cal.strip_skew_deg >= 0 ? '+' : ''}${cal.strip_skew_deg.toFixed(1)}°`
    : '     -      ';
  const devId = (d?.device_id || cal.device_id || '----').padEnd(4);
  const tc = fmtNum(line0 ? (line0.auc_ratio_to_control ?? line0.ratio_to_control) : null, 2).padStart(5);
  const nbuf = `${q.rolling_buffer_count ?? '-'}/${q.rolling_target ?? '-'}`.padStart(5);
  const ms = fmtNum(pkt?.meta?.elapsed_ms, 1).padStart(5);
  return `F${String(seq).padStart(2, '0')} | ${state} | ${fids} | ${gl} | ${wcode} | ${w90} | ${p98} | ${tw} | ${k05} | ${rbg} | ${tilt} | ${sOff.padStart(16)} | ${devId} | ${tc} | ${nbuf} | ${ms}`;
}

export async function replayBundleFile(bundlePath, opts = {}) {
  const bundle = JSON.parse(fs.readFileSync(bundlePath, 'utf8'));
  const frames = Array.isArray(bundle.frames) ? bundle.frames : [];
  if (!frames.length) throw new Error('Bundle contains no frames');

  if (opts.dumpPngsDir) {
    fs.mkdirSync(opts.dumpPngsDir, { recursive: true });
  }

  const header = 'Seq | State    | Fid | Glr | Warning / Code           | W90mx | StP98 | Twst% | K05%  | R_bg  | Tilt° | Strip(dU,dV,dTh) | ID   | T/C   | Buf   |   ms ';
  const sep = '-'.repeat(header.length);

  if (!opts.quiet) {
    console.log(`\n=== FIA 9-Frame Debug Bundle: ${path.basename(bundlePath)} ===`);
    console.log(`Captured : ${bundle.captured_at || '?'} | App=${bundle.app_version || '?'} | WASM=${bundle.fia_build_id || '?'}`);
    console.log(`Zoom     : view=${bundle.view_zoom ?? '?'}x, camera=${bundle.camera_zoom ?? '?'}x | Frames=${frames.length} (${frames[0].width}x${frames[0].height})`);
    if (bundle.camera_settings) {
      const cs = bundle.camera_settings;
      console.log(`Camera   : ${cs.width}x${cs.height} fps=${cs.frameRate ?? '?'} exp=${cs.exposureMode ?? '?'} wb=${cs.whiteBalanceMode ?? '?'} iso=${cs.iso ?? '?'}`);
    }
    console.log('\n--- Recorded on Phone ---');
    console.log(header);
    console.log(sep);
    for (let i = 0; i < frames.length; i++) {
      console.log(formatPacketRow(i, frames[i].packet));
    }
  }

  // Replay through local WASM module
  const createFiaLfaModule = require(path.join(ROOT, 'wasm/dist/lfa_computer.js'));
  const mod = await createFiaLfaModule();
  const handle = mod._fia_lfa_create();

  const mergedCfg = Object.assign({}, bundle.lfa_config || {}, opts.configOverride || {});
  const cfgStr = JSON.stringify(mergedCfg);
  const cfgPtr = mod._fia_alloc(cfgStr.length + 1);
  mod.stringToUTF8(cfgStr, cfgPtr, cfgStr.length + 1);
  const okCfg = mod._fia_configure(handle, cfgPtr);
  mod._fia_free(cfgPtr);
  if (!okCfg) {
    const err = mod.UTF8ToString(mod._fia_last_error(handle));
    mod._fia_destroy(handle);
    throw new Error(`WASM configure failed: ${err}`);
  }

  const replayed = [];
  if (!opts.quiet) {
    console.log('\n--- Replayed on Local WASM ---');
    console.log(header);
    console.log(sep);
  }

  for (let i = 0; i < frames.length; i++) {
    const fr = frames[i];
    if (!fr.image_png_data_url) continue;
    const decoded = decodePngDataUrlToRgba(fr.image_png_data_url);
    if (opts.dumpPngsDir) {
      fs.writeFileSync(path.join(opts.dumpPngsDir, `frame_${String(i).padStart(2, '0')}.png`), decoded.pngBuffer);
    }
    const imgPtr = mod._fia_alloc(decoded.rgba.length);
    mod.HEAPU8.set(decoded.rgba, imgPtr);
    const fidx = fr.frame_index != null ? fr.frame_index : (i + 1);
    const ts = fr.timestamp_ms != null ? fr.timestamp_ms : ((i + 1) * 66.7);
    const jsonPtr = mod._fia_compute_rgba(handle, imgPtr, decoded.width, decoded.height, fidx, ts, 0, 256);
    const pkt = JSON.parse(mod.UTF8ToString(jsonPtr));
    mod._fia_free(imgPtr);
    replayed.push(pkt);
    if (!opts.quiet) {
      console.log(formatPacketRow(i, pkt));
    }
  }

  mod._fia_destroy(handle);
  return { bundle, replayed };
}

// CLI entry point
if (process.argv[1] && path.resolve(process.argv[1]) === fileURLToPath(import.meta.url)) {
  const args = process.argv.slice(2);
  if (!args.length || args.includes('--help') || args.includes('-h')) {
    console.log('Usage: node tests/wasm/replay_debug_bundle.mjs <bundle.json> [--config \'{"..."}\'] [--dump-pngs <dir>]');
    process.exit(0);
  }
  const bundlePath = args[0];
  let configOverride = null;
  let dumpPngsDir = null;
  for (let i = 1; i < args.length; i++) {
    if (args[i] === '--config' && args[i + 1]) {
      configOverride = JSON.parse(args[++i]);
    } else if (args[i] === '--dump-pngs' && args[i + 1]) {
      dumpPngsDir = args[++i];
    }
  }
  await replayBundleFile(bundlePath, { configOverride, dumpPngsDir });
}
