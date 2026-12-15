/**
 * Automated Node.js verification & latency benchmark for wasm/dist/lfa_computer.wasm
 * Run via: make test_wasm   (or: node tests/wasm/test_lfa_wasm.mjs)
 */
import assert from 'node:assert/strict';
import fs from 'node:fs';
import path from 'node:path';
import { createRequire } from 'node:module';
import { fileURLToPath } from 'node:url';

const __dirname = path.dirname(fileURLToPath(import.meta.url));
const repoRoot = path.resolve(__dirname, '../..');
const wasmJsPath = path.join(repoRoot, 'wasm/dist/lfa_computer.js');
const wasmBinPath = path.join(repoRoot, 'wasm/dist/lfa_computer.wasm');

const require = createRequire(import.meta.url);
const createFiaLfaModule = require(wasmJsPath);

// Render a synthetic tilted + shadowed RGBA LFA strip directly in JS for WASM end-to-end validation
function makeSyntheticLfaRGBA(w, h, angleDeg, scale, gradX, seed = 1) {
  const rgba = new Uint8Array(w * h * 4);
  const cx = (w - 1) * 0.5;
  const cy = (h - 1) * 0.5;
  const ppm = 30.0 * scale;
  const halfLen = 0.5 * 22.0 * ppm;
  const halfWid = 0.5 * 4.5 * ppm;
  const rad = (angleDeg * Math.PI) / 180.0;
  const ca = Math.cos(rad);
  const sa = Math.sin(rad);

  // Simple deterministic LCG for repeatable noise
  let s = seed >>> 0;
  const nextNoise = () => {
    s = (1664525 * s + 1013904223) >>> 0;
    return ((s / 4294967296) - 0.5) * 6.0;
  };

  const lines = [
    { off: 0.0, amp: 75.0 },
    { off: -5.5, amp: 20.0 },
    { off: -7.2, amp: 6.0 }
  ];
  const sigmaMm = 0.9 / 2.35482;

  for (let y = 0; y < h; y++) {
    const dy = y - cy;
    for (let x = 0; x < w; x++) {
      const dx = x - cx;
      const u = dx * ca + dy * sa;
      const v = -dx * sa + dy * ca;
      const mx = Math.max(0, Math.min(1, 0.5 + (halfLen - Math.abs(u)) / 1.5));
      const my = Math.max(0, Math.min(1, 0.5 + (halfWid - Math.abs(v)) / 1.5));
      const mask = mx * my;
      const nx = x / (w - 1) - 0.5;
      const light = gradX * nx;

      let r = (42 * (1 - mask) + 232 * mask) + light;
      let g = (46 * (1 - mask) + 228 * mask) + light;
      let b = (54 * (1 - mask) + 222 * mask) + light;

      if (mask > 0.01) {
        const xMmFromCtrl = (u / ppm) - 4.0;
        for (const ln of lines) {
          const d = (xMmFromCtrl - ln.off) / sigmaMm;
          const drop = ln.amp * Math.exp(-0.5 * d * d) * mask;
          r -= drop * 0.18;
          g -= drop * 1.00;
          b -= drop * 0.72;
        }
      }

      const n = nextNoise();
      const idx = (y * w + x) * 4;
      rgba[idx + 0] = Math.max(0, Math.min(255, Math.round(r + n)));
      rgba[idx + 1] = Math.max(0, Math.min(255, Math.round(g + n)));
      rgba[idx + 2] = Math.max(0, Math.min(255, Math.round(b + n)));
      rgba[idx + 3] = 255;
    }
  }
  return rgba;
}

async function main() {
  const wasmSizeKb = fs.statSync(wasmBinPath).size / 1024;
  console.log(`WASM binary size: ${wasmSizeKb.toFixed(1)} KB (${wasmBinPath})`);
  assert.ok(wasmSizeKb < 450, `Expected WASM binary < 450 KB, got ${wasmSizeKb.toFixed(1)} KB`);

  const mod = await createFiaLfaModule();
  const handle = mod._fia_lfa_create();
  assert.ok(handle !== 0, 'fia_lfa_create returned null handle');

  // Hot-configure via JSON
  const cfgStr = JSON.stringify({
    registration_mode: 'auto_strip',
    channel: 'G',
    als_lambda_factor: 12.0,
    presmooth_w: 4.0,
    lock_required_frames: 4
  });
  const cfgLen = mod.lengthBytesUTF8(cfgStr) + 1;
  const cfgPtr = mod._fia_alloc(cfgLen);
  mod.stringToUTF8(cfgStr, cfgPtr, cfgLen);
  assert.equal(mod._fia_configure(handle, cfgPtr), 1, 'fia_configure failed');
  mod._fia_free(cfgPtr);

  const W = 960, H = 640;
  const rgbaPtr = mod._fia_alloc(W * H * 4);

  // Feed 6 consecutive slightly jittered, tilted (+14 deg), shadowed (+45X) frames
  let lastPacket = null;
  const times = [];
  for (let i = 0; i < 6; i++) {
    const rgba = makeSyntheticLfaRGBA(W, H, 14.0 + 0.1 * i, 1.0, 45.0, 100 + i);
    mod.HEAPU8.set(rgba, rgbaPtr);
    const t0 = performance.now();
    const jsonPtr = mod._fia_compute_rgba(handle, rgbaPtr, W, H, i + 1, i * 33.3, 0, 256);
    const dt = performance.now() - t0;
    times.push(dt);
    lastPacket = JSON.parse(mod.UTF8ToString(jsonPtr));
  }

  assert.equal(lastPacket.schema_version, '1.0');
  assert.equal(lastPacket.status.state, 'locked', `Expected locked after 6 steady frames, got ${lastPacket.status.state}`);
  assert.equal(lastPacket.status.ok, true);
  assert.equal(lastPacket.status.stable, true);
  assert.ok(Math.abs(lastPacket.data.pose.angle_deg - 14.5) < 1.0, `Angle error too large: ${lastPacket.data.pose.angle_deg}`);
  assert.ok(Math.abs(lastPacket.data.pose.px_per_mm - 30.0) < 1.0, `Scale error too large: ${lastPacket.data.pose.px_per_mm}`);
  assert.ok(lastPacket.data.control.signal > 60.0, `Unexpected C signal: ${lastPacket.data.control.signal}`);
  assert.ok(lastPacket.data.control.edges_valid === true, 'Expected valid Control peak shoulders');
  assert.ok(lastPacket.data.control.left_x_mm < lastPacket.data.control.peak_x_mm &&
            lastPacket.data.control.peak_x_mm < lastPacket.data.control.right_x_mm, 'Invalid Control peak edges');
  assert.ok(lastPacket.data.lines.length === 1 && lastPacket.data.lines[0].id === 'T_A');
  assert.ok(lastPacket.data.lines[0].edges_valid === true, 'Expected valid T_A peak shoulders');
  assert.ok(lastPacket.overlays && lastPacket.overlays.length >= 5);

  // Verify binary Float32Array vector side-channels (zero JSON overhead!)
  const vecCount = mod._fia_result_vector_count(handle);
  assert.equal(vecCount, 5, 'Expected 5 binary vector series (x_mm, raw, bg, sig_rel, smooth)');
  const v0Name = mod.UTF8ToString(mod._fia_result_vector_name(handle, 0));
  const v0Len = mod._fia_result_vector_length(handle, 0);
  const v0Ptr = mod._fia_result_vector_ptr(handle, 0);
  assert.equal(v0Name, 'x_mm');
  assert.ok(v0Len > 250 && v0Ptr !== 0);

  // Verify pose-registered burst average capture
  assert.equal(mod._fia_burst_frame_count(handle), 6);
  const burstPtr = mod._fia_compute_burst_average(handle, 6, 1, 128);
  const burstPacket = JSON.parse(mod.UTF8ToString(burstPtr));
  assert.equal(burstPacket.status.ok, true);
  assert.equal(burstPacket.data.quality.burst_frames, 6);
  assert.ok(burstPacket.vectors && burstPacket.vectors.sig_rel.length === 128);

  const avgMs = times.reduce((a, b) => a + b, 0) / times.length;
  console.log(`WASM LfaComputer (960x640 RGBA, tilted +14°, +45X shadow): avg=${avgMs.toFixed(2)} ms/frame`);
  console.log(`  Pose : angle=${lastPacket.data.pose.angle_deg.toFixed(2)}°, px/mm=${lastPacket.data.pose.px_per_mm.toFixed(2)}`);
  console.log(`  Read : C=${lastPacket.data.control.signal.toFixed(1)}, TA=${lastPacket.data.lines[0].signal.toFixed(1)} (ratio=${lastPacket.data.lines[0].ratio_to_control.toFixed(3)})`);
  console.log(`  Burst: 6-frame registered bg_MAD=${burstPacket.data.quality.bg_noise_mad.toFixed(3)}, vectors=128 pts`);
  assert.ok(avgMs < 25.0, `Expected WASM latency < 25 ms/frame, got ${avgMs.toFixed(2)} ms`);

  // Verify live Rolling Mode (rolling_frames=5, ESD confidence=0.95) + Warrick method
  const rollCfg = JSON.stringify({
    registration_mode: 'auto_strip',
    channel: 'G',
    local_bg_mode: 'warrick',
    rolling_frames: 5,
    rolling_outlier_confidence: 0.95,
    burst_agg_mode: 'profile_mean'
  });
  const rLen = mod.lengthBytesUTF8(rollCfg) + 1;
  const rPtr = mod._fia_alloc(rLen);
  mod.stringToUTF8(rollCfg, rPtr, rLen);
  assert.equal(mod._fia_configure(handle, rPtr), 1, 'rolling fia_configure failed');
  mod._fia_free(rPtr);
  mod._fia_reset(handle);

  const rollTimes = [];
  let rollPkt = null;
  for (let i = 0; i < 5; i++) {
    const rgba = makeSyntheticLfaRGBA(W, H, 14.0 + 0.08 * i, 1.0, 45.0, 200 + i);
    mod.HEAPU8.set(rgba, rgbaPtr);
    const t0 = performance.now();
    const jp = mod._fia_compute_rgba(handle, rgbaPtr, W, H, i + 1, (i + 1) * 33.3, 0, 128);
    rollTimes.push(performance.now() - t0);
    rollPkt = JSON.parse(mod.UTF8ToString(jp));
  }
  assert.equal(rollPkt.status.ok, true);
  assert.equal(rollPkt.data.quality.rolling_buffer_count, 5);
  assert.equal(rollPkt.data.quality.rolling_culled, 0, 'Clean 5-frame rolling burst should cull 0 frames');
  assert.ok(rollPkt.data.quality.key_frame_index >= 1 && rollPkt.data.quality.key_frame_index <= 5);
  assert.ok(rollPkt.data.lines[0].auc > 10.0 && rollPkt.data.lines[0].edges_valid === true);
  const avgRollMs = rollTimes.reduce((a, b) => a + b, 0) / rollTimes.length;
  console.log(`  Roll5: avg=${avgRollMs.toFixed(2)} ms/frame | Warrick TA=${rollPkt.data.lines[0].signal.toFixed(1)}, AUC=${rollPkt.data.lines[0].auc.toFixed(1)}, edges=[${rollPkt.data.lines[0].left_x_mm.toFixed(2)}, ${rollPkt.data.lines[0].right_x_mm.toFixed(2)}] mm, key=#${rollPkt.data.quality.key_frame_index}`);
  assert.ok(avgRollMs < 25.0, `Expected WASM rolling latency < 25 ms/frame, got ${avgRollMs.toFixed(2)} ms`);

  // Verify opt-in calibrated AUC_lin (linear_srgb) + hydration_state + glide_lower_envelope config & JSON schema
  const calCfg = JSON.stringify({
    registration_mode: 'auto_strip',
    channel: 'G',
    local_bg_mode: 'warrick',
    compute_auc: true,
    calibration_mode: 'linear_srgb',
    hydration_state: 'wet',
    scan_mode: 'glide_lower_envelope',
    rolling_frames: 4
  });
  const cLen = mod.lengthBytesUTF8(calCfg) + 1;
  const cPtr = mod._fia_alloc(cLen);
  mod.stringToUTF8(calCfg, cPtr, cLen);
  assert.equal(mod._fia_configure(handle, cPtr), 1, 'calibration fia_configure failed');
  mod._fia_free(cPtr);
  mod._fia_reset(handle);

  let calPkt = null;
  for (let i = 0; i < 4; i++) {
    const rgba = makeSyntheticLfaRGBA(W, H, 14.0, 1.0, 45.0, 300 + i);
    mod.HEAPU8.set(rgba, rgbaPtr);
    const jp = mod._fia_compute_rgba(handle, rgbaPtr, W, H, i + 1, (i + 1) * 33.3, 0, 128);
    calPkt = JSON.parse(mod.UTF8ToString(jp));
  }
  assert.equal(calPkt.status.ok, true);
  assert.ok(calPkt.data.calibration, 'Expected data.calibration block');
  assert.equal(calPkt.data.calibration.mode, 'linear_srgb');
  assert.equal(calPkt.data.calibration.applied, true);
  assert.equal(calPkt.data.calibration.hydration_state, 'wet');
  assert.equal(calPkt.data.calibration.scan_mode, 'glide_lower_envelope');
  assert.ok(calPkt.data.lines[0].auc > 5.0 && calPkt.data.lines[0].auc_ratio_to_control > 0.05);
  assert.ok(calPkt.data.lines[0].visual_score > 0.5 && calPkt.data.lines[0].visual_score <= 9.0, 'Expected valid decimal visual_score');
  assert.ok(calPkt.data.control.visual_score > calPkt.data.lines[0].visual_score, 'Expected Control visual_score > Test visual_score');
  console.log(`  Calib: mode=${calPkt.data.calibration.mode}, hydration=${calPkt.data.calibration.hydration_state}, scan=${calPkt.data.calibration.scan_mode}, AUC_ratio=${calPkt.data.lines[0].auc_ratio_to_control.toFixed(4)}, visual_score=${calPkt.data.lines[0].visual_score.toFixed(2)}`);

  mod._fia_free(rgbaPtr);
  mod._fia_destroy(handle);
  console.log('[PASS] All WASM LfaComputer tests passed!');
}

main().catch((err) => {
  console.error('[FAIL]', err);
  process.exit(1);
});
