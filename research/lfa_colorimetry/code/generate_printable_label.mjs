#!/usr/bin/env node
/**
 * Generates TRUE 1:1 millimeter-exact Adobe Illustrator-ready printable SVGs
 * for the finalized Portrait Cassette 2-Ink "Smart Fiducial" Calibration Sticker:
 *
 *   1. research/lfa_colorimetry/printable/lfa_smart_fiducial_sheet_1to1.svg
 *      Landscape US Letter (11.0" x 8.5" = 279.4 x 215.9 mm, viewBox = page boundary)
 *      Designed for a 300 mm (W) x 200 mm (H) cutting window with >= 0.3" (7.62 mm) margins:
 *        - 24x individual Portrait Cassette Stickers (6 cols x 4 rows, IDs 0001..0024)
 *        - Each sticker has its own 37.0 x 39.0 mm 50% matte gray tile (= 33.0 x 35.0 mm finished
 *          cut + 2.0 mm bleed on all 4 sides, seamless gray across window, ZERO dashed lines)
 *          separated by clean 2.0 mm white gaps (exact pitch = 39.0 x 41.0 mm) — visually distinct
 *          with zero wasted ink between stickers!
 *        - Clean Top & Left Datum Trim Lines at (X=10.00, Y=10.00 mm), placing Sticker [0,0]'s
 *          finished top-left cut corner at exact (+5.00, +5.00 mm) from the trimmed datum corner.
 *        - Compact vertical 12.0 x 12.0 mm Spectrophotometer Lot-Characterization column (9 inks)
 *        - Compact 100.0 mm Caliper Scale Verification Bar + single geometry spec footer
 *        - Hidden `<g id="cutter-die-paths-hide-to-print">` layer with exact 33x35 outer & 11.5x15.5
 *          (R=2.75 mm) window vector cut paths ready to unhide and send to the cutter in AI.
 *
 *   2. research/lfa_colorimetry/printable/lfa_smart_fiducial_cassette_33x35mm.svg
 *      Single-sticker 1:1 mm Adobe Illustrator master template (37.0 x 39.0 mm full-bleed).
 *
 * Exact Sticker Geometry (Portrait: Control BELOW Test, +L = +Y downward):
 *   - Finished cut size: 33.0 mm (W) x 35.0 mm (L) | Gray print tile: 37.0 x 39.0 mm (+2.0 mm bleed)
 *   - Window cutout: 11.5 mm (W) x 15.5 mm (L), corner fillet R = 2.75 mm (seamless gray fill)
 *   - Line positions (centered width-wise X=0; T-C sep = 5.0 mm; midpoint 1.0 mm below window center):
 *       * Test (T)    at Y = -1.50 mm  |  Control (C) at Y = +3.50 mm
 *   - Right edge: 2.4x larger T & C (5.40 mm bold) + 3x longer tick lines (1.80 mm)
 *   - Left edge:  Flow Flip 1-9 visual reference bars (0.90 mm bar height)
 *   - Top center: Scannable 1D Code 128C barcode (57 modules @ 0.22 mm = 12.54 x 6.00 mm,
 *                 black on 50% gray, 2.23 mm quiet zone each side, equal height & aligned with top fiducials)
 *   - Bot center: 4-digit human-readable ID (~4.5 mm cap height = 75% of 6.0 mm fiducial), centered with bottom fiducials
 *   - 4 Corner Smart Fiducials: 6.0 x 6.0 mm (3.0 mm sub-squares, tight black border)
 *       * fia config: rect_l_mm = 25.0, rect_w_mm = 23.0, square_mm = 6.0, offset_l/w = 0.0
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

// Nominal 2-ink print swatches (dead-matte OBA-free neutral grayscale + 3 crimson-red steps)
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

// Standard ISO/IEC 15417 Code 128 bar/space width patterns (values 0..106)
// Value 105 = Start Code C, Value 106 = Stop (13 modules: 2331112)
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

// Encode a 4-digit string (e.g. "0001") as an exact scannable ISO/IEC 15417 Code 128C barcode
// Total modules = 11 (Start C) + 22 (2 digit pairs) + 11 (Mod-103 checksum) + 13 (Stop) = 57 modules!
function code128COnGray(cx, cy, heightMm, modMm, fourDigitStr) {
  const p1 = parseInt(fourDigitStr.slice(0, 2), 10);
  const p2 = parseInt(fourDigitStr.slice(2, 4), 10);
  const startC = 105;
  const check = (startC + 1 * p1 + 2 * p2) % 103;
  const seq = [startC, p1, p2, check, 106];

  let totalMods = 0;
  for (const v of seq) {
    for (const ch of CODE128_PATTERNS[v]) totalMods += parseInt(ch, 10);
  }
  const totalW = totalMods * modMm; // 57 * 0.22 = 12.54 mm
  let curX = cx - totalW / 2.0;
  const y0 = cy - heightMm / 2.0;

  let rects = "";
  for (const v of seq) {
    const pat = CODE128_PATTERNS[v];
    for (let i = 0; i < pat.length; i++) {
      const w = parseInt(pat[i], 10) * modMm;
      if (i % 2 === 0) {
        // Bar (black directly on 50% matte gray)
        rects += `<rect x="${curX.toFixed(3)}" y="${y0.toFixed(3)}" width="${w.toFixed(3)}" height="${heightMm.toFixed(3)}" fill="#111111"/>`;
      }
      curX += w;
    }
  }
  return rects;
}

// Finalized Sticker & Window Geometry (all units exact mm, origin = window center)
const GEOM = {
  cutW: 33.0,      // Finished sticker cut width  (X in [-16.5, +16.5])
  cutL: 35.0,      // Finished sticker cut length (Y in [-17.5, +17.5])
  bleedMm: 2.0,    // Individual sticker gray bleed on all 4 sides -> 37.0 x 39.0 mm gray tile
  gapMm: 2.0,      // Clean white gap between adjacent sticker gray tiles (no ink wasted!)
  outerR: 2.0,     // Finished outer sticker corner radius (for cutter die path)
  winW: 11.5,      // Window cutout width  (X in [-5.75, +5.75])
  winL: 15.5,      // Window cutout length (Y in [-7.75, +7.75])
  winR: 2.75,      // Window cutout corner fillet radius
  testY: -1.5,     // Test line Y (1.50 mm above window center; midpoint = +1.00 mm)
  ctrlY: +3.5,     // Control line Y (3.50 mm below window center; 5.00 mm below Test)
  rectL: 25.0,     // Center-to-center fiducial distance along strip length (+Y)
  rectW: 23.0,     // Center-to-center fiducial distance across strip width (X)
  squareMm: 6.0,   // Outer 2x2 fiducial square side (sub-squares = 3.0 x 3.0 mm)
  barModMm: 0.22,  // Code 128C X-dimension (57 modules = 12.54 mm, 2.23 mm quiet zone each side)
};

const TILE_W = GEOM.cutW + 2.0 * GEOM.bleedMm; // 37.0 mm printed gray tile width
const TILE_L = GEOM.cutL + 2.0 * GEOM.bleedMm; // 39.0 mm printed gray tile height
const PITCH_X = TILE_W + GEOM.gapMm;           // 39.0 mm horizontal center-to-center pitch
const PITCH_Y = TILE_L + GEOM.gapMm;           // 41.0 mm vertical center-to-center pitch

// Render one Smart Fiducial 2x2 Quad centered at (cx, cy), rotated +90 deg CW so canonical
// +L (toward Control) points DOWNWARD (+Y) in Portrait orientation.
function fiducialQuadPortrait(cx, cy, squareMm, grayHex, brHex, idAttr) {
  const s = squareMm / 2.0;
  const dx = 0.5 * s * Math.tan((5.0 * Math.PI) / 180.0);
  return `
      <g id="${idAttr}" transform="translate(${cx.toFixed(3)}, ${cy.toFixed(3)}) rotate(90)">
        <rect x="${(-s).toFixed(3)}" y="${(-s).toFixed(3)}" width="${squareMm.toFixed(3)}" height="${s.toFixed(3)}" fill="${SW.W90.hex}"/>
        <polygon points="${(-s).toFixed(3)},${(-s).toFixed(3)} ${dx.toFixed(4)},${(-s).toFixed(3)} ${(-dx).toFixed(4)},0 ${(-s).toFixed(3)},0" fill="${SW.K05.hex}"/>
        <rect x="${(-s).toFixed(3)}" y="0" width="${s.toFixed(3)}" height="${s.toFixed(3)}" fill="${grayHex}"/>
        <rect x="0" y="0" width="${s.toFixed(3)}" height="${s.toFixed(3)}" fill="${brHex}"/>
        <rect x="${(-s).toFixed(3)}" y="${(-s).toFixed(3)}" width="${squareMm.toFixed(3)}" height="${squareMm.toFixed(3)}" fill="none" stroke="#111111" stroke-width="0.22"/>
      </g>`;
}

// Render one complete individual sticker tile (37.0 x 39.0 mm gray bleed block + artwork, ZERO dashed lines)
function renderStickerTile(cx, cy, idNum) {
  const idStr = String(idNum).padStart(4, "0");
  const hwTile = TILE_W / 2.0;     // 18.50 mm
  const hlTile = TILE_L / 2.0;     // 19.50 mm
  const hwWin = GEOM.winW / 2.0;   // 5.75 mm
  const hlFid = GEOM.rectL / 2.0;  // 12.50 mm
  const hwFid = GEOM.rectW / 2.0;  // 11.50 mm

  // Individual 37.0 x 39.0 mm 50% matte gray tile (seamless across window, no outer/window dashed lines)
  const bgRect = `<rect x="${(-hwTile).toFixed(2)}" y="${(-hlTile).toFixed(2)}" width="${TILE_W.toFixed(2)}" height="${TILE_L.toFixed(2)}" fill="${SW.SURR.hex}"/>`;

  // 4 Smart Corner Fiducials (6.0 x 6.0 mm, +90 deg CW Portrait mapping)
  const fids =
    fiducialQuadPortrait(+hwFid, -hlFid, GEOM.squareMm, SW.G72.hex, SW.RED_L.hex, `fid-tl-${idStr}`) +
    fiducialQuadPortrait(+hwFid, +hlFid, GEOM.squareMm, SW.G52.hex, SW.RED_M.hex, `fid-tr-${idStr}`) +
    fiducialQuadPortrait(-hwFid, -hlFid, GEOM.squareMm, SW.G34.hex, SW.RED_D.hex, `fid-bl-${idStr}`) +
    fiducialQuadPortrait(-hwFid, +hlFid, GEOM.squareMm, SW.G18.hex, SW.G52.hex,   `fid-br-${idStr}`);

  // Top-center 1D Code 128C barcode (12.54 x 6.00 mm, black on 50% gray, centered vertically with top fiducials)
  const barcodeSvg = code128COnGray(0.0, -hlFid, GEOM.squareMm, GEOM.barModMm, idStr);

  // Bottom-center 4-digit human-readable ID (~4.50 mm cap height = 75% of 6.0 mm fiducial square)
  const idTextSvg = `<text x="0" y="${(hlFid + 2.245).toFixed(3)}" text-anchor="middle" font-family="Helvetica, Arial, sans-serif" font-size="6.25" font-weight="700" fill="#111111">${idStr}</text>`;

  // Left-side Flow Flip 1..9 Visual Scorecard (X in [-14.5, -7.0] mm, flush with left fiducial edge -14.5 mm)
  const scX = -14.5;
  const scW = 7.5;
  const scY = -7.65;
  const scH = 15.3;
  const stepY = 1.62;
  const startY = -6.48;
  let scBars = `<rect x="${scX.toFixed(2)}" y="${scY.toFixed(2)}" width="${scW.toFixed(2)}" height="${scH.toFixed(2)}" rx="0.6" fill="#ffffff" stroke="#334155" stroke-width="0.18"/>`;
  SCORECARD_LEVELS.forEach((lv, idx) => {
    const by = startY + idx * stepY;
    scBars += `<rect x="${(scX + 2.85).toFixed(2)}" y="${(by - 0.45).toFixed(2)}" width="4.15" height="0.90" fill="${lv.hex}" stroke="${lv.score <= 2 ? "#cbd5e1" : "none"}" stroke-width="${lv.score <= 2 ? "0.08" : "0"}"/>`;
    scBars += `<text x="${(scX + 1.45).toFixed(2)}" y="${(by + 0.50).toFixed(2)}" text-anchor="middle" font-family="Helvetica, Arial, sans-serif" font-size="1.42" font-weight="700" fill="#1e293b">${lv.score}</text>`;
  });

  // Right-side T & C markers: 2.4x larger (5.40 mm bold) + 3x longer tick lines (1.80 mm)
  const tickX1 = hwWin + 0.20;      // +5.95 mm
  const tickX2 = tickX1 + 1.80;     // +7.75 mm
  const tcX = 10.60;
  const tcFont = 5.40;
  const tcBaseOff = 0.359 * tcFont; // 1.939 mm
  const tcSvg = `
      <line x1="${tickX1.toFixed(2)}" y1="${GEOM.testY.toFixed(2)}" x2="${tickX2.toFixed(2)}" y2="${GEOM.testY.toFixed(2)}" stroke="#111111" stroke-width="0.48" stroke-linecap="round"/>
      <text x="${tcX.toFixed(2)}" y="${(GEOM.testY + tcBaseOff).toFixed(3)}" text-anchor="middle" font-family="Helvetica, Arial, sans-serif" font-size="${tcFont.toFixed(2)}" font-weight="700" fill="#111111">T</text>
      <line x1="${tickX1.toFixed(2)}" y1="${GEOM.ctrlY.toFixed(2)}" x2="${tickX2.toFixed(2)}" y2="${GEOM.ctrlY.toFixed(2)}" stroke="#111111" stroke-width="0.48" stroke-linecap="round"/>
      <text x="${tcX.toFixed(2)}" y="${(GEOM.ctrlY + tcBaseOff).toFixed(3)}" text-anchor="middle" font-family="Helvetica, Arial, sans-serif" font-size="${tcFont.toFixed(2)}" font-weight="700" fill="#111111">C</text>`;

  return `
    <g id="sticker-${idStr}" transform="translate(${cx.toFixed(2)}, ${cy.toFixed(2)})">
      <g id="gray-tile-${idStr}">${bgRect}</g>
      <g id="scorecard-${idStr}">${scBars}</g>
      <g id="tc-${idStr}">${tcSvg}</g>
      <g id="barcode-code128c-${idStr}">${barcodeSvg}</g>
      <g id="id-text-${idStr}">${idTextSvg}</g>
      <g id="fiducials-${idStr}">${fids}</g>
    </g>`;
}

// Render optional non-printing cutter die-cut vector paths (outer 33x35 cut + R=2.75 mm window cutout)
function renderStickerCutPaths(cx, cy, idNum, includeLineGuides = false) {
  const idStr = String(idNum).padStart(4, "0");
  const hwCut = GEOM.cutW / 2.0;
  const hlCut = GEOM.cutL / 2.0;
  const hwWin = GEOM.winW / 2.0;
  const hlWin = GEOM.winL / 2.0;
  const extra = includeLineGuides ? `
      <rect x="-2.25" y="${(-hlWin).toFixed(2)}" width="4.50" height="${GEOM.winL.toFixed(2)}" fill="none" stroke="#64748b" stroke-width="0.12" stroke-dasharray="0.8,0.6"/>
      <line x1="-2.25" y1="${GEOM.testY.toFixed(2)}" x2="2.25" y2="${GEOM.testY.toFixed(2)}" stroke="#e11d48" stroke-width="0.90" opacity="0.45"/>
      <line x1="-2.25" y1="${GEOM.ctrlY.toFixed(2)}" x2="2.25" y2="${GEOM.ctrlY.toFixed(2)}" stroke="#be123c" stroke-width="0.90" opacity="0.75"/>
      <circle cx="0" cy="0" r="0.30" fill="none" stroke="#0284c7" stroke-width="0.15"/>
      <circle cx="0" cy="1.0" r="0.30" fill="none" stroke="#059669" stroke-width="0.15"/>` : "";
  return `
    <g id="cut-${idStr}" transform="translate(${cx.toFixed(2)}, ${cy.toFixed(2)})">
      <rect x="${(-hwCut).toFixed(2)}" y="${(-hlCut).toFixed(2)}" width="${GEOM.cutW.toFixed(2)}" height="${GEOM.cutL.toFixed(2)}" rx="${GEOM.outerR.toFixed(2)}" ry="${GEOM.outerR.toFixed(2)}" fill="none" stroke="#ff00ff" stroke-width="0.15"/>
      <rect x="${(-hwWin).toFixed(2)}" y="${(-hlWin).toFixed(2)}" width="${GEOM.winW.toFixed(2)}" height="${GEOM.winL.toFixed(2)}" rx="${GEOM.winR.toFixed(2)}" ry="${GEOM.winR.toFixed(2)}" fill="none" stroke="#00aaff" stroke-width="0.15"/>${extra}
    </g>`;
}

// ============================================================================
// 1. LANDSCAPE US LETTER (11.0" x 8.5" = 279.4 x 215.9 mm) PRODUCTION SHEET
//    - viewBox strictly matches page boundary (0 0 279.4 215.9)
//    - 6 cols x 4 rows = 24 individual full-bleed gray tiles (37x39 mm) separated by 2.0 mm white gaps
//    - All ink strictly inside >= 0.39" (10.0 mm) margins (comfortably clears 0.3" = 7.62 mm!)
//    - From (10, 10) datum, array spans 235 x 165 mm -> fits 300 x 200 mm cutter window in one pass!
// ============================================================================
const PAGE_W = 279.4;
const PAGE_H = 215.9;
const COLS = 6;
const ROWS = 4;

// Top-Left Datum Trim Lines at (X = 10.00 mm, Y = 10.00 mm)
// Col 0 bleed starts at X = 13.00 mm -> Sticker [0,0] finished cut corner = exactly (15.00, 15.00 mm) (+5.00, +5.00 from datum)
const DATUM_X = 10.0;
const DATUM_Y = 10.0;
const BLEED_X0 = DATUM_X + 3.0; // 13.00 mm
const BLEED_Y0 = DATUM_Y + 3.0; // 13.00 mm
const ARR_END_X = BLEED_X0 + COLS * TILE_W + (COLS - 1) * GEOM.gapMm; // 13 + 222 + 10 = 245.00 mm
const ARR_END_Y = BLEED_Y0 + ROWS * TILE_L + (ROWS - 1) * GEOM.gapMm; // 13 + 156 + 6  = 175.00 mm

let arrayArtSvg = "";
let arrayCutSvg = "";
let idNum = 1;
for (let r = 0; r < ROWS; r++) {
  for (let c = 0; c < COLS; c++) {
    const cx = BLEED_X0 + TILE_W / 2.0 + c * PITCH_X; // 31.50 + c * 39.00 mm
    const cy = BLEED_Y0 + TILE_L / 2.0 + r * PITCH_Y; // 32.50 + r * 41.00 mm
    arrayArtSvg += renderStickerTile(cx, cy, idNum);
    arrayCutSvg += renderStickerCutPaths(cx, cy, idNum, false);
    idNum++;
  }
}

// Compact vertical Spectrophotometer Lot-Characterization Column on right side (X = 252.0..264.0 mm)
const spectroList = [
  SW.W90, SW.G72, SW.G52, SW.G34, SW.G18, SW.K05, SW.RED_L, SW.RED_M, SW.RED_D
];
let spectroSvg = `<text x="258.0" y="13.5" text-anchor="middle" font-family="Helvetica, Arial, sans-serif" font-size="2.2" font-weight="700" fill="#065f46">LOT SPECTRO</text>`;
spectroList.forEach((sw, i) => {
  const x = 252.0;
  const y = 16.0 + i * 19.0;
  spectroSvg += `
    <rect x="${x.toFixed(2)}" y="${y.toFixed(2)}" width="12.0" height="12.0" fill="${sw.hex}" stroke="#333333" stroke-width="0.22"/>
    <text x="${(x + 6.0).toFixed(2)}" y="${(y + 15.0).toFixed(2)}" text-anchor="middle" font-family="Helvetica, Arial, sans-serif" font-size="2.2" font-weight="700" fill="#1e293b">${sw.lbl}</text>`;
});

// Compact 100.0 mm Caliper Scale Verification Bar + single sheet geometry spec footer (Y = 186.0..199.5 mm)
let rulerSvg = `
  <g id="scale-ruler-100mm" transform="translate(15.0, 186.5)">
    <rect x="0" y="0" width="100.0" height="4.8" fill="#ffffff" stroke="#000000" stroke-width="0.25"/>
    <rect x="0" y="0" width="50.0" height="2.4" fill="#111111"/>`;
for (let mm = 0; mm <= 100; mm += 10) {
  rulerSvg += `<line x1="${mm}" y1="0" x2="${mm}" y2="4.8" stroke="#000000" stroke-width="0.22"/>`;
  rulerSvg += `<text x="${mm}" y="7.8" text-anchor="middle" font-family="Helvetica, Arial, sans-serif" font-size="2.2" fill="#111111">${mm}</text>`;
}
rulerSvg += `
    <text x="103.5" y="3.5" font-family="Helvetica, Arial, sans-serif" font-size="2.3" font-weight="700" fill="#b91c1c">100.0 mm SCALE CHECK</text>
  </g>`;

// Clean Top-Left Datum Trim Lines (exact X=10.00 mm, Y=10.00 mm -> Sticker [0,0] cut corner = (+5.00, +5.00 mm))
const datumSvg = `
  <g id="datum-trim-lines">
    <line x1="${DATUM_X.toFixed(2)}" y1="${DATUM_Y.toFixed(2)}" x2="${ARR_END_X.toFixed(2)}" y2="${DATUM_Y.toFixed(2)}" stroke="#000000" stroke-width="0.28"/>
    <line x1="${DATUM_X.toFixed(2)}" y1="${DATUM_Y.toFixed(2)}" x2="${DATUM_X.toFixed(2)}" y2="${ARR_END_Y.toFixed(2)}" stroke="#000000" stroke-width="0.28"/>
    <circle cx="${DATUM_X.toFixed(2)}" cy="${DATUM_Y.toFixed(2)}" r="0.85" fill="none" stroke="#000000" stroke-width="0.22"/>
    <text x="15.00" y="12.20" font-family="Helvetica, Arial, sans-serif" font-size="1.95" font-weight="700" fill="#111111">TOP TRIM DATUM (Y = 10.00 mm • 5.00 mm ABOVE STICKER [0,0] CUT • 3.00 mm ABOVE GRAY BLEED)</text>
    <text x="12.20" y="174.00" transform="rotate(-90 12.20 174.00)" font-family="Helvetica, Arial, sans-serif" font-size="1.95" font-weight="700" fill="#111111">LEFT TRIM DATUM (X = 10.00 mm • 5.00 mm LEFT OF STICKER [0,0] CUT • 3.00 mm LEFT OF BLEED)</text>
  </g>`;

const sheetSvg = `<?xml version="1.0" encoding="UTF-8"?>
<svg xmlns="http://www.w3.org/2000/svg" width="${PAGE_W}mm" height="${PAGE_H}mm" viewBox="0 0 ${PAGE_W} ${PAGE_H}">
  <g id="page-background">
    <rect width="${PAGE_W}" height="${PAGE_H}" fill="#ffffff"/>
  </g>

  ${datumSvg}

  <g id="stickers-24x-artwork">
    ${arrayArtSvg}
  </g>

  <g id="spectro-lot-swatches">
    ${spectroSvg}
  </g>

  ${rulerSvg}

  <g id="sheet-spec-footer" font-family="Helvetica, Arial, sans-serif" fill="#1e293b">
    <text x="148.0" y="189.0" font-size="2.35" font-weight="700">L=25.0 W=23.0 SQ=6.0mm | Cut: 33.0×35.0mm (+2mm bleed, 2mm gap) | Pitch: 39.0×41.0mm</text>
    <text x="148.0" y="192.8" font-size="2.15" fill="#334155">Window: 11.5×15.5mm (R=2.75) | T=-1.5, C=+3.5mm | Code 128C (0.22mm X-dim) | 6×4 = 24/sheet</text>
    <text x="148.0" y="196.4" font-size="1.95" fill="#475569">Datum (10,10) → Sticker [0,0] Cut (+5.0,+5.0mm), Center (+21.5,+22.5mm) | Cutter span: 235×165mm (fits 300×200)</text>
  </g>

  <!-- Cutter die paths (magenta=33x35 outer cut, cyan=11.5x15.5 R=2.75 window). Hidden by default; unhide in AI for cutter! -->
  <g id="cutter-die-paths-hide-to-print" display="none">
    ${arrayCutSvg}
  </g>
</svg>
`;

const sheetPath = path.join(OUT_DIR, "lfa_smart_fiducial_sheet_1to1.svg");
fs.writeFileSync(sheetPath, sheetSvg.trim() + "\n", "utf8");
console.log("Wrote 24-up Landscape US Letter 1:1 sheet:", sheetPath);

// ============================================================================
// 2. SINGLE-STICKER ILLUSTRATOR MASTER TEMPLATE (37.0 x 39.0 mm = 33x35 + 2mm bleed)
// ============================================================================
const singleSvg = `<?xml version="1.0" encoding="UTF-8"?>
<svg xmlns="http://www.w3.org/2000/svg" width="${TILE_W}mm" height="${TILE_L}mm" viewBox="0 0 ${TILE_W} ${TILE_L}">
  <g id="sticker-artwork">
    ${renderStickerTile(TILE_W / 2.0, TILE_L / 2.0, 1)}
  </g>
  <!-- Toggleable Illustrator cutter & alignment guide layer (hide before printing!) -->
  <g id="cutter-die-paths-hide-to-print" opacity="0.85">
    ${renderStickerCutPaths(TILE_W / 2.0, TILE_L / 2.0, 1, true)}
  </g>
</svg>
`;

const singlePath = path.join(OUT_DIR, "lfa_smart_fiducial_cassette_33x35mm.svg");
fs.writeFileSync(singlePath, singleSvg.trim() + "\n", "utf8");
console.log("Wrote single-sticker Illustrator master:", singlePath);
