#!/usr/bin/env node
/**
 * Generates a TRUE 1:1 millimeter-exact US Letter (Landscape 279.4 x 215.9 mm)
 * Printable Physical Bench-Test Phantom Sheet for Live Smartphone Validation:
 *
 *   research/lfa_colorimetry/printable/lfa_test_phantom_sheet_1to1.svg
 *
 * Realistic 3D Molded Cassette Window Geometry:
 *   - Outer bezel lip (flush with sticker, z = 0 mm): 11.5 x 15.5 mm, corner fillet R = 2.75 mm
 *   - Curved/rounded bezel wall tapering down 3.0 mm to the LFA strip surface (z = -3.0 mm)
 *   - Inner visible opening (at z = -3.0 mm): 8.5 x 12.0 mm, corner fillet R = 1.25 mm
 *   - Exact 5.0 mm wide nitrocellulose LFA strip centered inside window:
 *       * Test line (T) at Y = -1.50 mm (4.50 mm clear of top inner lip -6.00 mm)
 *       * Control line (C) at Y = +3.50 mm (2.50 mm clear of bottom inner lip +6.00 mm)
 *   - True 3D directional cast shadows from the 3.0 mm deep rounded bezel wall sweeping
 *     DIRECTLY across the recessed plastic floor AND the 5.0 mm LFA strip itself across
 *     varied light angles (20 deg overhead through 55 deg steep oblique side/bottom light)!
 *   - Small-print ground-truth expected Calibrated AUC_lin(T)/AUC_lin(C) ("r=...") & Visual
 *     Score ("VS=...") printed right on each sticker corner AND beneath each phantom!
 */

import fs from "fs";
import path from "path";
import { fileURLToPath } from "url";

const __dirname = path.dirname(fileURLToPath(import.meta.url));
const OUT_DIR = path.resolve(__dirname, "..", "printable");
const DATA_DIR = path.resolve(__dirname, "..", "data");
fs.mkdirSync(OUT_DIR, { recursive: true });

const scorecardJson = JSON.parse(
  fs.readFileSync(path.join(DATA_DIR, "visual_scorecard_flow_flip.json"), "utf8")
);
const SCORECARD_LEVELS = scorecardJson.levels.filter((lv) => lv.score >= 1 && lv.score <= 9);

function linToHex(rLin, gLin, bLin) {
  const enc = (x) => {
    const c = Math.max(0, Math.min(1, x));
    const s = c <= 0.0031308 ? 12.92 * c : 1.055 * Math.pow(c, 1 / 2.4) - 0.055;
    return Math.round(s * 255).toString(16).padStart(2, "0");
  };
  return `#${enc(rLin)}${enc(gLin)}${enc(bLin)}`;
}

function mapDgLinToVisualScore(dgNorm) {
  const lv = scorecardJson.levels;
  if (dgNorm <= lv[0].dg_lin) return 0.0;
  if (dgNorm >= lv[lv.length - 1].dg_lin) return 9.0;
  for (let i = 0; i + 1 < lv.length; i++) {
    if (dgNorm >= lv[i].dg_lin && dgNorm <= lv[i + 1].dg_lin) {
      const t = (dgNorm - lv[i].dg_lin) / Math.max(1e-6, lv[i + 1].dg_lin - lv[i].dg_lin);
      return lv[i].score + t * (lv[i + 1].score - lv[i].score);
    }
  }
  return 0.0;
}

const SW = {
  W90:   { hex: "#f5f5f5", lbl: "W90" },
  G72:   { hex: linToHex(0.72, 0.72, 0.72), lbl: "G72" },
  G52:   { hex: linToHex(0.52, 0.52, 0.52), lbl: "G52" },
  G34:   { hex: linToHex(0.34, 0.34, 0.34), lbl: "G34" },
  G18:   { hex: linToHex(0.18, 0.18, 0.18), lbl: "G18" },
  K05:   { hex: "#141414", lbl: "K05" },
  RED_L: { hex: "#e57368", lbl: "R-L" },
  RED_M: { hex: "#cf2e26", lbl: "R-M" },
  RED_D: { hex: "#8e1515", lbl: "R-D" },
  SURR:  { hex: linToHex(0.50, 0.50, 0.50), lbl: "Surround 50%" },
};

const CODE128_PATTERNS = [
  "212222","222122","222221","121223","121322","131222","122213","122312","132212","221213",
  "221312","231212","112232","122132","122231","113222","123122","123221","223211","221132",
  "221231","213212","223112","312131","311222","321122","321221","312212","322112","322211",
  "212123","212321","232121","111323","131123","131321","112313","132113","132311","211313",
  "231113","231311","112133","112331","132131","113123","113321","133121","313121","211331",
  "231131","213113","213311","213131","311123","311321","331121","312113","312311","332111",
  "314111","221411","431111","111224","111422","121124","121421","141122","141221","112214",
  "112412","122114","122411","142112","142211","241211","221114","413111","241112","134111",
  "111242","121142","121241","114212","124112","124211","411212","421112","421211","212141",
  "214121","412121","111143","111341","131141","114113","114311","411113","411311","113141",
  "114131","311141","411131","211412","211214","211232","2331112"
];

function code128COnGray(cx, cy, heightMm, modMm, fourDigitStr) {
  const p1 = parseInt(fourDigitStr.slice(0, 2), 10);
  const p2 = parseInt(fourDigitStr.slice(2, 4), 10);
  const startC = 105;
  const check = (startC + 1 * p1 + 2 * p2) % 103;
  const seq = [startC, p1, p2, check, 106];
  let totalMods = 0;
  for (const v of seq) for (const ch of CODE128_PATTERNS[v]) totalMods += parseInt(ch, 10);
  let curX = cx - (totalMods * modMm) / 2.0;
  const y0 = cy - heightMm / 2.0;
  let rects = "";
  for (const v of seq) {
    const pat = CODE128_PATTERNS[v];
    for (let i = 0; i < pat.length; i++) {
      const w = parseInt(pat[i], 10) * modMm;
      if (i % 2 === 0) {
        rects += `<rect x="${curX.toFixed(3)}" y="${y0.toFixed(3)}" width="${w.toFixed(3)}" height="${heightMm.toFixed(3)}" fill="#111111"/>`;
      }
      curX += w;
    }
  }
  return rects;
}

function fiducialQuadPortrait(cx, cy, squareMm, grayHex, brHex) {
  const s = squareMm / 2.0;
  const dx = 0.5 * s * Math.tan((5.0 * Math.PI) / 180.0);
  return `
      <g transform="translate(${cx.toFixed(3)}, ${cy.toFixed(3)}) rotate(90)">
        <rect x="${(-s).toFixed(3)}" y="${(-s).toFixed(3)}" width="${squareMm.toFixed(3)}" height="${s.toFixed(3)}" fill="${SW.W90.hex}"/>
        <polygon points="${(-s).toFixed(3)},${(-s).toFixed(3)} ${dx.toFixed(4)},${(-s).toFixed(3)} ${(-dx).toFixed(4)},0 ${(-s).toFixed(3)},0" fill="${SW.K05.hex}"/>
        <rect x="${(-s).toFixed(3)}" y="0" width="${s.toFixed(3)}" height="${s.toFixed(3)}" fill="${grayHex}"/>
        <rect x="0" y="0" width="${s.toFixed(3)}" height="${s.toFixed(3)}" fill="${brHex}"/>
        <rect x="${(-s).toFixed(3)}" y="${(-s).toFixed(3)}" width="${squareMm.toFixed(3)}" height="${squareMm.toFixed(3)}" fill="none" stroke="#111111" stroke-width="0.22"/>
      </g>`;
}

// 12 Diverse Printable Bench-Test Phantoms (#0101..#0112) with realistic 3D recessed window
// shadow angles (`elDeg` = angle off vertical, `azDeg` = direction light comes FROM: 0=right, 90=bottom, 180=left, 270=top)
// Note: At el=50..55 deg with h=3.0 mm rounded bezel, real cast shadows cross DIRECTLY onto the 5.0 mm LFA strip!
const PHANTOMS = [
  { id: "0101", label: "Negative (Overhead)",   dGC: 0.52, dGT: 0.000, dx:  0.0, dy:  0.0, rot:  0.0, az: 225, el: 22, shOp: 0.34 },
  { id: "0102", label: "LoD (42° Side Shadow)", dGC: 0.52, dGT: 0.052, dx:  0.0, dy:  0.0, rot:  0.0, az: 195, el: 42, shOp: 0.42 },
  { id: "0103", label: "Weak (50° Side Onto T)",dGC: 0.52, dGT: 0.130, dx:  0.0, dy:  0.0, rot:  0.0, az: 350, el: 50, shOp: 0.45 },
  { id: "0104", label: "Low-Mod (46° Top-Left)",dGC: 0.52, dGT: 0.234, dx:  0.0, dy:  0.0, rot:  0.0, az: 230, el: 46, shOp: 0.42 },
  { id: "0105", label: "Mod (54° Steep Side)",  dGC: 0.52, dGT: 0.338, dx:  0.0, dy:  0.0, rot:  0.0, az: 185, el: 54, shOp: 0.48 },
  { id: "0106", label: "Strong (48° Bot-Right)",dGC: 0.52, dGT: 0.468, dx:  0.0, dy:  0.0, rot:  0.0, az:  40, el: 48, shOp: 0.44 },
  { id: "0107", label: "V.Strong (35° Top)",    dGC: 0.52, dGT: 0.624, dx:  0.0, dy:  0.0, rot:  0.0, az: 275, el: 35, shOp: 0.40 },
  { id: "0108", label: "1.00 Match (52° Side)", dGC: 0.48, dGT: 0.480, dx:  0.0, dy:  0.0, rot:  0.0, az: 170, el: 52, shOp: 0.46 },
  { id: "0109", label: "Shift (+0.9,-0.7) 48°", dGC: 0.52, dGT: 0.234, dx: +0.9, dy: -0.7, rot:  0.0, az:  25, el: 48, shOp: 0.44 },
  { id: "0110", label: "Shift (-1.0,+0.8) 52°", dGC: 0.52, dGT: 0.338, dx: -1.0, dy: +0.8, rot:  0.0, az: 160, el: 52, shOp: 0.45 },
  { id: "0111", label: "Skew (+2.5°) 45°",      dGC: 0.52, dGT: 0.234, dx: +0.4, dy: +0.3, rot: +2.5, az: 210, el: 45, shOp: 0.42 },
  { id: "0112", label: "Neg + Skew (-2.5°) 50°",dGC: 0.52, dGT: 0.000, dx: -0.5, dy: -0.4, rot: -2.5, az:  80, el: 50, shOp: 0.46 },
];

// Build smooth SVG <linearGradient> along the 12.0 mm visible strip aperture encoding exact Gaussian
// NanoAct Red lines (T at -1.50 mm, C at +3.50 mm, FWHM = 0.90 mm) in clean lit reflectance.
function buildStripGradientDef(gradId, dGC, dGT) {
  const innerL = 12.0; // Visible opening inside the rounded bezel: Y in [-6.00, +6.00] mm
  const sigma = 0.90 / 2.35482;
  const rBg = 0.86;
  const stops = [];
  const N = 120;
  for (let i = 0; i <= N; i++) {
    const frac = i / N;
    const y = -innerL / 2.0 + frac * innerL; // -6.00 .. +6.00 mm
    const gC = Math.exp(-0.5 * Math.pow((y - 3.5) / sigma, 2));
    const gT = Math.exp(-0.5 * Math.pow((y + 1.5) / sigma, 2));
    const dropG = dGC * gC + dGT * gT;
    const r = Math.max(0.04, rBg - 0.18 * dropG);
    const g = Math.max(0.04, rBg - 1.00 * dropG);
    const b = Math.max(0.04, rBg - 0.72 * dropG);
    stops.push(`<stop offset="${(100 * frac).toFixed(2)}%" stop-color="${linToHex(r, g, b)}"/>`);
  }
  return `<linearGradient id="${gradId}" x1="0%" y1="0%" x2="0%" y2="100%">${stops.join("")}</linearGradient>`;
}

// Pure-vector rounded-rectangle SVG subpath (Illustrator-native, zero <clipPath> needed!)
function roundedRectSubpath(x, y, w, h, r) {
  const rr = Math.max(0, Math.min(r, 0.5 * w, 0.5 * h));
  const x0 = x, y0 = y, x1 = x + w, y1 = y + h;
  return (
    `M ${(x0 + rr).toFixed(3)} ${y0.toFixed(3)} ` +
    `L ${(x1 - rr).toFixed(3)} ${y0.toFixed(3)} ` +
    `A ${rr.toFixed(3)} ${rr.toFixed(3)} 0 0 1 ${x1.toFixed(3)} ${(y0 + rr).toFixed(3)} ` +
    `L ${x1.toFixed(3)} ${(y1 - rr).toFixed(3)} ` +
    `A ${rr.toFixed(3)} ${rr.toFixed(3)} 0 0 1 ${(x1 - rr).toFixed(3)} ${y1.toFixed(3)} ` +
    `L ${(x0 + rr).toFixed(3)} ${y1.toFixed(3)} ` +
    `A ${rr.toFixed(3)} ${rr.toFixed(3)} 0 0 1 ${x0.toFixed(3)} ${(y1 - rr).toFixed(3)} ` +
    `L ${x0.toFixed(3)} ${(y0 + rr).toFixed(3)} ` +
    `A ${rr.toFixed(3)} ${rr.toFixed(3)} 0 0 1 ${(x0 + rr).toFixed(3)} ${y0.toFixed(3)} Z`
  );
}

// Build Illustrator-native feathered 3D cast-shadow compound paths (ZERO <mask>, ZERO <filter>, ZERO <clipPath>!)
// Each penumbra step draws an even-odd compound path (Inner Aperture A minus Lit Patch A ∩ B_k),
// staying 100% strictly inside the 8.5 x 12.0 mm (R=1.25) opening while sweeping across BOTH floor & 5.0 mm strip!
function buildVectorCastShadows(litShiftX, litShiftY, totalOpacity) {
  const ax0 = -4.25, ay0 = -6.00, ax1 = 4.25, ay1 = 6.00, rA = 1.25;
  const outerLoop = roundedRectSubpath(ax0, ay0, ax1 - ax0, ay1 - ay0, rA);
  const steps = 6;
  const penumbraHalfMm = 0.52;
  // Compounding step alpha so 1 - (1 - a)^steps == totalOpacity
  const stepAlpha = 1.0 - Math.pow(Math.max(0.05, 1.0 - totalOpacity), 1.0 / steps);
  let out = "";
  for (let k = 0; k < steps; k++) {
    const u = (k / (steps - 1)) * 2.0 - 1.0; // -1 .. +1
    const exp = u * penumbraHalfMm;
    const bx0 = -4.65 + litShiftX - exp;
    const bx1 = +4.65 + litShiftX + exp;
    const by0 = -6.45 + litShiftY - exp;
    const by1 = +6.45 + litShiftY + exp;
    const cx0 = Math.max(ax0, bx0);
    const cy0 = Math.max(ay0, by0);
    const cx1 = Math.min(ax1, bx1);
    const cy1 = Math.min(ay1, by1);
    if (cx1 - cx0 > 0.2 && cy1 - cy0 > 0.2) {
      const holeR = Math.min(1.45, Math.max(rA, 1.35 + 0.15 * exp), 0.49 * Math.min(cx1 - cx0, cy1 - cy0));
      const holeLoop = roundedRectSubpath(cx0, cy0, cx1 - cx0, cy1 - cy0, holeR);
      out += `<path d="${outerLoop} ${holeLoop}" fill="#000000" fill-opacity="${stepAlpha.toFixed(3)}" fill-rule="evenodd"/>`;
    } else {
      out += `<path d="${outerLoop}" fill="#000000" fill-opacity="${stepAlpha.toFixed(3)}"/>`;
    }
  }
  return out;
}

function renderPhantom(cx, cy, ph) {
  const ratio = ph.dGT / ph.dGC;
  const vs = mapDgLinToVisualScore(ph.dGT / 0.90);
  const ratioStr = ratio.toFixed(2);
  const vsStr = vs.toFixed(1);

  const gradId = `strip-grad-${ph.id}`;
  const bevelGradId = `bevel-grad-${ph.id}`;

  // 3D shadow shift of the rounded bezel aperture projected 3.0 mm down onto the LFA plane!
  // Light comes FROM azimuth `az` (deg, 0=right, 90=down, 180=left, 270=up) at elevation `el` off vertical.
  // So the illuminated lit patch on the strip shifts AWAY from the light by (-dx, -dy)!
  const azRad = (ph.az * Math.PI) / 180.0;
  const elRad = (ph.el * Math.PI) / 180.0;
  const shLen = 2.65 * Math.tan(elRad); // Effective shadow throw of the 3.0 mm rounded bezel lip
  const litShiftX = -shLen * Math.cos(azRad);
  const litShiftY = -shLen * Math.sin(azRad);

  // Directional gradient vector for the curved 3D beveled plastic wall (dark on windward side, bright on leeward side!)
  const gx1 = 50 + 50 * Math.cos(azRad);
  const gy1 = 50 + 50 * Math.sin(azRad);
  const gx2 = 50 - 50 * Math.cos(azRad);
  const gy2 = 50 - 50 * Math.sin(azRad);

  const defs = `
    ${buildStripGradientDef(gradId, ph.dGC, ph.dGT)}
    <!-- Curved 3D plastic bezel chamfer shading (11.5x15.5 outer R=2.75 rounding down to 8.5x12.0 inner R=1.25) -->
    <linearGradient id="${bevelGradId}" x1="${gx1.toFixed(1)}%" y1="${gy1.toFixed(1)}%" x2="${gx2.toFixed(1)}%" y2="${gy2.toFixed(1)}%">
      <stop offset="0%"   stop-color="${linToHex(0.24, 0.24, 0.24)}"/>
      <stop offset="48%"  stop-color="${linToHex(0.44, 0.44, 0.44)}"/>
      <stop offset="100%" stop-color="${linToHex(0.62, 0.62, 0.62)}"/>
    </linearGradient>`;

  const fids =
    fiducialQuadPortrait(+11.5, -12.5, 6.0, SW.G72.hex, SW.RED_L.hex) +
    fiducialQuadPortrait(+11.5, +12.5, 6.0, SW.G52.hex, SW.RED_M.hex) +
    fiducialQuadPortrait(-11.5, -12.5, 6.0, SW.G34.hex, SW.RED_D.hex) +
    fiducialQuadPortrait(-11.5, +12.5, 6.0, SW.G18.hex, SW.G52.hex);

  const barcodeSvg = code128COnGray(0.0, -12.5, 6.0, 0.22, ph.id);
  const idTextSvg = `<text x="0" y="14.745" text-anchor="middle" font-family="Helvetica, Arial, sans-serif" font-size="6.25" font-weight="700" fill="#111111">${ph.id}</text>`;

  const scX = -14.5;
  let scBars = `<rect x="${scX}" y="-7.65" width="7.5" height="15.3" rx="0.6" fill="#ffffff" stroke="#334155" stroke-width="0.18"/>`;
  SCORECARD_LEVELS.forEach((lv, idx) => {
    const by = -6.48 + idx * 1.62;
    scBars += `<rect x="${(scX + 2.85).toFixed(2)}" y="${(by - 0.45).toFixed(2)}" width="4.15" height="0.90" fill="${lv.hex}" stroke="${lv.score <= 2 ? "#cbd5e1" : "none"}" stroke-width="${lv.score <= 2 ? "0.08" : "0"}"/>`;
    scBars += `<text x="${(scX + 1.45).toFixed(2)}" y="${(by + 0.50).toFixed(2)}" text-anchor="middle" font-family="Helvetica, Arial, sans-serif" font-size="1.42" font-weight="700" fill="#1e293b">${lv.score}</text>`;
  });

  const tcSvg = `
    <line x1="5.95" y1="-1.50" x2="7.75" y2="-1.50" stroke="#111111" stroke-width="0.48" stroke-linecap="round"/>
    <text x="10.60" y="0.439" text-anchor="middle" font-family="Helvetica, Arial, sans-serif" font-size="5.40" font-weight="700" fill="#111111">T</text>
    <line x1="5.95" y1="3.50" x2="7.75" y2="3.50" stroke="#111111" stroke-width="0.48" stroke-linecap="round"/>
    <text x="10.60" y="5.439" text-anchor="middle" font-family="Helvetica, Arial, sans-serif" font-size="5.40" font-weight="700" fill="#111111">C</text>
    <text x="10.90" y="7.65" text-anchor="middle" font-family="Courier, monospace" font-size="1.38" font-weight="700" fill="#1e293b">r=${ratioStr}</text>
    <text x="10.90" y="9.05" text-anchor="middle" font-family="Courier, monospace" font-size="1.32" fill="#334155">VS=${vsStr}</text>`;

  // 3D Rounded Bezel (11.5x15.5 R=2.75 -> 8.5x12.0 R=1.25) + 5.0 mm LFA strip + Illustrator-native pure-vector 3D Cast Shadows!
  // Zero <clipPath>, zero <mask>, zero <filter> so Adobe Illustrator imports cleanly with zero Tiny-roundtrip warnings!
  const castShadowsSvg = buildVectorCastShadows(litShiftX, litShiftY, ph.shOp);
  const windowSvg = `
    <g transform="translate(${ph.dx.toFixed(2)}, ${ph.dy.toFixed(2)}) rotate(${ph.rot.toFixed(2)})">
      <!-- 1. Rounded curved bezel chamfer wall (outer 11.5x15.5 R=2.75) -->
      <rect x="-5.75" y="-7.75" width="11.50" height="15.50" rx="2.75" ry="2.75" fill="url(#${bevelGradId})"/>
      <rect x="-5.00" y="-6.88" width="10.00" height="13.76" rx="2.00" ry="2.00" fill="none" stroke="#1e293b" stroke-width="0.14" stroke-opacity="0.22"/>
      <!-- 2. Recessed 8.5 x 12.0 mm (R=1.25) inner aperture at z = -3.0 mm containing the 5.0 mm LFA strip -->
      <rect x="-4.25" y="-6.00" width="8.50" height="12.00" rx="1.25" ry="1.25" fill="${linToHex(0.44, 0.44, 0.44)}"/>
      <!-- Exact 5.0 mm wide nitrocellulose LFA strip (centered X in [-2.50, +2.50], strictly clear of R=1.25 corners!) -->
      <rect x="-2.50" y="-6.00" width="5.00" height="12.00" fill="url(#${gradId})"/>
      <line x1="-2.50" y1="-6.00" x2="-2.50" y2="6.00" stroke="#334155" stroke-width="0.12" stroke-opacity="0.45"/>
      <line x1="2.50" y1="-6.00" x2="2.50" y2="6.00" stroke="#334155" stroke-width="0.12" stroke-opacity="0.45"/>
      <!-- 3. Pure-vector 6-layer feathered 3D cast shadows sweeping across BOTH plastic floor & 5.0 mm LFA strip! -->
      ${castShadowsSvg}
      <!-- Subtle cavity ambient-occlusion rim right inside the 8.5x12.0 inner lip -->
      <rect x="-4.25" y="-6.00" width="8.50" height="12.00" rx="1.25" ry="1.25" fill="none" stroke="#000000" stroke-width="0.48" stroke-opacity="0.22"/>
      <!-- Soft outer transition rim where sticker meets rounded bezel -->
      <rect x="-5.75" y="-7.75" width="11.50" height="15.50" rx="2.75" ry="2.75" fill="none" stroke="#334155" stroke-width="0.18" stroke-opacity="0.55"/>
    </g>`;

  const caption = `#${ph.id} • ${ph.label} • r=${ratio.toFixed(2)} • VS=${vsStr}`;

  return {
    defs,
    body: `
    <g id="phantom-${ph.id}" transform="translate(${cx.toFixed(2)}, ${cy.toFixed(2)})">
      <rect x="-16.50" y="-17.50" width="33.00" height="35.00" rx="2.00" ry="2.00" fill="${SW.SURR.hex}" stroke="#94a3b8" stroke-width="0.18"/>
      ${windowSvg}
      ${scBars}
      ${tcSvg}
      ${barcodeSvg}
      ${idTextSvg}
      ${fids}
      <text x="0" y="20.20" text-anchor="middle" font-family="Helvetica, Arial, sans-serif" font-size="1.90" font-weight="700" fill="#0f172a">${caption}</text>
    </g>`
  };
}

const PAGE_W = 279.4;
const PAGE_H = 215.9;
let allDefs = "";
let allBodies = "";

PHANTOMS.forEach((ph, idx) => {
  const col = idx % 4;
  const row = Math.floor(idx / 4);
  const cx = 34.0 + col * 58.0;
  const cy = 44.5 + row * 56.0;
  const rendered = renderPhantom(cx, cy, ph);
  allDefs += rendered.defs;
  allBodies += rendered.body;
});

const spectroList = [SW.W90, SW.G72, SW.G52, SW.G34, SW.G18, SW.K05, SW.RED_L, SW.RED_M, SW.RED_D];
let spectroSvg = `<text x="258.0" y="25.0" text-anchor="middle" font-family="Helvetica, Arial, sans-serif" font-size="2.2" font-weight="700" fill="#065f46">LOT REF</text>`;
spectroList.forEach((sw, i) => {
  const y = 27.5 + i * 17.8;
  spectroSvg += `
    <rect x="252.0" y="${y.toFixed(2)}" width="12.0" height="11.0" fill="${sw.hex}" stroke="#333333" stroke-width="0.22"/>
    <text x="258.0" y="${(y + 13.8).toFixed(2)}" text-anchor="middle" font-family="Helvetica, Arial, sans-serif" font-size="2.0" font-weight="700" fill="#1e293b">${sw.lbl}</text>`;
});

let rulerSvg = `
  <g transform="translate(17.5, 196.0)">
    <rect x="0" y="0" width="100.0" height="4.8" fill="#ffffff" stroke="#000000" stroke-width="0.25"/>
    <rect x="0" y="0" width="50.0" height="2.4" fill="#111111"/>`;
for (let mm = 0; mm <= 100; mm += 10) {
  rulerSvg += `<line x1="${mm}" y1="0" x2="${mm}" y2="4.8" stroke="#000000" stroke-width="0.22"/>`;
  rulerSvg += `<text x="${mm}" y="7.8" text-anchor="middle" font-family="Helvetica, Arial, sans-serif" font-size="2.2" fill="#111111">${mm}</text>`;
}
rulerSvg += `<text x="103.5" y="3.5" font-family="Helvetica, Arial, sans-serif" font-size="2.3" font-weight="700" fill="#b91c1c">100.0 mm SCALE CHECK</text></g>`;

const svg = `<?xml version="1.0" encoding="UTF-8"?>
<svg xmlns="http://www.w3.org/2000/svg" width="${PAGE_W}mm" height="${PAGE_H}mm" viewBox="0 0 ${PAGE_W} ${PAGE_H}">
  <defs>${allDefs}</defs>
  <rect width="${PAGE_W}" height="${PAGE_H}" fill="#ffffff"/>

  <text x="17.5" y="14.2" font-family="Helvetica, Arial, sans-serif" font-size="4.4" font-weight="700" fill="#0f172a">
    LFA Smart Fiducial + Code 128C — Printable Live-Phone Test Phantom Sheet (1:1 mm)
  </text>
  <text x="17.5" y="19.5" font-family="Helvetica, Arial, sans-serif" font-size="2.40" fill="#334155">
    Outer bevel 11.5×15.5 (R=2.75) rounding 3 mm down to 8.5×12.0 (R=1.25) inner opening • 5.0 mm strip • True 3D cast shadows ONTO strip!
  </text>
  <line x1="17.5" y1="22.0" x2="264.0" y2="22.0" stroke="#cbd5e1" stroke-width="0.35"/>

  ${allBodies}
  ${spectroSvg}
  ${rulerSvg}

  <text x="148.0" y="199.5" font-family="Helvetica, Arial, sans-serif" font-size="2.15" font-weight="700" fill="#1e293b">
    fia config: strip_length_mm=11.4, strip_width_mm=5.0, control_guess_norm_x=0.81, rect_l=25, rect_w=23, sq=6
  </text>
  <text x="148.0" y="203.2" font-family="Helvetica, Arial, sans-serif" font-size="1.95" fill="#475569">
    Corner micro-print shows exact target Calibrated AUC_lin(T/C) ("r=...") &amp; Flow Flip Visual Score ("VS=...") for instant live phone checking.
  </text>
</svg>
`;

const outPath = path.join(OUT_DIR, "lfa_test_phantom_sheet_1to1.svg");
fs.writeFileSync(outPath, svg.trim() + "\n", "utf8");
console.log("Wrote realistic 3D rounded-bezel phantom test sheet:", outPath);
