#!/usr/bin/env node
/**
 * Generates crisp, publication-grade vector SVG diagrams for the LFA Optical
 * Quantification & Color Science research collection:
 *   - fig01_end_to_end_light_path.svg
 *   - fig04_camera_isp_distortion.svg
 *   - fig05_flash_glare_geometry.svg
 *   - fig06_calibration_label_blueprint.svg
 *   - fig08_flash_protocols_and_diffusers.svg
 *   - fig09_simplified_smart_fiducial_label.svg
 */

import fs from "fs";
import path from "path";
import { fileURLToPath } from "url";

const __dirname = path.dirname(fileURLToPath(import.meta.url));
const FIG_DIR = path.resolve(__dirname, "..", "figures");
fs.mkdirSync(FIG_DIR, { recursive: true });

const FONT = "system-ui, -apple-system, 'Segoe UI', Roboto, Helvetica, Arial, sans-serif";
const MONO = "ui-monospace, 'SFMono-Regular', Menlo, Monaco, Consolas, monospace";

function writeSvg(name, content) {
  const out = path.join(FIG_DIR, name);
  fs.writeFileSync(out, content.trim() + "\n", "utf8");
  console.log("Wrote", out);
}

// ============================================================================
// FIGURE 1: Complete End-to-End Physical & Radiometric Forward Model
// ============================================================================
function buildFig01() {
  return `
<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 1280 620" width="1280" height="620">
  <defs>
    <style>
      .title { font: 700 20px ${FONT}; fill: #0f172a; }
      .sub { font: 400 13px ${FONT}; fill: #475569; }
      .box-title { font: 700 13.5px ${FONT}; fill: #0f172a; }
      .box-sub { font: 500 11.5px ${FONT}; fill: #334155; }
      .eq { font: 600 11px ${MONO}; fill: #1e293b; }
      .tag { font: 700 10px ${FONT}; fill: #ffffff; letter-spacing: 0.4px; }
      .note { font: 500 11px ${FONT}; fill: #475569; }
      .cal-title { font: 700 12px ${FONT}; fill: #065f46; }
      .cal-txt { font: 500 11px ${FONT}; fill: #064e3b; }
    </style>
    <marker id="arr" viewBox="0 0 10 10" refX="8.5" refY="5" markerWidth="7" markerHeight="7" orient="auto">
      <path d="M 0 1 L 9 5 L 0 9 z" fill="#334155"/>
    </marker>
    <marker id="arr-red" viewBox="0 0 10 10" refX="8.5" refY="5" markerWidth="7" markerHeight="7" orient="auto">
      <path d="M 0 1 L 9 5 L 0 9 z" fill="#dc2626"/>
    </marker>
    <marker id="arr-grn" viewBox="0 0 10 10" refX="8.5" refY="5" markerWidth="7" markerHeight="7" orient="auto">
      <path d="M 0 1 L 9 5 L 0 9 z" fill="#059669"/>
    </marker>
    <linearGradient id="spectrum" x1="0%" y1="0%" x2="100%" y2="0%">
      <stop offset="0%" stop-color="#6d28d9"/>
      <stop offset="22%" stop-color="#2563eb"/>
      <stop offset="45%" stop-color="#10b981"/>
      <stop offset="68%" stop-color="#eab308"/>
      <stop offset="85%" stop-color="#f97316"/>
      <stop offset="100%" stop-color="#dc2626"/>
    </linearGradient>
    <linearGradient id="ncGrad" x1="0%" y1="0%" x2="0%" y2="100%">
      <stop offset="0%" stop-color="#fff1f2"/>
      <stop offset="100%" stop-color="#fecdd3"/>
    </linearGradient>
  </defs>

  <rect width="1280" height="620" fill="#ffffff" rx="12"/>
  <rect x="0" y="0" width="1280" height="66" fill="#f8fafc" rx="12"/>
  <line x1="0" y1="66" x2="1280" y2="66" stroke="#e2e8f0" stroke-width="1.5"/>
  <text x="28" y="31" class="title">Figure 1. End-to-End Physical &amp; Radiometric Forward Model of Smartphone LFA Imaging</text>
  <text x="28" y="52" class="sub">Six cascaded optical and electronic operators transform true nanoparticle concentration c(x) into 8-bit WebRTC/JPEG pixels — and how an adjacent label inverts each stage.</text>

  <!-- STAGE 1: ILLUMINANT -->
  <g transform="translate(24, 92)">
    <rect width="184" height="275" rx="10" fill="#fffbeb" stroke="#f59e0b" stroke-width="2"/>
    <rect width="184" height="28" rx="10" fill="#f59e0b"/>
    <text x="12" y="18" class="tag">1. ILLUMINANT E(λ, x)</text>
    <text x="12" y="48" class="box-title">Ambient / Flash SPD</text>
    <rect x="12" y="58" width="160" height="8" rx="3" fill="url(#spectrum)"/>
    <!-- Mini SPD sketch -->
    <path d="M 16 112 Q 48 92 75 96 L 80 72 L 85 98 Q 120 82 168 104" fill="none" stroke="#b45309" stroke-width="2"/>
    <line x1="14" y1="114" x2="172" y2="114" stroke="#94a3b8" stroke-width="1"/>
    <text x="16" y="128" class="note">400nm   546nm Hg   700nm</text>
    <text x="12" y="150" class="box-sub">• Daylight D65 / Cloudy</text>
    <text x="12" y="167" class="box-sub">• Incandescent (2856 K)</text>
    <text x="12" y="184" class="box-sub">• Fluorescent (Hg spikes)</text>
    <text x="12" y="201" class="box-sub">• Phone LED (480nm dip)</text>
    <text x="12" y="218" class="box-sub">• Spatial gradient g(x,y)</text>
    <rect x="10" y="232" width="164" height="32" rx="6" fill="#fef3c7" stroke="#fcd34d"/>
    <text x="18" y="252" class="eq">L_in = g(x,y) · E(λ)</text>
  </g>

  <line x1="208" y1="225" x2="232" y2="225" stroke="#334155" stroke-width="2.2" marker-end="url(#arr)"/>

  <!-- STAGE 2: TURBID MEMBRANE + SAUNDERSON -->
  <g transform="translate(236, 92)">
    <rect width="222" height="275" rx="10" fill="#fff1f2" stroke="#e11d48" stroke-width="2"/>
    <rect width="222" height="28" rx="10" fill="#e11d48"/>
    <text x="12" y="18" class="tag">2. MEMBRANE &amp; CONJUGATE</text>
    <text x="12" y="48" class="box-title">Kubelka-Munk + Saunderson</text>
    <!-- Schematic cross-section of nitrocellulose -->
    <rect x="14" y="58" width="194" height="58" rx="4" fill="url(#ncGrad)" stroke="#fda4af"/>
    <line x1="14" y1="73" x2="208" y2="73" stroke="#fb7185" stroke-dasharray="3,3"/>
    <!-- Incoming ray + specular bounce + multiple scattering -->
    <path d="M 42 50 L 66 58 L 90 50" fill="none" stroke="#dc2626" stroke-width="1.8" marker-end="url(#arr-red)"/>
    <text x="95" y="56" font-family="${FONT}" font-size="9.5" fill="#be123c" font-weight="700">k₁ Specular</text>
    <path d="M 66 58 L 76 84 L 96 72 L 116 96 L 132 76 L 146 58" fill="none" stroke="#1d4ed8" stroke-width="1.6"/>
    <!-- AuNP dots -->
    <circle cx="82" cy="80" r="3.5" fill="#9f1239"/>
    <circle cx="102" cy="86" r="3.5" fill="#9f1239"/>
    <circle cx="122" cy="82" r="3.5" fill="#9f1239"/>
    <circle cx="140" cy="88" r="3.5" fill="#9f1239"/>
    <text x="20" y="110" font-family="${FONT}" font-size="10" fill="#881337">Porous NC (n≈1.50) + AuNP LSPR</text>
    <text x="12" y="136" class="box-sub">• Absorber: K(λ) = K₀ + ε(λ)·c(x)</text>
    <text x="12" y="153" class="box-sub">• Scattering S: drops ~2.6× if WET</text>
    <text x="12" y="170" class="box-sub">• Fresnel glare k₁ + internal k₂</text>
    <text x="12" y="187" class="box-sub">• Dichromatic glare +m_s(x)·E(λ)</text>
    <rect x="10" y="198" width="202" height="66" rx="6" fill="#ffe4e6" stroke="#fda4af"/>
    <text x="16" y="216" class="eq">F(R∞) = (1-R∞)²/(2R∞) = K/S</text>
    <text x="16" y="234" class="eq">R_m = k₁ + (1-k₁)(1-k₂)R∞</text>
    <text x="16" y="250" class="eq">           / (1 - k₂·R∞)</text>
  </g>

  <line x1="458" y1="225" x2="482" y2="225" stroke="#334155" stroke-width="2.2" marker-end="url(#arr)"/>

  <!-- STAGE 3: LENS & OPTICS -->
  <g transform="translate(486, 92)">
    <rect width="178" height="275" rx="10" fill="#f0f9ff" stroke="#0284c7" stroke-width="2"/>
    <rect width="178" height="28" rx="10" fill="#0284c7"/>
    <text x="12" y="18" class="tag">3. LENS &amp; GEOMETRY</text>
    <text x="12" y="48" class="box-title">PSF, Vignetting, Flare</text>
    <!-- Lens icon -->
    <ellipse cx="89" cy="84" rx="14" ry="26" fill="#bae6fd" stroke="#0284c7" stroke-width="2"/>
    <line x1="24" y1="70" x2="75" y2="70" stroke="#0369a1" stroke-width="1.5"/>
    <line x1="24" y1="98" x2="75" y2="98" stroke="#0369a1" stroke-width="1.5"/>
    <line x1="103" y1="70" x2="152" y2="84" stroke="#0369a1" stroke-width="1.5"/>
    <line x1="103" y1="98" x2="152" y2="84" stroke="#0369a1" stroke-width="1.5"/>
    <text x="12" y="136" class="box-sub">• Optical PSF blur h_PSF(x)</text>
    <text x="12" y="153" class="box-sub">  (Jensen bias on K/S!)</text>
    <text x="12" y="170" class="box-sub">• Perspective / zoom (ppm)</text>
    <text x="12" y="187" class="box-sub">• cos⁴(θ) vignetting V(x)</text>
    <text x="12" y="204" class="box-sub">• Veiling lens flare +L_f</text>
    <rect x="10" y="220" width="158" height="44" rx="6" fill="#e0f2fe" stroke="#7dd3fc"/>
    <text x="16" y="238" class="eq">I_opt = V·(L*h_PSF)</text>
    <text x="16" y="254" class="eq">        + L_flare</text>
  </g>

  <line x1="664" y1="225" x2="688" y2="225" stroke="#334155" stroke-width="2.2" marker-end="url(#arr)"/>

  <!-- STAGE 4: CMOS BAYER SENSOR -->
  <g transform="translate(692, 92)">
    <rect width="182" height="275" rx="10" fill="#f5f3ff" stroke="#7c3aed" stroke-width="2"/>
    <rect width="182" height="28" rx="10" fill="#7c3aed"/>
    <text x="12" y="18" class="tag">4. BAYER CMOS SENSOR</text>
    <text x="12" y="48" class="box-title">Spectral Integration</text>
    <!-- Mini Bayer 2x2 -->
    <g transform="translate(56, 58)">
      <rect x="0" y="0" width="26" height="22" fill="#ef4444" stroke="#fff"/>
      <rect x="26" y="0" width="26" height="22" fill="#22c55e" stroke="#fff"/>
      <rect x="0" y="22" width="26" height="22" fill="#22c55e" stroke="#fff"/>
      <rect x="26" y="22" width="26" height="22" fill="#3b82f6" stroke="#fff"/>
      <text x="9" y="15" font-size="11" fill="#fff" font-weight="700" font-family="${FONT}">R</text>
      <text x="35" y="15" font-size="11" fill="#fff" font-weight="700" font-family="${FONT}">G</text>
      <text x="9" y="37" font-size="11" fill="#fff" font-weight="700" font-family="${FONT}">G</text>
      <text x="35" y="37" font-size="11" fill="#fff" font-weight="700" font-family="${FONT}">B</text>
    </g>
    <text x="12" y="126" class="box-sub">• Different SSF S_c(λ) per</text>
    <text x="12" y="142" class="box-sub">  phone model (violates</text>
    <text x="12" y="158" class="box-sub">  Luther-Ives condition)</text>
    <text x="12" y="176" class="box-sub">• Exposure τ · ISO gain</text>
    <text x="12" y="194" class="box-sub">• Linear RAW domain</text>
    <rect x="10" y="212" width="162" height="52" rx="6" fill="#ede9fe" stroke="#c4b5fd"/>
    <text x="16" y="231" class="eq">ρ_c = τ∫E(λ)R(λ)S_c(λ)dλ</text>
    <text x="16" y="250" class="eq">  (c ∈ {R, G, B})</text>
  </g>

  <line x1="874" y1="225" x2="898" y2="225" stroke="#334155" stroke-width="2.2" marker-end="url(#arr)"/>

  <!-- STAGE 5: SMARTPHONE ISP -->
  <g transform="translate(902, 92)">
    <rect width="196" height="275" rx="10" fill="#fef2f2" stroke="#dc2626" stroke-width="2"/>
    <rect width="196" height="28" rx="10" fill="#dc2626"/>
    <text x="12" y="18" class="tag">5. SMARTPHONE ISP (TRAP!)</text>
    <text x="12" y="48" class="box-title">Non-Linear Rendering</text>
    <!-- S-curve mini icon -->
    <rect x="18" y="58" width="160" height="46" rx="4" fill="#fff" stroke="#fecaca"/>
    <path d="M 28 98 C 72 96, 86 64, 168 62" fill="none" stroke="#dc2626" stroke-width="2.5"/>
    <line x1="28" y1="98" x2="168" y2="62" stroke="#94a3b8" stroke-dasharray="3,3"/>
    <text x="12" y="124" class="box-sub">• Auto White Balance (AWB)</text>
    <text x="12" y="141" class="box-sub">• CCT-dependent 3×3 CCM</text>
    <text x="12" y="157" class="box-sub">  (negative R,B bleed into G!)</text>
    <text x="12" y="174" class="box-sub">• S-curve CRF / Local HDR</text>
    <text x="12" y="191" class="box-sub">• Unsharp mask + 8-bit clip</text>
    <rect x="10" y="206" width="176" height="58" rx="6" fill="#fee2e2" stroke="#fca5a5"/>
    <text x="16" y="224" class="eq">y = f_CRF( M_CCM · D_WB · ρ )</text>
    <text x="16" y="242" class="eq">Major error source!</text>
    <text x="16" y="257" class="eq">(RMSE ~79% uncalibrated)</text>
  </g>

  <line x1="1098" y1="225" x2="1122" y2="225" stroke="#334155" stroke-width="2.2" marker-end="url(#arr)"/>

  <!-- STAGE 6: FIA OUTPUT -->
  <g transform="translate(1126, 92)">
    <rect width="130" height="275" rx="10" fill="#ecfdf5" stroke="#059669" stroke-width="2"/>
    <rect width="130" height="28" rx="10" fill="#059669"/>
    <text x="10" y="18" class="tag">6. FIA ENGINE</text>
    <text x="12" y="50" class="box-title">Quantification</text>
    <text x="12" y="76" class="box-sub">Reads Strip +</text>
    <text x="12" y="92" class="box-sub">Adjacent Label</text>
    <text x="12" y="114" class="box-sub">Recovers:</text>
    <text x="12" y="132" class="box-sub">• Linear R_cal(x)</text>
    <text x="12" y="149" class="box-sub">• Δ(K/S) profile</text>
    <text x="12" y="166" class="box-sub">• Physical AUC</text>
    <text x="12" y="183" class="box-sub">  (mm·K/S)</text>
    <text x="12" y="200" class="box-sub">• Quality gates</text>
    <rect x="10" y="216" width="110" height="48" rx="6" fill="#d1fae5" stroke="#6ee7b7"/>
    <text x="16" y="236" class="eq">c_hat ≈ c</text>
    <text x="16" y="253" class="eq">CV ~ 3–4%</text>
  </g>

  <!-- BOTTOM CALIBRATION FEEDBACK BANNER -->
  <g transform="translate(24, 396)">
    <rect width="1232" height="198" rx="12" fill="#f0fdf4" stroke="#10b981" stroke-width="2"/>
    <rect width="1232" height="30" rx="12" fill="#059669"/>
    <text x="16" y="20" class="tag">INVERSE STRATEGY: HOW EACH ELEMENT OF THE ADJACENT CALIBRATION LABEL CANCELS EACH PHYSICAL DISTORTION</text>

    <!-- 5 mapped cards -->
    <g transform="translate(14, 44)">
      <rect width="228" height="138" rx="8" fill="#ffffff" stroke="#a7f3d0" stroke-width="1.5"/>
      <text x="12" y="22" class="cal-title">1. Matte 6-Step Gray Wedge</text>
      <text x="12" y="42" class="cal-txt">Cancels: Stage 5 CRF / S-curve,</text>
      <text x="12" y="58" class="cal-txt">Auto-Exposure, &amp; Stage 3 Flare.</text>
      <text x="12" y="78" class="cal-txt">Method: Monotone PCHIP fit</text>
      <text x="12" y="94" class="cal-txt">y_obs → true matte R_nom.</text>
      <text x="12" y="116" font-family="${FONT}" font-size="10.5" fill="#b45309" font-weight="700">Blind to CCM cross-talk!</text>
    </g>

    <g transform="translate(256, 44)">
      <rect width="242" height="138" rx="8" fill="#ffffff" stroke="#a7f3d0" stroke-width="1.5"/>
      <text x="12" y="22" class="cal-title">2. 7 Chromatic Matte Swatches</text>
      <text x="12" y="42" class="cal-txt">Cancels: Stage 5 CCM cross-talk,</text>
      <text x="12" y="58" class="cal-txt">Stage 4 Sensor SSF differences,</text>
      <text x="12" y="74" class="cal-txt">&amp; Stage 1 Illuminant CCT shifts.</text>
      <text x="12" y="94" class="cal-txt">Method: Finlayson Root-Poly (3×6)</text>
      <text x="12" y="110" class="cal-txt">to canonical D65 linear sRGB.</text>
      <text x="12" y="128" font-family="${FONT}" font-size="10.5" fill="#059669" font-weight="700">RMSE 22% → 3.6%!</text>
    </g>

    <g transform="translate(512, 44)">
      <rect width="228" height="138" rx="8" fill="#ffffff" stroke="#a7f3d0" stroke-width="1.5"/>
      <text x="12" y="22" class="cal-title">3. Saunderson + Kubelka-Munk</text>
      <text x="12" y="42" class="cal-txt">Cancels: Stage 2 nonlinear</text>
      <text x="12" y="58" class="cal-txt">turbid-medium saturation and</text>
      <text x="12" y="74" class="cal-txt">Fresnel surface reflection k₁, k₂.</text>
      <text x="12" y="96" class="cal-txt">Yields Δ(K/S) ∝ particle density c</text>
      <text x="12" y="112" class="cal-txt">across 2+ orders of magnitude.</text>
    </g>

    <g transform="translate(754, 44)">
      <rect width="228" height="138" rx="8" fill="#ffffff" stroke="#a7f3d0" stroke-width="1.5"/>
      <text x="12" y="22" class="cal-title">4. Fiducials + 5° Slanted Edge</text>
      <text x="12" y="42" class="cal-txt">Cancels: Stage 3 zoom, tilt,</text>
      <text x="12" y="58" class="cal-txt">perspective, &amp; defocus blur.</text>
      <text x="12" y="78" class="cal-txt">Exact px/mm physical scale +</text>
      <text x="12" y="94" class="cal-txt">direct PSF σ_PSF(mm) gate to</text>
      <text x="12" y="110" class="cal-txt">prevent Jensen's K/S blur bias.</text>
    </g>

    <g transform="translate(996, 44)">
      <rect width="222" height="138" rx="8" fill="#ffffff" stroke="#a7f3d0" stroke-width="1.5"/>
      <text x="12" y="22" class="cal-title">5. Glare Witness + Dry Gate</text>
      <text x="12" y="42" class="cal-txt">Detects: Stage 2 specular glare</text>
      <text x="12" y="58" class="cal-txt">(matte vs gloss dark pair) and</text>
      <text x="12" y="74" class="cal-txt">Stage 2 membrane wetness.</text>
      <text x="12" y="96" class="cal-txt">Guides user tilt live in fia</text>
      <text x="12" y="112" class="cal-txt">before frame lock!</text>
    </g>
  </g>

  <!-- Connecting arrows up from banner to pipeline -->
  <line x1="150" y1="396" x2="150" y2="371" stroke="#059669" stroke-width="1.8" stroke-dasharray="4,3" marker-end="url(#arr-grn)"/>
  <line x1="380" y1="396" x2="380" y2="371" stroke="#059669" stroke-width="1.8" stroke-dasharray="4,3" marker-end="url(#arr-grn)"/>
  <line x1="575" y1="396" x2="575" y2="371" stroke="#059669" stroke-width="1.8" stroke-dasharray="4,3" marker-end="url(#arr-grn)"/>
  <line x1="785" y1="396" x2="785" y2="371" stroke="#059669" stroke-width="1.8" stroke-dasharray="4,3" marker-end="url(#arr-grn)"/>
  <line x1="1000" y1="396" x2="1000" y2="371" stroke="#059669" stroke-width="1.8" stroke-dasharray="4,3" marker-end="url(#arr-grn)"/>
</svg>`;
}

// ============================================================================
// FIGURE 4: Smartphone ISP Forward Pipeline vs Strict Inverse Order
// ============================================================================
function buildFig04() {
  return `
<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 1240 540" width="1240" height="540">
  <defs>
    <style>
      .title { font: 700 19px ${FONT}; fill: #0f172a; }
      .sub { font: 400 13px ${FONT}; fill: #475569; }
      .sec { font: 700 13px ${FONT}; fill: #ffffff; letter-spacing: 0.4px; }
      .bt { font: 700 12.5px ${FONT}; fill: #0f172a; }
      .bs { font: 400 11px ${FONT}; fill: #334155; }
      .eq { font: 600 11px ${MONO}; fill: #1e293b; }
      .warn-t { font: 700 12.5px ${FONT}; fill: #991b1b; }
      .warn-s { font: 500 11.5px ${FONT}; fill: #7f1d1d; }
    </style>
    <marker id="ar" viewBox="0 0 10 10" refX="8.5" refY="5" markerWidth="6.5" markerHeight="6.5" orient="auto">
      <path d="M 0 1 L 9 5 L 0 9 z" fill="#475569"/>
    </marker>
    <marker id="ag" viewBox="0 0 10 10" refX="8.5" refY="5" markerWidth="6.5" markerHeight="6.5" orient="auto">
      <path d="M 0 1 L 9 5 L 0 9 z" fill="#059669"/>
    </marker>
  </defs>

  <rect width="1240" height="540" fill="#ffffff" rx="12"/>
  <rect width="1240" height="62" fill="#f8fafc" rx="12"/>
  <line x1="0" y1="62" x2="1240" y2="62" stroke="#e2e8f0" stroke-width="1.5"/>
  <text x="26" y="30" class="title">Figure 4. Inside the Smartphone ISP: Forward Distortion vs. Exact Non-Commutative Inverse Order</text>
  <text x="26" y="50" class="sub">Because f_CRF(·) is nonlinear and M_CCM mixes channels, operators do NOT commute: you must invert CRF before CCM, and CCM before Kubelka-Munk.</text>

  <!-- FORWARD ISP ROW -->
  <rect x="24" y="82" width="1192" height="142" rx="10" fill="#fef2f2" stroke="#fca5a5" stroke-width="1.5"/>
  <rect x="24" y="82" width="1192" height="26" rx="10" fill="#b91c1c"/>
  <text x="38" y="99" class="sec">FORWARD SMARTPHONE ISP PIPELINE (RAW LINEAR LIGHT → CONSUMER 8-BIT sRGB / WebRTC FRAME)</text>

  <!-- Boxes 1..6 -->
  <g transform="translate(38, 120)">
    <rect width="156" height="90" rx="8" fill="#fff" stroke="#cbd5e1" stroke-width="1.5"/>
    <text x="10" y="20" class="bt">1. Linear Sensor RAW</text>
    <text x="10" y="38" class="bs">Bayer demosaic +</text>
    <text x="10" y="53" class="bs">black level subtract</text>
    <text x="10" y="76" class="eq">ρ = [ρ_R, ρ_G, ρ_B]ᵀ</text>
  </g>
  <line x1="194" y1="165" x2="218" y2="165" stroke="#475569" stroke-width="2" marker-end="url(#ar)"/>

  <g transform="translate(222, 120)">
    <rect width="160" height="90" rx="8" fill="#fff" stroke="#cbd5e1" stroke-width="1.5"/>
    <text x="10" y="20" class="bt">2. AE + Auto WB</text>
    <text x="10" y="38" class="bs">Diagonal von Kries</text>
    <text x="10" y="53" class="bs">gain scaling (varies!)</text>
    <text x="10" y="76" class="eq">ρ' = τ·diag(g_R,g_G,g_B)ρ</text>
  </g>
  <line x1="382" y1="165" x2="406" y2="165" stroke="#475569" stroke-width="2" marker-end="url(#ar)"/>

  <g transform="translate(410, 120)">
    <rect width="194" height="90" rx="8" fill="#fff7ed" stroke="#f97316" stroke-width="2"/>
    <text x="10" y="20" class="bt">3. CCT-Dependent CCM</text>
    <text x="10" y="38" class="bs">Mixes R,G,B to boost chroma!</text>
    <text x="10" y="55" class="eq">G_lin=-0.26R+1.54G-0.28B</text>
    <text x="10" y="76" class="bs" fill="#c2410c">Shifts dynamically with CCT</text>
  </g>
  <line x1="604" y1="165" x2="628" y2="165" stroke="#475569" stroke-width="2" marker-end="url(#ar)"/>

  <g transform="translate(632, 120)">
    <rect width="188" height="90" rx="8" fill="#fff7ed" stroke="#dc2626" stroke-width="2"/>
    <text x="10" y="20" class="bt">4. Tone Curve / CRF</text>
    <text x="10" y="38" class="bs">sRGB γ≈2.2 + proprietary</text>
    <text x="10" y="53" class="bs">S-curve + local HDR map</text>
    <text x="10" y="76" class="eq">y_c = f_CRF( x_lin,c )</text>
  </g>
  <line x1="820" y1="165" x2="844" y2="165" stroke="#475569" stroke-width="2" marker-end="url(#ar)"/>

  <g transform="translate(848, 120)">
    <rect width="166" height="90" rx="8" fill="#fff" stroke="#cbd5e1" stroke-width="1.5"/>
    <text x="10" y="20" class="bt">5. Sharpen + Denoise</text>
    <text x="10" y="38" class="bs">Unsharp mask halos</text>
    <text x="10" y="53" class="bs">around dark C/T lines</text>
    <text x="10" y="76" class="bs">+ spatial noise filter</text>
  </g>
  <line x1="1014" y1="165" x2="1038" y2="165" stroke="#475569" stroke-width="2" marker-end="url(#ar)"/>

  <g transform="translate(1042, 120)">
    <rect width="158" height="90" rx="8" fill="#fee2e2" stroke="#ef4444" stroke-width="1.5"/>
    <text x="10" y="20" class="bt">6. 8-bit Quant + Clip</text>
    <text x="10" y="38" class="bs">RGBA8 [0..255] via</text>
    <text x="10" y="53" class="bs">WebRTC / JPEG 4:2:0</text>
    <text x="10" y="76" class="eq">Chroma subsampling!</text>
  </g>

  <!-- STRICT INVERSE PIPELINE ROW -->
  <rect x="24" y="246" width="1192" height="142" rx="10" fill="#ecfdf5" stroke="#6ee7b7" stroke-width="1.5"/>
  <rect x="24" y="246" width="1192" height="26" rx="10" fill="#047857"/>
  <text x="38" y="263" class="sec">STRICT MATHEMATICAL INVERSE PIPELINE (INVERT OUTERMOST NONLINEARITIES FIRST!)</text>

  <g transform="translate(38, 284)">
    <rect width="210" height="90" rx="8" fill="#fff" stroke="#10b981" stroke-width="1.8"/>
    <text x="10" y="20" class="bt">Inv-1. Neutral Wedge PCHIP</text>
    <text x="10" y="38" class="bs">Fit f⁻¹_c(y) per channel from</text>
    <text x="10" y="53" class="bs">6 matte gray patches (0.05–0.90)</text>
    <text x="10" y="75" class="eq">→ Removes CRF, AE &amp; Flare</text>
  </g>
  <line x1="248" y1="329" x2="274" y2="329" stroke="#059669" stroke-width="2.2" marker-end="url(#ag)"/>

  <g transform="translate(278, 284)">
    <rect width="234" height="90" rx="8" fill="#fff" stroke="#10b981" stroke-width="1.8"/>
    <text x="10" y="20" class="bt">Inv-2. Root-Poly CCM (3×6)</text>
    <text x="10" y="38" class="bs">Fit Finlayson deg-2 root-poly on</text>
    <text x="10" y="53" class="bs">linearized gray + 7 color swatches</text>
    <text x="10" y="75" class="eq">→ Removes CCM, SSF &amp; CCT</text>
  </g>
  <line x1="512" y1="329" x2="538" y2="329" stroke="#059669" stroke-width="2.2" marker-end="url(#ag)"/>

  <g transform="translate(542, 284)">
    <rect width="206" height="90" rx="8" fill="#fff" stroke="#10b981" stroke-width="1.8"/>
    <text x="10" y="20" class="bt">Inv-3. Shading &amp; PSF Gate</text>
    <text x="10" y="38" class="bs">Divide by smooth local ALS</text>
    <text x="10" y="53" class="bs">bg(x) in LINEAR space; gate</text>
    <text x="10" y="75" class="eq">σ_PSF &lt; 0.25mm (or deconvolve)</text>
  </g>
  <line x1="748" y1="329" x2="774" y2="329" stroke="#059669" stroke-width="2.2" marker-end="url(#ag)"/>

  <g transform="translate(778, 284)">
    <rect width="206" height="90" rx="8" fill="#fff" stroke="#10b981" stroke-width="1.8"/>
    <text x="10" y="20" class="bt">Inv-4. Saunderson + KM</text>
    <text x="10" y="38" class="bs">Invert k₁,k₂ boundary optics,</text>
    <text x="10" y="53" class="bs">then F(R∞) = (1-R∞)²/(2R∞)</text>
    <text x="10" y="75" class="eq">Δ(K/S) = F(R_line) - F(R_bg)</text>
  </g>
  <line x1="984" y1="329" x2="1010" y2="329" stroke="#059669" stroke-width="2.2" marker-end="url(#ag)"/>

  <g transform="translate(1014, 284)">
    <rect width="186" height="90" rx="8" fill="#d1fae5" stroke="#059669" stroke-width="2"/>
    <text x="10" y="20" class="bt">Inv-5. Physical AUC</text>
    <text x="10" y="38" class="bs">Integrate Δ(K/S) over mm</text>
    <text x="10" y="53" class="bs">using fiducial px/mm scale</text>
    <text x="10" y="75" class="eq">Invariant across phones!</text>
  </g>

  <!-- TWO CRITICAL SUBTLETIES BOXES -->
  <g transform="translate(24, 410)">
    <rect width="584" height="108" rx="10" fill="#fffbeb" stroke="#f59e0b" stroke-width="1.8"/>
    <text x="16" y="24" class="warn-t" fill="#92400e">SUBTLETY A: Why a Neutral Grayscale Wedge Alone Cannot Fix Camera Variation</text>
    <text x="16" y="46" class="bs">On any neutral gray patch, R = G = B = ρ. Every row of a valid CCM sums to 1.0:</text>
    <text x="16" y="66" class="eq">G_out = (-0.26 + 1.54 - 0.28) · ρ = 1.00 · ρ   ← Off-diagonal cross-talk vanishes on gray!</text>
    <text x="16" y="88" class="bs">On a red/magenta AuNP line (R ≫ G), -0.26·R slashes G_out far below true green reflectance.</text>
    <text x="16" y="102" class="bs" font-weight="700">→ Chromatic swatches are mathematically mandatory to observe and invert the CCM.</text>
  </g>

  <g transform="translate(632, 410)">
    <rect width="584" height="108" rx="10" fill="#fef2f2" stroke="#ef4444" stroke-width="1.8"/>
    <text x="16" y="24" class="warn-t">SUBTLETY B: Local Tone Mapping (HDR) &amp; Spatial Proximity</text>
    <text x="16" y="46" class="bs">Modern iOS/Android ISPs apply spatially varying local tone mapping (LTM) and highlight recovery:</text>
    <text x="16" y="66" class="eq">y(x) = f_local( x_lin(x) ; neighborhood_mean(x) )</text>
    <text x="16" y="88" class="bs">A calibration card held 5 cm away experiences a DIFFERENT local tone curve than the strip.</text>
    <text x="16" y="102" class="bs" font-weight="700">→ Placing the neutral wedge &amp; swatches immediately adjacent (&lt;5 mm) keeps LTM matched!</text>
  </g>
</svg>`;
}

// ============================================================================
// FIGURE 5: Flash Geometry, Dichromatic Glare Model & Flash/No-Flash Trap
// ============================================================================
function buildFig05() {
  return `
<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 1260 500" width="1260" height="500">
  <defs>
    <style>
      .title { font: 700 19px ${FONT}; fill: #0f172a; }
      .sub { font: 400 13px ${FONT}; fill: #475569; }
      .pt { font: 700 14px ${FONT}; fill: #0f172a; }
      .ps { font: 400 11.5px ${FONT}; fill: #334155; }
      .eq { font: 600 11px ${MONO}; fill: #1e293b; }
      .lbl { font: 700 11px ${FONT}; fill: #1e293b; }
    </style>
    <marker id="a1" viewBox="0 0 10 10" refX="8" refY="5" markerWidth="6" markerHeight="6" orient="auto">
      <path d="M 0 1 L 9 5 L 0 9 z" fill="#dc2626"/>
    </marker>
    <marker id="a2" viewBox="0 0 10 10" refX="8" refY="5" markerWidth="6" markerHeight="6" orient="auto">
      <path d="M 0 1 L 9 5 L 0 9 z" fill="#059669"/>
    </marker>
    <marker id="a3" viewBox="0 0 10 10" refX="8" refY="5" markerWidth="6" markerHeight="6" orient="auto">
      <path d="M 0 1 L 9 5 L 0 9 z" fill="#2563eb"/>
    </marker>
  </defs>

  <rect width="1260" height="500" fill="#ffffff" rx="12"/>
  <rect width="1260" height="62" fill="#f8fafc" rx="12"/>
  <line x1="0" y1="62" x2="1260" y2="62" stroke="#e2e8f0" stroke-width="1.5"/>
  <text x="26" y="30" class="title">Figure 5. Specular Glare, Dichromatic Reflection Physics, and Smartphone Flash Trade-offs</text>
  <text x="26" y="50" class="sub">Why coaxial phone flash creates macro glare, how glare moves pixels in RGB space, and why naive Flash−NoFlash fails in WebRTC/JPEG.</text>

  <!-- PANEL 1: COAXIAL FLASH VS 45-DEG GEOMETRY -->
  <g transform="translate(24, 82)">
    <rect width="390" height="394" rx="10" fill="#f8fafc" stroke="#cbd5e1" stroke-width="1.5"/>
    <text x="16" y="26" class="pt">A. Coaxial Flash vs. 45°/0° Geometry</text>

    <!-- Top sub-diagram: Coaxial trap -->
    <rect x="16" y="40" width="358" height="162" rx="8" fill="#fef2f2" stroke="#fca5a5"/>
    <text x="26" y="58" class="lbl" fill="#991b1b">Coaxial Phone Flash (0°/0° Macro Trap)</text>
    <!-- Phone body -->
    <rect x="128" y="68" width="130" height="22" rx="5" fill="#1e293b"/>
    <circle cx="170" cy="79" r="6" fill="#38bdf8" stroke="#fff"/>
    <circle cx="192" cy="79" r="5" fill="#fef08a" stroke="#f59e0b"/>
    <text x="108" y="83" font-size="9.5" fill="#334155" font-family="${FONT}">Lens</text>
    <text x="204" y="83" font-size="9.5" fill="#fef08a" font-family="${FONT}">LED (8mm away)</text>
    <!-- LFA strip -->
    <rect x="76" y="166" width="234" height="14" rx="2" fill="#ffffff" stroke="#64748b"/>
    <rect x="172" y="166" width="14" height="14" fill="#e11d48"/>
    <text x="130" y="194" font-size="10.5" fill="#475569" font-family="${FONT}">LFA Strip (d ≈ 100 mm → θ ≈ 4.5°)</text>
    <!-- Specular bounce straight into lens! -->
    <line x1="192" y1="86" x2="180" y2="165" stroke="#f59e0b" stroke-width="2" marker-end="url(#a1)"/>
    <line x1="180" y1="165" x2="170" y2="87" stroke="#dc2626" stroke-width="2.4" marker-end="url(#a1)"/>
    <!-- Specular lobe -->
    <path d="M 180 165 L 154 128 Q 170 116 186 128 Z" fill="#ef4444" fill-opacity="0.22" stroke="#dc2626" stroke-dasharray="3,2"/>
    <text x="200" y="128" font-size="10.5" fill="#b91c1c" font-weight="700" font-family="${FONT}">Glare lobe hits lens!</text>
    <text x="200" y="143" font-size="10" fill="#7f1d1d" font-family="${FONT}">+ 1/r² hotspot &amp; shadows</text>

    <!-- Bottom sub-diagram: 45/0 geometry -->
    <rect x="16" y="214" width="358" height="164" rx="8" fill="#ecfdf5" stroke="#6ee7b7"/>
    <text x="26" y="232" class="lbl" fill="#065f46">Diffuse Ambient or 45°/0° Tilt (Glare-Free)</text>
    <!-- Tilted Phone / Off-axis light -->
    <g transform="translate(275, 250) rotate(22)">
      <rect x="-35" y="-10" width="70" height="18" rx="4" fill="#1e293b"/>
      <circle cx="0" cy="-1" r="5" fill="#38bdf8" stroke="#fff"/>
    </g>
    <!-- Off-axis lamp -->
    <circle cx="76" cy="264" r="10" fill="#fde047" stroke="#ca8a04" stroke-width="1.5"/>
    <text x="36" y="290" font-size="10" fill="#854d0e" font-family="${FONT}">45° Light</text>
    <!-- Strip -->
    <rect x="76" y="342" width="234" height="14" rx="2" fill="#ffffff" stroke="#64748b"/>
    <rect x="172" y="342" width="14" height="14" fill="#e11d48"/>
    <!-- Incident 45 deg, specular misses camera! -->
    <line x1="84" y1="272" x2="178" y2="341" stroke="#ca8a04" stroke-width="2"/>
    <line x1="178" y1="341" x2="292" y2="278" stroke="#ef4444" stroke-width="1.8" stroke-dasharray="4,3"/>
    <text x="260" y="308" font-size="10" fill="#b91c1c" font-family="${FONT}">Specular misses</text>
    <!-- Diffuse rays to camera -->
    <line x1="178" y1="341" x2="262" y2="262" stroke="#059669" stroke-width="2.2" marker-end="url(#a2)"/>
    <text x="150" y="310" font-size="10.5" fill="#047857" font-weight="700" font-family="${FONT}">Pure Diffuse K/S</text>
    <text x="86" y="370" font-size="10" fill="#065f46" font-family="${FONT}">Tilt phone ~15–25° if using flash, or use diffuse ambient</text>
  </g>

  <!-- PANEL 2: SHAFER DICHROMATIC REFLECTION MODEL -->
  <g transform="translate(434, 82)">
    <rect width="390" height="394" rx="10" fill="#f8fafc" stroke="#cbd5e1" stroke-width="1.5"/>
    <text x="16" y="26" class="pt">B. Shafer's Dichromatic Reflection Model</text>
    <text x="16" y="45" class="eq">I(x) = m_d(x)·c_diffuse + m_s(x)·c_illuminant</text>

    <!-- 2D R vs G color plane plot -->
    <rect x="26" y="60" width="338" height="222" rx="8" fill="#ffffff" stroke="#e2e8f0"/>
    <!-- Axes -->
    <line x1="60" y1="258" x2="340" y2="258" stroke="#334155" stroke-width="1.8"/>
    <line x1="60" y1="258" x2="60" y2="76" stroke="#334155" stroke-width="1.8"/>
    <text x="268" y="274" class="lbl">Linear Red (R)</text>
    <text x="20" y="160" class="lbl" transform="rotate(-90 20 160)">Linear Green (G)</text>

    <!-- Neutral white diagonal -->
    <line x1="60" y1="258" x2="310" y2="86" stroke="#94a3b8" stroke-width="1.5" stroke-dasharray="5,4"/>
    <text x="242" y="102" font-size="10.5" fill="#64748b" font-family="${FONT}">Neutral Gray / White</text>
    <circle cx="290" cy="100" r="5" fill="#94a3b8" stroke="#1e293b"/>
    <text x="298" y="103" font-size="10" fill="#1e293b" font-weight="700" font-family="${FONT}">Blank NC</text>

    <!-- Pure diffuse AuNP vector (Red stays high, Green drops low) -->
    <line x1="60" y1="258" x2="256" y2="196" stroke="#e11d48" stroke-width="2.8" marker-end="url(#a1)"/>
    <circle cx="256" cy="196" r="5.5" fill="#e11d48"/>
    <text x="150" y="242" font-size="10.5" fill="#be123c" font-weight="700" font-family="${FONT}">True Diffuse AuNP</text>

    <!-- Specular glare vector added parallel to illuminant diagonal! -->
    <line x1="256" y1="196" x2="318" y2="153" stroke="#2563eb" stroke-width="2.6" marker-end="url(#a3)"/>
    <circle cx="318" cy="153" r="5.5" fill="#f472b6" stroke="#1d4ed8" stroke-width="1.8"/>
    <text x="220" y="148" font-size="10.5" fill="#1d4ed8" font-weight="700" font-family="${FONT}">+ Specular Glare m_s·c_s</text>
    <text x="234" y="162" font-size="10" fill="#334155" font-family="${FONT}">(washed-out pink!)</text>

    <!-- Explanation bullets -->
    <text x="16" y="302" class="ps">• Surface glare reflects the <tspan font-weight="700">illuminant spectrum E(λ)</tspan></text>
    <text x="24" y="318" class="ps">without entering the nitrocellulose matrix.</text>
    <text x="16" y="338" class="ps">• Uniform glare (+m_s) shifts BOTH strip &amp; label wedge,</text>
    <text x="24" y="354" class="ps">so the <tspan font-weight="700" fill="#047857">neutral step wedge cancels uniform flare</tspan>.</text>
    <text x="16" y="374" class="ps">• Localized specular hotspots must be <tspan font-weight="700" fill="#b91c1c">gated &amp; rejected</tspan>.</text>
  </g>

  <!-- PANEL 3: FLASH / NO-FLASH AMBIENT SUBTRACTION -->
  <g transform="translate(844, 82)">
    <rect width="392" height="394" rx="10" fill="#f8fafc" stroke="#cbd5e1" stroke-width="1.5"/>
    <text x="16" y="26" class="pt">C. Flash / No-Flash Ambient Subtraction</text>

    <!-- Ideal RAW case -->
    <rect x="16" y="42" width="360" height="136" rx="8" fill="#ecfdf5" stroke="#6ee7b7"/>
    <text x="26" y="62" class="lbl" fill="#065f46">✓ Works ONLY in Locked-AE Linear RAW (Nixon et al. 2020):</text>
    <text x="26" y="84" class="eq">ρ_on  = τ · (L_ambient + L_flash)</text>
    <text x="26" y="102" class="eq">ρ_off = τ · L_ambient</text>
    <line x1="26" y1="110" x2="340" y2="110" stroke="#059669" stroke-width="1.2"/>
    <text x="26" y="128" class="eq" fill="#047857">ρ_on − ρ_off = τ · L_flash   (Ambient = 0!)</text>
    <text x="26" y="148" class="ps">Requires: identical τ &amp; ISO, zero motion, 45° angle,</text>
    <text x="26" y="164" class="ps">AND non-uniform flash beam correction (flat-field).</text>

    <!-- WebRTC / Auto-ISP failure case -->
    <rect x="16" y="192" width="360" height="186" rx="8" fill="#fef2f2" stroke="#fca5a5"/>
    <text x="26" y="212" class="lbl" fill="#991b1b">✗ Why It Breaks in Browser WebRTC / Standard JPEG:</text>
    <text x="26" y="234" class="eq">y_on  = f_CRF( τ₁ · (L_amb + L_flash) )</text>
    <text x="26" y="252" class="eq">y_off = f_CRF( τ₂ · L_amb )</text>
    <text x="26" y="274" class="eq" fill="#b91c1c">y_on − y_off ≠ f_CRF(L_flash) !</text>
    <text x="26" y="298" class="ps">1. Phone AE/AWB changes τ₁≠τ₂ when torch turns on.</text>
    <text x="26" y="316" class="ps">2. Nonlinear S-curve f_CRF destroys additivity.</text>
    <text x="26" y="334" class="ps">3. WebRTC lacks reliable raw Bayer + locked AE on iOS.</text>
    <text x="26" y="352" class="ps">4. Phone LEDs vary widely in CCT (4500–6500K) &amp; CRI.</text>
    <text x="26" y="370" class="ps" font-weight="700" fill="#0f172a">Verdict: Use Label Calibration first; torch only in dark!</text>
  </g>
</svg>`;
}

// ============================================================================
// FIGURE 6: Engineering Blueprint of the Adjacent LFA Calibration Label
// ============================================================================
function buildFig06() {
  const grays = [
    { R: "0.90", hex: "#e6e6e6", lbl: "W 90%" },
    { R: "0.72", hex: "#bababa", lbl: "72%" },
    { R: "0.52", hex: "#8c8c8c", lbl: "52%" },
    { R: "0.34", hex: "#626262", lbl: "34%" },
    { R: "0.18", hex: "#3c3c3c", lbl: "18%" },
    { R: "0.05", hex: "#171717", lbl: "K 5%" },
  ];
  const colors = [
    { name: "Mag", hex: "#c02678" },
    { name: "Pink", hex: "#e07ca9" },
    { name: "Red", hex: "#c8322b" },
    { name: "Grn", hex: "#2f8f4e" },
    { name: "Blu", hex: "#2d5ca8" },
    { name: "Yel", hex: "#d9b726" },
    { name: "Cyn", hex: "#2897b8" },
  ];

  // Build gray patches SVG (along top flank of strip window)
  let graySvg = "";
  grays.forEach((g, i) => {
    const x = 196 + i * 74;
    const txtColor = i >= 3 ? "#f8fafc" : "#0f172a";
    graySvg += `
      <rect x="${x}" y="148" width="66" height="44" rx="3" fill="${g.hex}" stroke="#475569" stroke-width="1"/>
      <text x="${x + 33}" y="174" text-anchor="middle" font-family="${MONO}" font-size="11" font-weight="700" fill="${txtColor}">${g.lbl}</text>`;
  });

  // Build chromatic swatches SVG (along bottom flank of strip window)
  let colorSvg = "";
  colors.forEach((c, i) => {
    const x = 196 + i * 63;
    const txtColor = c.name === "Yel" || c.name === "Pink" ? "#0f172a" : "#ffffff";
    colorSvg += `
      <rect x="${x}" y="316" width="56" height="44" rx="3" fill="${c.hex}" stroke="#475569" stroke-width="1"/>
      <text x="${x + 28}" y="342" text-anchor="middle" font-family="${FONT}" font-size="11" font-weight="700" fill="${txtColor}">${c.name}</text>`;
  });

  // ArUco-like fiducial helper
  function fiducial(x, y, id) {
    return `
    <g transform="translate(${x}, ${y})">
      <rect width="46" height="46" fill="#0f172a" rx="2"/>
      <rect x="6" y="6" width="34" height="34" fill="#ffffff"/>
      <rect x="10" y="10" width="12" height="12" fill="#0f172a"/>
      <rect x="24" y="10" width="12" height="12" fill="${id % 2 === 0 ? "#0f172a" : "#ffffff"}"/>
      <rect x="10" y="24" width="12" height="12" fill="${id < 2 ? "#ffffff" : "#0f172a"}"/>
      <rect x="24" y="24" width="12" height="12" fill="#0f172a"/>
    </g>`;
  }

  return `
<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 1240 560" width="1240" height="560">
  <defs>
    <style>
      .title { font: 700 19px ${FONT}; fill: #0f172a; }
      .sub { font: 400 13px ${FONT}; fill: #475569; }
      .ct { font: 700 12.5px ${FONT}; fill: #0f172a; }
      .cs { font: 400 11.5px ${FONT}; fill: #334155; }
      .dim { font: 700 11px ${MONO}; fill: #0369a1; }
      .lbl { font: 700 11px ${FONT}; fill: #475569; letter-spacing: 0.5px; }
    </style>
    <marker id="dot" viewBox="0 0 8 8" refX="4" refY="4" markerWidth="5" markerHeight="5">
      <circle cx="4" cy="4" r="3" fill="#0284c7"/>
    </marker>
  </defs>

  <rect width="1240" height="560" fill="#ffffff" rx="12"/>
  <rect width="1240" height="62" fill="#f8fafc" rx="12"/>
  <line x1="0" y1="62" x2="1240" y2="62" stroke="#e2e8f0" stroke-width="1.5"/>
  <text x="26" y="30" class="title">Figure 6. Proposed Adjacent LFA Calibration Label Blueprint (Matte Anti-Glare Substrate)</text>
  <text x="26" y="50" class="sub">Compact 56 mm × 26 mm die-cut sticker wrapping the cassette readout window — every element solves an orthogonal physical degree of freedom.</text>

  <!-- PHYSICAL CASSETTE OUTLINE -->
  <g transform="translate(40, 108)">
    <!-- Outer cassette body -->
    <rect x="0" y="0" width="760" height="310" rx="20" fill="#f1f5f9" stroke="#94a3b8" stroke-width="2"/>
    <text x="22" y="24" class="lbl">STANDARD LFA PLASTIC CASSETTE (70 mm × 28 mm)</text>

    <!-- Sample well on left -->
    <circle cx="62" cy="155" r="24" fill="#e2e8f0" stroke="#64748b" stroke-width="2"/>
    <circle cx="62" cy="155" r="14" fill="#cbd5e1"/>
    <text x="62" y="196" text-anchor="middle" font-family="${FONT}" font-size="11" font-weight="700" fill="#475569">Sample (S)</text>

    <!-- ADJACENT CALIBRATION LABEL STICKER (matte neutral gray surround ~50% to stabilize AE/LTM!) -->
    <rect x="114" y="22" width="626" height="266" rx="10" fill="#d4d4d8" stroke="#334155" stroke-width="2" stroke-dasharray="6,3"/>
    <text x="427" y="16" text-anchor="middle" class="dim">CALIBRATION LABEL (56 mm × 24 mm, Matte Neutral Surround R≈0.50)</text>

    <!-- 4 Corner Fiducials -->
    ${fiducial(128, 36, 0)}
    ${fiducial(680, 36, 1)}
    ${fiducial(128, 228, 2)}
    ${fiducial(680, 228, 3)}

    <!-- Top Row: 6-step Neutral Grayscale Reflectance Wedge -->
    <g transform="translate(0, -108)">
      ${graySvg}
    </g>

    <!-- Center Cutout: LFA Readout Window -->
    <rect x="196" y="106" width="440" height="82" rx="6" fill="#ffffff" stroke="#1e293b" stroke-width="2.5"/>
    <!-- Recessed shadow bevel -->
    <rect x="200" y="110" width="432" height="74" rx="4" fill="#fafafa" stroke="#e2e8f0" stroke-width="1"/>
    <!-- Test & Control Lines inside Nitrocellulose -->
    <rect x="334" y="112" width="16" height="70" fill="#e11d48" fill-opacity="0.58"/>
    <rect x="468" y="112" width="18" height="70" fill="#be123c" fill-opacity="0.92"/>
    <text x="342" y="101" text-anchor="middle" font-family="${FONT}" font-size="12" font-weight="800" fill="#be123c">T</text>
    <text x="477" y="101" text-anchor="middle" font-family="${FONT}" font-size="12" font-weight="800" fill="#881337">C</text>
    <text x="260" y="152" font-family="${FONT}" font-size="11" fill="#64748b">Nitrocellulose Window</text>
    <text x="530" y="152" font-family="${FONT}" font-size="11" fill="#64748b">Flow →</text>

    <!-- Right of Window: 5-deg Slanted-Edge MTF Target -->
    <g transform="translate(652, 106)">
      <rect width="74" height="44" fill="#ffffff" stroke="#334155" stroke-width="1.2"/>
      <polygon points="0,0 38,0 34,44 0,44" fill="#0f172a"/>
      <text x="37" y="57" text-anchor="middle" font-family="${MONO}" font-size="9.5" font-weight="700" fill="#0f172a">5° MTF</text>
    </g>

    <!-- Right of Window bottom: Matte vs Gloss Glare Witness -->
    <g transform="translate(652, 168)">
      <rect x="0" y="0" width="35" height="24" fill="#18181b" stroke="#334155"/>
      <rect x="39" y="0" width="35" height="24" fill="#18181b" stroke="#334155"/>
      <!-- Glossy highlight streak on right box -->
      <line x1="45" y1="22" x2="68" y2="2" stroke="#ffffff" stroke-width="3" stroke-opacity="0.65"/>
      <text x="17" y="36" text-anchor="middle" font-family="${FONT}" font-size="8.5" font-weight="700" fill="#1e293b">Matte</text>
      <text x="56" y="36" text-anchor="middle" font-family="${FONT}" font-size="8.5" font-weight="700" fill="#0369a1">Gloss</text>
    </g>

    <!-- Left of Window: Longitudinal White Reference Strip (measures L-to-R shading!) -->
    <rect x="132" y="106" width="42" height="82" rx="3" fill="#e6e6e6" stroke="#475569"/>
    <text x="153" y="150" text-anchor="middle" font-family="${FONT}" font-size="9.5" font-weight="700" fill="#334155" transform="rotate(-90 153 150)">Ref W 90%</text>

    <!-- Bottom Row: 7 Chromatic Matte Swatches -->
    <g transform="translate(0, -108)">
      ${colorSvg}
    </g>
  </g>

  <!-- RIGHT ENGINEERING CALLOUT PANEL -->
  <g transform="translate(824, 92)">
    <rect width="392" height="444" rx="10" fill="#f8fafc" stroke="#cbd5e1" stroke-width="1.5"/>
    <rect width="392" height="30" rx="10" fill="#0f172a"/>
    <text x="14" y="20" font-family="${FONT}" font-size="12" font-weight="700" fill="#ffffff">ORTHOGONAL DESIGN SPECIFICATION</text>

    <g transform="translate(16, 46)">
      <text x="0" y="14" class="ct">1. 4× Corner ArUco Fiducials</text>
      <text x="0" y="30" class="cs">Exact homography rectification (tilt/perspective) and</text>
      <text x="0" y="45" class="cs">true physical scale (px/mm ±0.5%) independent of zoom.</text>

      <text x="0" y="72" class="ct">2. 6-Step Matte Neutral Wedge (R = 0.05..0.90)</text>
      <text x="0" y="88" class="cs">Directly adjacent (&lt;4 mm) to strip so smartphone Local</text>
      <text x="0" y="103" class="cs">Tone Mapping matches. Monotone PCHIP solves f⁻¹_CRF,</text>
      <text x="0" y="118" class="cs">auto-exposure gain, and uniform veiling glare in 1 step.</text>

      <text x="0" y="145" class="ct">3. 7× Matte Chromatic Swatches (+ Optional Witness)</text>
      <text x="0" y="161" class="cs">Spectrophotometer-characterized under D65 (stored in</text>
      <text x="0" y="176" class="cs">lot metadata). Finlayson Root-Poly (3×6) removes CCM</text>
      <text x="0" y="191" class="cs">channel cross-talk, sensor SSF variance &amp; illuminant CCT.</text>

      <text x="0" y="218" class="ct">4. 5° Slanted-Edge MTF Target (ISO 12233)</text>
      <text x="0" y="234" class="cs">Measures true optical PSF σ_PSF(mm) every frame. Gates</text>
      <text x="0" y="249" class="cs">defocus (&lt;0.25 mm) before Jensen's inequality corrupts K/S.</text>

      <text x="0" y="276" class="ct">5. Matte vs. Gloss Black Glare Witness</text>
      <text x="0" y="292" class="cs">Identical black pigment, one half matte laminate, one half</text>
      <text x="0" y="307" class="cs">clear gloss. Spike in (Gloss − Matte) flags specular glare!</text>

      <text x="0" y="334" class="ct">6. Matte Neutral 50% Gray Background Surround</text>
      <text x="0" y="350" class="cs">Prevents phone AE from clipping the white nitrocellulose</text>
      <text x="0" y="365" class="cs">to 255 and avoids white-plastic glare halos around window.</text>
    </g>
  </g>

  <!-- BOTTOM NOTE -->
  <rect x="40" y="440" width="760" height="96" rx="10" fill="#fffbeb" stroke="#fcd34d" stroke-width="1.5"/>
  <text x="56" y="462" class="ct" fill="#92400e">Critical Printing &amp; Substrate Requirements (Lesson from Literature):</text>
  <text x="56" y="482" class="cs">• Use <tspan font-weight="700">matte, non-fluorescent (OBA-free)</tspan> paper/vinyl! Optical brighteners fluoresce under daylight UV, breaking white balance.</text>
  <text x="56" y="500" class="cs">• Measure each printed lot once with a portable spectrophotometer (e.g. X-Rite i1Pro) so exact R_patch(λ) &amp; D65 XYZ are known.</text>
  <text x="56" y="518" class="cs">• Optional <tspan font-weight="700">AuNP-matched witness swatch</tspan> (or lot-specific ink ratio) shrinks residual fluorescent metamerism from 3.6% → 2.2%.</text>
</svg>`;
}

// ============================================================================
// FIGURE 8: Two-Position Parallel OFF/ON Protocol & Clip-On Diffuser Designs
// ============================================================================
function buildFig08() {
  return `
<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 1280 560" width="1280" height="560">
  <defs>
    <style>
      .title { font: 700 19px ${FONT}; fill: #0f172a; }
      .sub { font: 400 13px ${FONT}; fill: #475569; }
      .pt { font: 700 13.5px ${FONT}; fill: #0f172a; }
      .ps { font: 400 11px ${FONT}; fill: #334155; }
      .eq { font: 600 10.8px ${MONO}; fill: #1e293b; }
      .lbl { font: 700 10.5px ${FONT}; fill: #1e293b; }
      .tag { font: 700 10px ${FONT}; fill: #ffffff; letter-spacing: 0.4px; }
    </style>
    <marker id="ar-r" viewBox="0 0 10 10" refX="8" refY="5" markerWidth="6" markerHeight="6" orient="auto">
      <path d="M 0 1 L 9 5 L 0 9 z" fill="#dc2626"/>
    </marker>
    <marker id="ar-g" viewBox="0 0 10 10" refX="8" refY="5" markerWidth="6" markerHeight="6" orient="auto">
      <path d="M 0 1 L 9 5 L 0 9 z" fill="#059669"/>
    </marker>
    <marker id="ar-y" viewBox="0 0 10 10" refX="8" refY="5" markerWidth="6" markerHeight="6" orient="auto">
      <path d="M 0 1 L 9 5 L 0 9 z" fill="#d97706"/>
    </marker>
    <marker id="ar-b" viewBox="0 0 10 10" refX="8" refY="5" markerWidth="6" markerHeight="6" orient="auto">
      <path d="M 0 1 L 9 5 L 0 9 z" fill="#2563eb"/>
    </marker>
  </defs>

  <rect width="1280" height="560" fill="#ffffff" rx="12"/>
  <rect width="1280" height="62" fill="#f8fafc" rx="12"/>
  <line x1="0" y1="62" x2="1280" y2="62" stroke="#e2e8f0" stroke-width="1.5"/>
  <text x="26" y="30" class="title">Figure 8. Zero-Tilt 2-Position OFF/ON Flash Protocol &amp; Clip-On Diffuser Optical Architectures</text>
  <text x="26" y="50" class="sub">Managing coaxial glare, bezel shadows, and ambient-vs-flash dominance η_flash without tilting the phone out of the focal plane.</text>

  <!-- PANEL A: TWO-POSITION PARALLEL OFF/ON ACQUISITION -->
  <g transform="translate(24, 82)">
    <rect width="400" height="454" rx="10" fill="#f8fafc" stroke="#cbd5e1" stroke-width="1.5"/>
    <rect width="400" height="28" rx="10" fill="#0369a1"/>
    <text x="12" y="18" class="tag">A. ZERO-TILT 2-POSITION PARALLEL OFF/ON (4 FRAMES)</text>

    <!-- Cross-section diagram -->
    <rect x="14" y="40" width="372" height="226" rx="8" fill="#ffffff" stroke="#e2e8f0"/>
    <!-- Table surface -->
    <line x1="26" y1="226" x2="374" y2="226" stroke="#64748b" stroke-width="2"/>
    <!-- Cassette + Strip centered at x=200 -->
    <rect x="158" y="212" width="84" height="14" rx="2" fill="#e2e8f0" stroke="#475569"/>
    <rect x="178" y="214" width="44" height="10" fill="#ffffff" stroke="#94a3b8"/>
    <rect x="196" y="214" width="8" height="10" fill="#dc2626"/>
    <text x="200" y="244" text-anchor="middle" class="lbl">LFA Strip (Cross-Section, Normal n̂ ↑)</text>

    <!-- Phone Position 1 (Left, -32 mm) -->
    <rect x="52" y="64" width="82" height="16" rx="4" fill="#1e293b"/>
    <circle cx="86" cy="72" r="4.5" fill="#38bdf8" stroke="#fff"/>
    <circle cx="100" cy="72" r="4" fill="#fde047" stroke="#ca8a04"/>
    <text x="93" y="56" text-anchor="middle" font-family="${FONT}" font-size="10" font-weight="700" fill="#0369a1">Pos 1 (r = −32 mm)</text>

    <!-- Phone Position 2 (Right, +32 mm, dashed) -->
    <rect x="266" y="64" width="82" height="16" rx="4" fill="#334155" fill-opacity="0.7" stroke="#0f172a" stroke-dasharray="3,2"/>
    <circle cx="300" cy="72" r="4.5" fill="#38bdf8" stroke="#fff"/>
    <circle cx="314" cy="72" r="4" fill="#fde047" stroke="#ca8a04"/>
    <text x="307" y="56" text-anchor="middle" font-family="${FONT}" font-size="10" font-weight="700" fill="#475569">Pos 2 (r = +32 mm)</text>

    <!-- Shift arrow -->
    <line x1="142" y1="72" x2="256" y2="72" stroke="#2563eb" stroke-width="1.8" stroke-dasharray="4,3" marker-end="url(#ar-b)"/>
    <text x="200" y="66" text-anchor="middle" font-family="${FONT}" font-size="9.5" font-weight="700" fill="#1d4ed8">Flat Shift (0° tilt)</text>

    <!-- Surface normal dashed line -->
    <line x1="200" y1="100" x2="200" y2="212" stroke="#94a3b8" stroke-dasharray="3,3"/>

    <!-- Pos 1 LED ray to strip -> specular bounces AWAY to right! -->
    <line x1="100" y1="80" x2="198" y2="213" stroke="#d97706" stroke-width="2" marker-end="url(#ar-y)"/>
    <line x1="202" y1="213" x2="294" y2="96" stroke="#dc2626" stroke-width="2" stroke-dasharray="5,3" marker-end="url(#ar-r)"/>
    <text x="294" y="138" font-family="${FONT}" font-size="9.5" font-weight="700" fill="#dc2626">Specular misses</text>
    <text x="294" y="150" font-family="${FONT}" font-size="9.5" fill="#991b1b">(2α ≈ 36° away!)</text>

    <!-- Diffuse body return to Pos 1 lens -->
    <line x1="196" y1="213" x2="88" y2="80" stroke="#059669" stroke-width="2" marker-end="url(#ar-g)"/>
    <text x="58" y="152" font-family="${FONT}" font-size="9.5" font-weight="700" fill="#047857">Diffuse K/S</text>
    <text x="58" y="164" font-family="${FONT}" font-size="9.5" fill="#065f46">α ≈ 18°</text>

    <!-- Specular hotspot marker on table directly under Pos 1 -->
    <ellipse cx="93" cy="226" rx="18" ry="4" fill="#fde047" stroke="#d97706"/>
    <text x="93" y="256" text-anchor="middle" font-family="${FONT}" font-size="9" fill="#92400e">Flash glare on table!</text>

    <!-- 2x2 Protocol Explanation -->
    <text x="16" y="286" class="pt">Automated 2 × 2 Matrix (No Tilt, Uniform Focus)</text>
    <text x="16" y="306" class="ps">At EACH flat position p₁ (−32mm) &amp; p₂ (+32mm), toggle</text>
    <text x="16" y="321" class="ps">Torch OFF → ON in ~150 ms (zero parallax per pair!):</text>
    <text x="16" y="343" class="eq">• p₁_off vs p₂_off → detects overhead room glare</text>
    <text x="16" y="361" class="eq">• p_on   vs p_off  → measures η_flash = 1 - L_off/L_on</text>
    <text x="16" y="379" class="eq">• p₁_on  vs p₂_on  → proves ΔR≈0 &amp; flips bezel shadows</text>
    <rect x="14" y="394" width="372" height="48" rx="6" fill="#e0f2fe" stroke="#7dd3fc"/>
    <text x="22" y="413" class="lbl" fill="#0369a1">Decision Rule on η_flash:</text>
    <text x="22" y="430" class="ps">&gt;0.90: use Torch ON pair | 0.15–0.90: subtract or OFF | &lt;0.15: OFF</text>
  </g>

  <!-- PANEL B: DESIGN A — POCKET OPEN-AIR DIFFUSER + CROSS-POLARIZER -->
  <g transform="translate(440, 82)">
    <rect width="400" height="454" rx="10" fill="#f8fafc" stroke="#cbd5e1" stroke-width="1.5"/>
    <rect width="400" height="28" rx="10" fill="#7c3aed"/>
    <text x="12" y="18" class="tag">B. DESIGN A: POCKET DIFFUSER + CROSS-POLARIZER CLIP</text>

    <rect x="14" y="40" width="372" height="226" rx="8" fill="#ffffff" stroke="#e2e8f0"/>
    <!-- Phone body at top -->
    <rect x="76" y="54" width="160" height="20" rx="5" fill="#1e293b"/>
    <circle cx="122" cy="64" r="6" fill="#38bdf8" stroke="#fff"/>
    <circle cx="152" cy="64" r="5" fill="#fde047" stroke="#ca8a04"/>
    <text x="108" y="49" font-family="${FONT}" font-size="9.5" font-weight="700" fill="#1e293b">Lens</text>
    <text x="146" y="49" font-family="${FONT}" font-size="9.5" font-weight="700" fill="#b45309">LED</text>

    <!-- Critical Matte-Black Baffle between lens and LED -->
    <rect x="135" y="74" width="6" height="32" fill="#0f172a"/>
    <text x="58" y="96" font-family="${FONT}" font-size="9" font-weight="700" fill="#0f172a">Black baffle</text>
    <text x="58" y="107" font-family="${FONT}" font-size="8.5" fill="#475569">(blocks flare!)</text>

    <!-- 90-deg Analyzer film over lens -->
    <rect x="110" y="76" width="24" height="6" fill="#2563eb" fill-opacity="0.7" stroke="#1d4ed8"/>
    <text x="72" y="84" font-family="${MONO}" font-size="8.5" font-weight="700" fill="#1d4ed8">Pol 90°</text>

    <!-- Off-axis acrylic light-pipe wing + frosted diffuser -->
    <path d="M 144 74 L 278 74 L 278 96 L 144 96 Z" fill="#fef3c7" stroke="#d97706" stroke-width="1.5"/>
    <line x1="144" y1="74" x2="278" y2="74" stroke="#64748b" stroke-width="3"/>
    <!-- Frosted bottom + 0-deg Polarizer film -->
    <rect x="194" y="96" width="84" height="6" fill="#7c3aed" fill-opacity="0.7" stroke="#5b21b6"/>
    <text x="284" y="88" font-family="${FONT}" font-size="9" font-weight="700" fill="#92400e">Light-pipe</text>
    <text x="284" y="102" font-family="${MONO}" font-size="8.5" font-weight="700" fill="#5b21b6">Frosted + Pol 0°</text>

    <!-- Internal guided ray -->
    <polyline points="152,74 176,90 212,78 242,96" fill="none" stroke="#d97706" stroke-width="1.6"/>

    <!-- LFA Strip below -->
    <rect x="86" y="218" width="160" height="14" rx="2" fill="#ffffff" stroke="#64748b"/>
    <rect x="158" y="218" width="16" height="14" fill="#dc2626"/>
    <text x="166" y="248" text-anchor="middle" class="lbl">LFA Strip + Adjacent Label</text>

    <!-- Polarized 0-deg incident rays from offset diffuser -->
    <line x1="236" y1="103" x2="168" y2="216" stroke="#7c3aed" stroke-width="2" marker-end="url(#ar-y)"/>
    <!-- Specular stays 0-deg -> BLOCKED by 90-deg analyzer! -->
    <line x1="168" y1="216" x2="124" y2="85" stroke="#dc2626" stroke-width="1.8" stroke-dasharray="4,3"/>
    <text x="122" y="144" font-family="${FONT}" font-size="9.5" font-weight="700" fill="#dc2626">0° Specular</text>
    <text x="122" y="156" font-family="${FONT}" font-size="9" fill="#991b1b">Blocked (&gt;99%)</text>
    <!-- Diffuse depolarized passes analyzer cleanly -->
    <line x1="164" y1="216" x2="120" y2="85" stroke="#059669" stroke-width="2" marker-end="url(#ar-g)"/>
    <text x="196" y="176" font-family="${FONT}" font-size="9.5" font-weight="700" fill="#047857">Depolarized</text>
    <text x="196" y="188" font-family="${FONT}" font-size="9" fill="#065f46">diffuse passes!</text>

    <!-- Ambient light arrows entering from sides (warning!) -->
    <line x1="352" y1="138" x2="254" y2="212" stroke="#f59e0b" stroke-width="2.2" stroke-dasharray="6,3" marker-end="url(#ar-y)"/>
    <text x="296" y="146" font-family="${FONT}" font-size="9.5" font-weight="700" fill="#b45309">Room/Sun</text>
    <text x="296" y="158" font-family="${FONT}" font-size="9" fill="#b45309">still enters!</text>

    <text x="16" y="286" class="pt">Pocket Clip-On Optical Specs</text>
    <text x="16" y="306" class="ps">• Channels LED 25–35 mm off-axis via opal PMMA wing.</text>
    <text x="16" y="323" class="ps">• Matte-black septum blocks direct LED-to-lens flare.</text>
    <text x="16" y="340" class="ps">• Optional crossed linear polarizers (0°/90°) kill &gt;99%</text>
    <text x="24" y="355" class="ps">of specular glare even on wet nitrocellulose &amp; plastic!</text>
    <rect x="14" y="370" width="372" height="72" rx="6" fill="#fef3c7" stroke="#f59e0b"/>
    <text x="22" y="389" class="lbl" fill="#92400e">⚠ Ambient Dominance Warning (Open-Air Clip):</text>
    <text x="22" y="406" class="ps">Diffuser + polarizers cut LED flux 3–10×! In bright rooms</text>
    <text x="22" y="421" class="ps">or sunlight, ambient swamps LED (η_flash ≪ 0.5). Always</text>
    <text x="22" y="436" class="ps">pair with the adjacent label + OFF/ON dominance check!</text>
  </g>

  <!-- PANEL C: DESIGN B — SHROUDED INTEGRATING-DOME HOOD -->
  <g transform="translate(856, 82)">
    <rect width="400" height="454" rx="10" fill="#f8fafc" stroke="#cbd5e1" stroke-width="1.5"/>
    <rect width="400" height="28" rx="10" fill="#047857"/>
    <text x="12" y="18" class="tag">C. DESIGN B: SHROUDED INTEGRATING-DOME HOOD (η = 1.0)</text>

    <rect x="14" y="40" width="372" height="226" rx="8" fill="#ffffff" stroke="#e2e8f0"/>
    <!-- Phone resting on top of hood -->
    <rect x="116" y="50" width="168" height="18" rx="4" fill="#1e293b"/>
    <circle cx="176" cy="59" r="5.5" fill="#38bdf8" stroke="#fff"/>
    <circle cx="212" cy="59" r="4.5" fill="#fde047" stroke="#ca8a04"/>

    <!-- Opaque matte-black outer hood + white curved integrating dome interior -->
    <path d="M 100 68 L 300 68 L 336 226 L 64 226 Z" fill="#1e293b"/>
    <!-- White matte interior dome cavity -->
    <path d="M 110 74 Q 200 72 290 74 L 322 222 L 78 222 Z" fill="#f8fafc" stroke="#cbd5e1" stroke-width="2"/>
    <!-- Lens cutout -->
    <rect x="166" y="68" width="20" height="10" fill="#ffffff"/>
    <!-- LED indirect-bounce cup / baffle blocking direct line to strip! -->
    <path d="M 200 92 L 228 92 L 224 84 L 204 84 Z" fill="#0f172a"/>
    <text x="234" y="96" font-family="${FONT}" font-size="9" font-weight="700" fill="#0f172a">Direct-ray baffle</text>

    <!-- LED light bounces sideways/up off matte white interior walls! -->
    <polyline points="212,68 212,82 268,96 292,146 212,212" fill="none" stroke="#d97706" stroke-width="1.7" marker-end="url(#ar-y)"/>
    <polyline points="212,68 206,82 140,98 106,154 188,212" fill="none" stroke="#d97706" stroke-width="1.7" marker-end="url(#ar-y)"/>
    <polyline points="212,68 218,82 284,116 200,212" fill="none" stroke="#f59e0b" stroke-width="1.4" stroke-dasharray="3,2"/>

    <!-- Diffuse return straight up to lens -->
    <line x1="196" y1="212" x2="176" y2="74" stroke="#059669" stroke-width="2.2" marker-end="url(#ar-g)"/>
    <text x="122" y="176" font-family="${FONT}" font-size="9.5" font-weight="700" fill="#047857">Uniform d/0°</text>
    <text x="122" y="188" font-family="${FONT}" font-size="9" fill="#065f46">hemisphere!</text>

    <!-- LFA Strip + Adjacent Label sitting inside base -->
    <rect x="118" y="212" width="164" height="12" rx="2" fill="#e2e8f0" stroke="#475569"/>
    <rect x="148" y="213" width="104" height="10" fill="#ffffff" stroke="#94a3b8"/>
    <rect x="192" y="213" width="12" height="10" fill="#dc2626"/>
    <text x="200" y="246" text-anchor="middle" class="lbl">Cassette + Label Inside Dark Hood (z ≈ 85 mm)</text>

    <!-- Blocked sunlight arrows outside -->
    <line x1="28" y1="116" x2="82" y2="142" stroke="#dc2626" stroke-width="2" marker-end="url(#ar-r)"/>
    <text x="22" y="106" font-family="${FONT}" font-size="9" font-weight="700" fill="#b91c1c">Sun / Room</text>
    <text x="22" y="156" font-family="${FONT}" font-size="9" font-weight="700" fill="#b91c1c">100% blocked</text>

    <text x="16" y="286" class="pt">Gold-Standard Universal Hood (Any Phone)</text>
    <text x="16" y="306" class="ps">• Matte-black outer skirt blocks 100% ambient (η = 1.00).</text>
    <text x="16" y="323" class="ps">• Direct-ray baffle under LED forces bounce off matte-white</text>
    <text x="24" y="338" class="ps">dome walls → spectrophotometer-grade d/0° diffuse light.</text>
    <text x="16" y="355" class="ps">• Fixed z ≈ 85 mm locks focus, ppm scale, &amp; zero shake.</text>
    <rect x="14" y="370" width="372" height="72" rx="6" fill="#d1fae5" stroke="#10b981"/>
    <text x="22" y="389" class="lbl" fill="#065f46">✓ Why You STILL Keep the Adjacent Label Inside:</text>
    <text x="22" y="406" class="ps">Different phone models have different LED CCT/CRI, Bayer</text>
    <text x="22" y="421" class="ps">SSFs, CCMs, and S-curves. Hood + Label turns ANY phone</text>
    <text x="22" y="436" class="ps">into a repeatable laboratory reflectometer (~1–2% CV)!</text>
  </g>
</svg>`;
}

// ============================================================================
// FIGURE 9: Simplified 2-Ink "Smart Fiducial" Label (1-Pass Dead-Matte Print)
// ============================================================================
function buildFig09() {
  // 2x2 Smart Fiducial Quad (each quadrant 3.5x3.5 mm -> 44x44 px visual)
  // Top row: K 5% + W 90% separated by a 5-deg slanted MTF edge
  // Bottom-Left: Mid-Gray CRF knot (72%, 52%, 34%, 18%)
  // Bottom-Right: 3 Crimson-Red steps (Light, Mid, Dark) + BR achromatic Gray 52% (orientation ID!)
  function smartQuad(x, y, cfg) {
    const s = 44;
    return `
    <g transform="translate(${x}, ${y})">
      <!-- Tight outer black border directly hugging the 4 sub-squares (zero 90% white halo) -->
      <rect x="0" y="0" width="${2*s}" height="${s}" fill="#e6e6e6"/>
      <polygon points="0,0 ${s+2},0 ${s-2},${s} 0,${s}" fill="#171717"/>
      <text x="19" y="26" text-anchor="middle" font-family="${MONO}" font-size="10" font-weight="700" fill="#f8fafc">K 5%</text>
      <text x="${s+22}" y="26" text-anchor="middle" font-family="${MONO}" font-size="10" font-weight="700" fill="#0f172a">W 90%</text>
      <rect x="0" y="${s}" width="${s}" height="${s}" fill="${cfg.grayHex}" stroke="#475569" stroke-width="0.6"/>
      <text x="${s/2}" y="${s+26}" text-anchor="middle" font-family="${MONO}" font-size="10" font-weight="700" fill="${cfg.grayTxt}">${cfg.grayLbl}</text>
      <rect x="${s}" y="${s}" width="${s}" height="${s}" fill="${cfg.colHex}" stroke="#475569" stroke-width="0.6"/>
      <text x="${s+s/2}" y="${s+26}" text-anchor="middle" font-family="${FONT}" font-size="10" font-weight="700" fill="${cfg.colTxt}">${cfg.colName}</text>
      <rect x="0" y="0" width="${2*s}" height="${2*s}" fill="none" stroke="#111111" stroke-width="2.0"/>
      <circle cx="${s}" cy="${s}" r="3.2" fill="#0ea5e9" stroke="#ffffff" stroke-width="1.2"/>
      <text x="${s}" y="${cfg.lblAbove ? -8 : 2*s+15}" text-anchor="middle" font-family="${MONO}" font-size="9.5" font-weight="700" fill="#0369a1">${cfg.cornerLbl}</text>
    </g>`;
  }

  return `
<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 1240 550" width="1240" height="550">
  <defs>
    <style>
      .title { font: 700 19px ${FONT}; fill: #0f172a; }
      .sub { font: 400 13px ${FONT}; fill: #475569; }
      .ct { font: 700 12.5px ${FONT}; fill: #0f172a; }
      .cs { font: 400 11.3px ${FONT}; fill: #334155; }
      .dim { font: 700 11px ${MONO}; fill: #0369a1; }
      .lbl { font: 700 11px ${FONT}; fill: #475569; letter-spacing: 0.5px; }
      .badge { font: 700 11px ${FONT}; fill: #065f46; }
    </style>
  </defs>

  <rect width="1240" height="550" fill="#ffffff" rx="12"/>
  <rect width="1240" height="62" fill="#f8fafc" rx="12"/>
  <line x1="0" y1="62" x2="1240" y2="62" stroke="#e2e8f0" stroke-width="1.5"/>
  <text x="26" y="30" class="title">Figure 9. Simplified 2-Ink "Smart Fiducial" Label — NanoAct™ Red Edition (1-Pass Dead-Matte)</text>
  <text x="26" y="50" class="sub">No Green/Blue inks, no spot-gloss varnish, zero clutter outside 4 corners — leverages wet NC vs. dry matte label for glare &amp; hydration sensing.</text>

  <!-- PHYSICAL CASSETTE + 2-INK MINIMALIST LABEL -->
  <g transform="translate(40, 102)">
    <rect x="0" y="0" width="760" height="310" rx="20" fill="#f1f5f9" stroke="#94a3b8" stroke-width="2"/>
    <text x="22" y="24" class="lbl">STANDARD LFA CASSETTE (70 mm × 28 mm)</text>

    <circle cx="62" cy="155" r="24" fill="#e2e8f0" stroke="#64748b" stroke-width="2"/>
    <circle cx="62" cy="155" r="14" fill="#cbd5e1"/>
    <text x="62" y="196" text-anchor="middle" font-family="${FONT}" font-size="11" font-weight="700" fill="#475569">Sample (S)</text>

    <!-- Sleek Matte 50% Neutral Gray Label Surround -->
    <rect x="114" y="22" width="626" height="266" rx="12" fill="#d4d4d8" stroke="#334155" stroke-width="2"/>
    <text x="427" y="15" text-anchor="middle" class="dim">2-INK SMART FIDUCIAL LABEL (56 mm × 24 mm, 1-Pass OBA-Free Dead-Matte)</text>

    <text x="427" y="72" text-anchor="middle" font-family="${FONT}" font-size="14" font-weight="700" fill="#334155" letter-spacing="1.2">NANOACT RED LFA • LOT #01</text>
    <text x="427" y="90" text-anchor="middle" font-family="${FONT}" font-size="10.5" fill="#475569">Neutral Grayscale + 3 Crimson Steps (No Green/Blue, No Spot Gloss)</text>

    <!-- Center Cutout: LFA Readout Window -->
    <rect x="234" y="114" width="386" height="82" rx="6" fill="#ffffff" stroke="#1e293b" stroke-width="2.5"/>
    <rect x="238" y="118" width="378" height="74" rx="4" fill="#fafafa" stroke="#e2e8f0" stroke-width="1"/>
    <rect x="352" y="120" width="16" height="70" fill="#dc2626" fill-opacity="0.65"/>
    <rect x="478" y="120" width="18" height="70" fill="#b91c1c" fill-opacity="0.95"/>
    <text x="360" y="110" text-anchor="middle" font-family="${FONT}" font-size="12" font-weight="800" fill="#b91c1c">T</text>
    <text x="487" y="110" text-anchor="middle" font-family="${FONT}" font-size="12" font-weight="800" fill="#7f1d1d">C</text>
    <text x="274" y="158" font-family="${FONT}" font-size="10.5" fill="#64748b">NanoAct Red</text>
    <text x="530" y="158" font-family="${FONT}" font-size="10.5" fill="#64748b">Flow →</text>

    <text x="427" y="236" text-anchor="middle" font-family="${MONO}" font-size="10.2" fill="#334155">3 Red corners + 1 Achromatic corner (BR) = unambiguous 4-way orientation</text>
    <text x="427" y="256" text-anchor="middle" font-family="${FONT}" font-size="10.5" font-weight="700" fill="#065f46">NanoAct Red RMSE (45 contexts): 1.9–3.8% (printed) | 2.1–2.8% (matched red)</text>

    <!-- 4 SMART CORNER QUADS: 3 Crimson Red Steps + 1 Achromatic (BR) -->
    ${smartQuad(130, 40, { colName: "Red L", colHex: "#e67c73", colTxt: "#0f172a", grayLbl: "72%", grayHex: "#bababa", grayTxt: "#0f172a", cornerLbl: "TL: K/W + 72% + Red-L", lblAbove: true })}
    ${smartQuad(636, 40, { colName: "Red M", colHex: "#d13b32", colTxt: "#ffffff", grayLbl: "52%", grayHex: "#8c8c8c", grayTxt: "#0f172a", cornerLbl: "TR: K/W + 52% + Red-M", lblAbove: true })}
    ${smartQuad(130, 184, { colName: "Red D", colHex: "#961c1c", colTxt: "#ffffff", grayLbl: "34%", grayHex: "#626262", grayTxt: "#f8fafc", cornerLbl: "BL: K/W + 34% + Red-D", lblAbove: false })}
    ${smartQuad(636, 184, { colName: "52%*", colHex: "#8c8c8c", colTxt: "#0f172a", grayLbl: "18%", grayHex: "#3c3c3c", grayTxt: "#f8fafc", cornerLbl: "BR: K/W + 18% + 52%*", lblAbove: false })}
  </g>

  <!-- RIGHT CALLOUT PANEL -->
  <g transform="translate(824, 92)">
    <rect width="392" height="436" rx="10" fill="#f8fafc" stroke="#cbd5e1" stroke-width="1.5"/>
    <rect width="392" height="30" rx="10" fill="#0f172a"/>
    <text x="14" y="20" font-family="${FONT}" font-size="12" font-weight="700" fill="#ffffff">2-INK + WET-NC METROLOGY ADVANTAGES</text>

    <g transform="translate(16, 46)">
      <text x="0" y="14" class="ct">1. Why Dropping Green &amp; Blue Improves Accuracy</text>
      <text x="0" y="30" class="cs">NanoAct Red lies on a 1D White → Crimson manifold.</text>
      <text x="0" y="45" class="cs">Local Root-Poly calibration along 3 Red steps cuts</text>
      <text x="0" y="60" class="cs">error nearly in half vs. full RGB (1.9–3.2% RMSE!).</text>

      <text x="0" y="86" class="ct">2. Zero Spot-Gloss Needed: Wet NC vs. Dry Label!</text>
      <text x="0" y="102" class="cs">The dead-matte label is strictly diffuse, whereas wet</text>
      <text x="0" y="117" class="cs">NC (water n=1.33) has lower diffuse R (0.78–0.85)</text>
      <text x="0" y="132" class="cs">AND higher specular gloss. Comparing strip vs. label:</text>
      <text x="0" y="149" class="cs">• <tspan font-weight="700" fill="#0369a1">Wetness:</tspan> R_NC / R_W90 &lt; 0.93 flags wet scattering!</text>
      <text x="0" y="165" class="cs">• <tspan font-weight="700" fill="#b91c1c">Glare spike:</tspan> R_NC / R_W90 &gt; 1.04 or live frame-to-</text>
      <text x="8" y="180" class="cs">frame shimmer on NC (while matte label stays flat!).</text>

      <text x="0" y="206" class="ct">3. Built-In 4-Corner MTF, Shading &amp; LTM Check</text>
      <text x="0" y="222" class="cs">5° slanted K/W edge at all 4 corners detects defocus</text>
      <text x="0" y="237" class="cs">and lens tilt; duplicate 52%* (TR &amp; BR) checks LTM.</text>

      <text x="0" y="263" class="ct">4. Unambiguous Orientation (No QR Clutter)</text>
      <text x="0" y="279" class="cs">3 red corners (L→M→D) + 1 gray corner (BR) uniquely</text>
      <text x="0" y="294" class="cs">identifies all 4 rotations and mirror flips instantly.</text>

      <text x="0" y="320" class="ct">5. Printable Tomorrow on Any Matte Inkjet</text>
      <text x="0" y="336" class="cs">1-pass OBA-free matte paper; includes 12 mm spectro</text>
      <text x="0" y="351" class="cs">swatches on the 1:1 printable test sheet!</text>
    </g>
  </g>

  <!-- BOTTOM SUMMARY BAR -->
  <rect x="40" y="434" width="760" height="94" rx="10" fill="#ecfdf5" stroke="#10b981" stroke-width="1.5"/>
  <text x="56" y="455" class="badge">Live Wet-NC vs. Matte-Label Glare &amp; Hydration Gate (Zero Hardware Gloss Patch Required):</text>
  <text x="56" y="475" class="cs">• <tspan font-weight="700">Hydration state:</tspan> Calibrated blank NC reflectance R_NC,bg vs. dry label W 90% directly tracks drying (0.80 wet → 0.92 dry).</text>
  <text x="56" y="493" class="cs">• <tspan font-weight="700">Single-frame glare:</tspan> Localized NC reflectance &gt;1.04× dry ceiling, or K 5% corner asymmetry, or line chroma desaturation.</text>
  <text x="56" y="511" class="cs">• <tspan font-weight="700">Live-video shimmer:</tspan> Across 30 FPS rolling frames, slight hand jitter makes wet-NC specular glare flicker while matte W/K stays flat!</text>
</svg>`;
}

// ============================================================================
// FIGURE 10: Parameterized Sticker Dimensions (L / W / Square / Offset),
//            4-Square Viewfinder Guide, and Flow Flip 0-9 Visual Score Card
// ============================================================================
function buildFig10() {
  const scLevels = [
    { s: 0, hex: "#ffffff", dg: 0.0000 },
    { s: 1, hex: "#fcf7fb", dg: 0.0699 },
    { s: 2, hex: "#f9f3f6", dg: 0.1037 },
    { s: 3, hex: "#f6edef", dg: 0.1531 },
    { s: 4, hex: "#f4e7eb", dg: 0.2009 },
    { s: 5, hex: "#edd3da", dg: 0.3486 },
    { s: 6, hex: "#deafbf", dg: 0.5713 },
    { s: 7, hex: "#cd7f99", dg: 0.7878 },
    { s: 8, hex: "#ba3664", dg: 0.9631 },
    { s: 9, hex: "#ae1d3c", dg: 0.9877 }
  ];

  // Plot geometry for Panel C (Visual Score Card PCHIP curve)
  const px0 = 60, py0 = 244, pw = 360, ph = 164;
  const xMap = (dg) => (px0 + dg * pw).toFixed(1);
  const yMap = (sc) => (py0 - (sc / 9.0) * ph).toFixed(1);
  const polyPts = scLevels.map(d => `${xMap(d.dg)},${yMap(d.s)}`).join(" ");
  const dotsSvg = scLevels.map(d => `
    <circle cx="${xMap(d.dg)}" cy="${yMap(d.s)}" r="4.8" fill="${d.hex}" stroke="#0f172a" stroke-width="1.3"/>
    <text x="${Number(xMap(d.dg)) + (d.s <= 4 ? 8 : (d.s === 9 ? -14 : -12))}" y="${Number(yMap(d.s)) + (d.s <= 4 ? 10 : (d.s === 9 ? -8 : -7))}" font-family="${MONO}" font-size="9" font-weight="700" fill="#334155">${d.s}</text>
  `).join("");

  // Swatch strip along top of Panel C
  const swatchStrip = scLevels.map((d, i) => `
    <rect x="${56 + i * 37}" y="34" width="33" height="14" rx="2" fill="${d.hex}" stroke="#475569" stroke-width="0.9"/>
    <text x="${72.5 + i * 37}" y="29" text-anchor="middle" font-family="${MONO}" font-size="9" font-weight="700" fill="#334155">${d.s}</text>
  `).join("");

  // Helper: tight-border mini fiducial quad for Panel A (outer side = sqPx)
  function miniQuad(cx, cy, sqPx, grayHex, colHex, tag) {
    const hs = sqPx / 2;
    const x0 = cx - hs, y0 = cy - hs;
    return `
      <g>
        <rect x="${x0}" y="${y0}" width="${sqPx}" height="${hs}" fill="#ececec"/>
        <polygon points="${x0},${y0} ${cx + 2},${y0} ${cx - 2},${cy} ${x0},${cy}" fill="#141414"/>
        <rect x="${x0}" y="${cy}" width="${hs}" height="${hs}" fill="${grayHex}"/>
        <rect x="${cx}" y="${cy}" width="${hs}" height="${hs}" fill="${colHex}"/>
        <rect x="${x0}" y="${y0}" width="${sqPx}" height="${sqPx}" fill="none" stroke="#111111" stroke-width="2.0"/>
        <circle cx="${cx}" cy="${cy}" r="3.2" fill="#0284c7" stroke="#ffffff" stroke-width="1.2"/>
        <text x="${cx}" y="${y0 - 6}" text-anchor="middle" font-family="${MONO}" font-size="9.5" font-weight="700" fill="#0f172a">${tag}</text>
      </g>`;
  }

  return `
<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 1280 650" width="1280" height="650">
  <defs>
    <style>
      .title { font: 700 19px ${FONT}; fill: #0f172a; }
      .sub { font: 400 13px ${FONT}; fill: #475569; }
      .pt { font: 700 13.5px ${FONT}; fill: #0f172a; }
      .lbl { font: 700 11px ${FONT}; fill: #334155; }
      .mono { font: 700 11px ${MONO}; fill: #0369a1; }
      .monor { font: 700 11px ${MONO}; fill: #b91c1c; }
      .monog { font: 700 10.5px ${MONO}; fill: #047857; }
      .ps { font: 400 11px ${FONT}; fill: #475569; }
    </style>
    <marker id="dArr" viewBox="0 0 10 10" refX="8" refY="5" markerWidth="6" markerHeight="6" orient="auto-start-reverse">
      <path d="M 0 1 L 9 5 L 0 9 z" fill="#0369a1"/>
    </marker>
    <marker id="rArr" viewBox="0 0 10 10" refX="8" refY="5" markerWidth="6" markerHeight="6" orient="auto-start-reverse">
      <path d="M 0 1 L 9 5 L 0 9 z" fill="#b91c1c"/>
    </marker>
    <marker id="gArr" viewBox="0 0 10 10" refX="8" refY="5" markerWidth="6" markerHeight="6" orient="auto-start-reverse">
      <path d="M 0 1 L 9 5 L 0 9 z" fill="#047857"/>
    </marker>
  </defs>

  <rect width="1280" height="650" fill="#ffffff" rx="12"/>
  <rect width="1280" height="62" fill="#f8fafc" rx="12"/>
  <line x1="0" y1="62" x2="1280" y2="62" stroke="#e2e8f0" stroke-width="1.5"/>
  <text x="26" y="30" class="title">Figure 10. Custom Sticker Dimensions (L / W / Square / Offset), 4-Square Guide &amp; Visual Score Card</text>
  <text x="26" y="50" class="sub">Strip-referenced geometry parameters for arbitrary cassettes, tight black borders (zero white halo), 4-square live guide, and Flow Flip 0–9 translation.</text>

  <!-- PANEL A: DIMENSIONED ENGINEERING DRAWING -->
  <g transform="translate(24, 80)">
    <rect width="748" height="548" rx="10" fill="#f8fafc" stroke="#cbd5e1" stroke-width="1.5"/>
    <text x="18" y="26" class="pt">A. Strip-Referenced Fiducial Sticker Dimensions (All JSON Keys in mm)</text>
    <text x="18" y="44" class="ps">Length (+L) runs along the strip flow axis toward Control (C); Width (+W) runs perpendicular across the strip.</text>

    <!-- Cassette & Strip Drawing Area -->
    <g transform="translate(36, 70)">
      <!-- Cassette housing -->
      <rect x="0" y="38" width="626" height="252" rx="16" fill="#e2e8f0" stroke="#94a3b8" stroke-width="1.8"/>
      <!-- Strip window (slightly shifted left/up from fiducial grid to illustrate non-zero offset_l / offset_w!) -->
      <rect x="136" y="128" width="290" height="56" rx="4" fill="#ffffff" stroke="#047857" stroke-width="2.2"/>
      <!-- Strip centerline axes -->
      <line x1="112" y1="156" x2="462" y2="156" stroke="#047857" stroke-width="1.2" stroke-dasharray="5,3"/>
      <line x1="281" y1="112" x2="281" y2="200" stroke="#047857" stroke-width="1.2" stroke-dasharray="5,3"/>
      <circle cx="281" cy="156" r="4" fill="#047857"/>
      <text x="128" y="120" class="monog">Strip Center (0, 0)</text>
      <!-- Test and Control lines -->
      <rect x="234" y="131" width="12" height="50" fill="#e11d48" fill-opacity="0.55"/>
      <rect x="334" y="131" width="14" height="50" fill="#be123c"/>
      <text x="240" y="146" text-anchor="middle" font-family="${FONT}" font-size="11" font-weight="800" fill="#ffffff">T</text>
      <text x="341" y="146" text-anchor="middle" font-family="${FONT}" font-size="11" font-weight="800" fill="#ffffff">C</text>
      <text x="392" y="152" font-family="${FONT}" font-size="10.5" font-weight="700" fill="#047857">+L (Flow →)</text>

      <!-- Fiducial Grid Rectangle (center at 313, 172 -> offset_l > 0, offset_w > 0) -->
      <rect x="76" y="92" width="474" height="160" fill="none" stroke="#0369a1" stroke-width="1.4" stroke-dasharray="6,4"/>
      <circle cx="313" cy="172" r="4" fill="#0369a1"/>
      <text x="313" y="224" text-anchor="middle" class="mono">Grid Center (offset_l, offset_w)</text>
      <!-- Offset L & W callouts -->
      <line x1="281" y1="156" x2="313" y2="156" stroke="#047857" stroke-width="1.8" marker-start="url(#gArr)" marker-end="url(#gArr)"/>
      <line x1="313" y1="156" x2="313" y2="172" stroke="#047857" stroke-width="1.8"/>
      <text x="297" y="147" text-anchor="middle" font-family="${MONO}" font-size="9" font-weight="700" fill="#047857">ΔL</text>
      <text x="328" y="168" font-family="${MONO}" font-size="9" font-weight="700" fill="#047857">ΔW</text>

      <!-- 4 Tight-Border Fiducial Squares (centers: (76,92), (550,92), (76,252), (550,252)) -->
      ${miniQuad(76,  92,  52, "#bababa", "#e67c73", "TL (72%, Red-L)")}
      ${miniQuad(550, 92,  52, "#8c8c8c", "#d13b32", "TR (52%, Red-M)")}
      ${miniQuad(76,  252, 52, "#626262", "#961c1c", "BL (34%, Red-D)")}
      ${miniQuad(550, 252, 52, "#3c3c3c", "#8c8c8c", "BR (18%, 52%*)")}

      <!-- DIMENSION: fiducial_rect_l_mm (Center-to-Center along Length) -->
      <line x1="76" y1="92" x2="76" y2="12" stroke="#0369a1" stroke-width="1" stroke-dasharray="3,2"/>
      <line x1="550" y1="92" x2="550" y2="12" stroke="#0369a1" stroke-width="1" stroke-dasharray="3,2"/>
      <line x1="80" y1="16" x2="546" y2="16" stroke="#0369a1" stroke-width="2" marker-start="url(#dArr)" marker-end="url(#dArr)"/>
      <rect x="200" y="3" width="226" height="22" rx="4" fill="#e0f2fe" stroke="#0284c7"/>
      <text x="313" y="18" text-anchor="middle" class="mono">fiducial_rect_l_mm (center-to-center L)</text>

      <!-- DIMENSION: fiducial_rect_w_mm (Center-to-Center across Width) -->
      <line x1="550" y1="92" x2="660" y2="92" stroke="#0369a1" stroke-width="1" stroke-dasharray="3,2"/>
      <line x1="550" y1="252" x2="660" y2="252" stroke="#0369a1" stroke-width="1" stroke-dasharray="3,2"/>
      <line x1="652" y1="96" x2="652" y2="248" stroke="#0369a1" stroke-width="2" marker-start="url(#dArr)" marker-end="url(#dArr)"/>
      <g transform="translate(668, 172) rotate(-90)">
        <rect x="-86" y="-12" width="172" height="20" rx="4" fill="#e0f2fe" stroke="#0284c7"/>
        <text x="0" y="2" text-anchor="middle" class="mono">fiducial_rect_w_mm (W)</text>
      </g>
    </g>

    <!-- ZOOMED DETAIL OF ONE TIGHT-BORDER FIDUCIAL SQUARE -->
    <g transform="translate(24, 384)">
      <rect width="700" height="148" rx="8" fill="#ffffff" stroke="#cbd5e1" stroke-width="1.3"/>
      <text x="14" y="22" class="lbl">Detail: Single Fiducial Square (Tight Black Border — No 90% Outer White Border Required)</text>

      <!-- Zoomed 88x88 px square -->
      <g transform="translate(52, 42)">
        <rect x="0" y="0" width="88" height="44" fill="#ececec"/>
        <polygon points="0,0 46,0 42,44 0,44" fill="#141414"/>
        <rect x="0" y="44" width="44" height="44" fill="#bababa"/>
        <rect x="44" y="44" width="44" height="44" fill="#d13b32"/>
        <!-- Inner 24% eroded sample boxes (dashed green) -->
        <rect x="10" y="10" width="22" height="24" fill="none" stroke="#10b981" stroke-width="1.2" stroke-dasharray="2,2"/>
        <rect x="54" y="10" width="24" height="24" fill="none" stroke="#10b981" stroke-width="1.2" stroke-dasharray="2,2"/>
        <rect x="10" y="54" width="24" height="24" fill="none" stroke="#10b981" stroke-width="1.2" stroke-dasharray="2,2"/>
        <rect x="54" y="54" width="24" height="24" fill="none" stroke="#10b981" stroke-width="1.2" stroke-dasharray="2,2"/>
        <!-- Tight outer black border -->
        <rect x="0" y="0" width="88" height="88" fill="none" stroke="#111111" stroke-width="2.6"/>
        <circle cx="44" cy="44" r="3.5" fill="#0284c7" stroke="#ffffff" stroke-width="1.2"/>
        <text x="21" y="25" text-anchor="middle" font-family="${MONO}" font-size="9" font-weight="700" fill="#ffffff">K</text>
        <text x="66" y="25" text-anchor="middle" font-family="${MONO}" font-size="9" font-weight="700" fill="#0f172a">W</text>
        <text x="22" y="70" text-anchor="middle" font-family="${MONO}" font-size="9" font-weight="700" fill="#0f172a">Gray</text>
        <text x="66" y="70" text-anchor="middle" font-family="${MONO}" font-size="9" font-weight="700" fill="#ffffff">Red</text>

        <!-- Outer square_mm dimension -->
        <line x1="0" y1="98" x2="88" y2="98" stroke="#b91c1c" stroke-width="1.8" marker-start="url(#rArr)" marker-end="url(#rArr)"/>
        <text x="44" y="112" text-anchor="middle" class="monor">fiducial_square_mm</text>

        <!-- Half sub-square dimension on left -->
        <line x1="-12" y1="0" x2="-12" y2="44" stroke="#0369a1" stroke-width="1.5" marker-start="url(#dArr)" marker-end="url(#dArr)"/>
        <text x="-18" y="25" text-anchor="end" font-family="${MONO}" font-size="9" font-weight="700" fill="#0369a1">sq/2</text>
      </g>

      <!-- Parameter Summary Text -->
      <g transform="translate(190, 44)">
        <text x="0" y="14" class="ps">• <tspan class="monor">fiducial_square_mm</tspan> (e.g., 3.0–7.0 mm): outer side length of the whole 2×2 square.</text>
        <text x="10" y="30" class="ps">Each of the 4 sub-squares is automatically <tspan font-weight="700">square_mm / 2</tspan>; green dashed boxes</text>
        <text x="10" y="45" class="ps">show the 24%-eroded median sample regions that stay well clear of the tight black border.</text>
        <text x="0" y="66" class="ps">• <tspan class="mono">fiducial_rect_l_mm</tspan> &amp; <tspan class="mono">fiducial_rect_w_mm</tspan>: center-to-center spacing along strip</text>
        <text x="10" y="81" class="ps"><tspan font-weight="700">Length</tspan> (flow axis) and across strip <tspan font-weight="700">Width</tspan> (X-junction to X-junction).</text>
        <text x="0" y="100" class="ps">• <tspan class="monog">fiducial_offset_l_mm</tspan> / <tspan class="monog">offset_w_mm</tspan> (default 0): optional shift if window isn't centered.</text>
      </g>
    </g>
  </g>

  <!-- PANEL B: 4-SQUARE LIVE VIEWFINDER OVERLAY (REPLACES CONTROL TICK GUIDE) -->
  <g transform="translate(790, 80)">
    <rect width="466" height="240" rx="10" fill="#0f172a" stroke="#334155" stroke-width="1.5"/>
    <text x="16" y="25" font-family="${FONT}" font-size="13" font-weight="700" fill="#f8fafc">B. Live Viewfinder: 4 Fiducial Guide Squares</text>
    <text x="16" y="42" font-family="${FONT}" font-size="10.8" fill="#94a3b8">Replaces the Control tick-mark guide in smart_fiducial mode</text>

    <!-- Mock phone viewfinder -->
    <g transform="translate(30, 56)">
      <rect x="0" y="0" width="406" height="148" rx="8" fill="#1e293b" stroke="#475569" stroke-width="1.2"/>
      <!-- Subtle strip zone outline inside the 4 fiducials -->
      <rect x="114" y="54" width="178" height="40" rx="3" fill="none" stroke="#94a3b8" stroke-opacity="0.65" stroke-width="1.5" stroke-dasharray="4,3"/>
      <text x="203" y="78" text-anchor="middle" font-family="${FONT}" font-size="10.5" fill="#94a3b8">Auto Strip &amp; C/T Registration Inside</text>
      <!-- 4 Fiducial Guide Squares: TL/TR/BL red dashed, BR cyan/blue dashed -->
      <rect x="44"  y="22" width="38" height="38" fill="none" stroke="#ef4444" stroke-width="2.2" stroke-dasharray="5,3"/>
      <text x="63"  y="16" text-anchor="middle" font-family="${MONO}" font-size="9.5" font-weight="700" fill="#fca5a5">TL (Red)</text>
      <rect x="324" y="22" width="38" height="38" fill="none" stroke="#ef4444" stroke-width="2.2" stroke-dasharray="5,3"/>
      <text x="343" y="16" text-anchor="middle" font-family="${MONO}" font-size="9.5" font-weight="700" fill="#fca5a5">TR (Red)</text>
      <rect x="44"  y="90" width="38" height="38" fill="none" stroke="#ef4444" stroke-width="2.2" stroke-dasharray="5,3"/>
      <text x="63"  y="141" text-anchor="middle" font-family="${MONO}" font-size="9.5" font-weight="700" fill="#fca5a5">BL (Red)</text>
      <rect x="324" y="90" width="38" height="38" fill="none" stroke="#38bdf8" stroke-width="2.4" stroke-dasharray="5,3"/>
      <text x="343" y="141" text-anchor="middle" font-family="${MONO}" font-size="9.5" font-weight="700" fill="#7dd3fc">BR (Gray*)</text>
    </g>
    <text x="233" y="225" text-anchor="middle" font-family="${FONT}" font-size="10.5" fill="#cbd5e1">Resolves orientation &amp; rough strip zone; full strip registration still locates exact C &amp; T.</text>
  </g>

  <!-- PANEL C: FLOW FLIP VISUAL SCORE CARD TRANSLATION -->
  <g transform="translate(790, 336)">
    <rect width="466" height="292" rx="10" fill="#f8fafc" stroke="#cbd5e1" stroke-width="1.5"/>
    <text x="16" y="22" class="pt">C. Flow Flip Visual Score Card (0–9) → Decimal Score</text>

    <!-- 10 Card Swatches -->
    <g transform="translate(0, 6)">
      ${swatchStrip}
    </g>

    <!-- Plot axes -->
    <line x1="${px0}" y1="${py0}" x2="${px0 + pw}" y2="${py0}" stroke="#334155" stroke-width="1.6"/>
    <line x1="${px0}" y1="${py0}" x2="${px0}" y2="${py0 - ph}" stroke="#334155" stroke-width="1.6"/>
    <!-- Gridlines -->
    <line x1="${px0}" y1="${yMap(3)}" x2="${px0 + pw}" y2="${yMap(3)}" stroke="#e2e8f0" stroke-width="1"/>
    <line x1="${px0}" y1="${yMap(6)}" x2="${px0 + pw}" y2="${yMap(6)}" stroke="#e2e8f0" stroke-width="1"/>
    <line x1="${px0}" y1="${yMap(9)}" x2="${px0 + pw}" y2="${yMap(9)}" stroke="#e2e8f0" stroke-width="1"/>

    <!-- Monotone PCHIP Curve -->
    <polyline points="${polyPts}" fill="none" stroke="#be123c" stroke-width="2.5"/>
    ${dotsSvg}

    <!-- Worked example callout: dG_lin = 0.118 -> Visual Score 2.3 -->
    <line x1="${xMap(0.118)}" y1="${py0}" x2="${xMap(0.118)}" y2="${yMap(2.3)}" stroke="#0284c7" stroke-width="1.5" stroke-dasharray="3,2"/>
    <line x1="${px0}" y1="${yMap(2.3)}" x2="${xMap(0.118)}" y2="${yMap(2.3)}" stroke="#0284c7" stroke-width="1.5" stroke-dasharray="3,2"/>
    <circle cx="${xMap(0.118)}" cy="${yMap(2.3)}" r="4.5" fill="#0284c7" stroke="#ffffff" stroke-width="1.2"/>
    <rect x="196" y="190" width="176" height="32" rx="5" fill="#e0f2fe" stroke="#0284c7"/>
    <text x="284" y="204" text-anchor="middle" font-family="${MONO}" font-size="9.5" font-weight="700" fill="#0369a1">Example: dG_lin = 0.118</text>
    <text x="284" y="217" text-anchor="middle" font-family="${MONO}" font-size="9.5" font-weight="700" fill="#0f172a">→ visual_score = 2.3</text>
    <line x1="${xMap(0.118)}" y1="${yMap(2.3)}" x2="196" y2="206" stroke="#0284c7" stroke-width="1.2" stroke-dasharray="2,2"/>

    <!-- Axis Labels -->
    <text x="${px0 + pw / 2}" y="${py0 + 28}" text-anchor="middle" class="lbl">Normalized Peak Linear Green Drop  ΔR_G / R_card  (0.0 → 1.0)</text>
    <text x="20" y="${py0 - ph / 2}" text-anchor="middle" class="lbl" transform="rotate(-90 20 ${py0 - ph / 2})">Visual Score (0–9)</text>
    <text x="${px0}" y="${py0 + 13}" text-anchor="middle" font-family="${MONO}" font-size="9" fill="#475569">0.0</text>
    <text x="${xMap(0.5)}" y="${py0 + 13}" text-anchor="middle" font-family="${MONO}" font-size="9" fill="#475569">0.5</text>
    <text x="${xMap(1.0)}" y="${py0 + 13}" text-anchor="middle" font-family="${MONO}" font-size="9" fill="#475569">1.0</text>
    <text x="${px0 - 8}" y="${yMap(0) + 3}" text-anchor="end" font-family="${MONO}" font-size="9" fill="#475569">0</text>
    <text x="${px0 - 8}" y="${yMap(3) + 3}" text-anchor="end" font-family="${MONO}" font-size="9" fill="#475569">3</text>
    <text x="${px0 - 8}" y="${yMap(6) + 3}" text-anchor="end" font-family="${MONO}" font-size="9" fill="#475569">6</text>
    <text x="${px0 - 8}" y="${yMap(9) + 3}" text-anchor="end" font-family="${MONO}" font-size="9" fill="#475569">9</text>
    <text x="233" y="282" text-anchor="middle" font-family="${FONT}" font-size="10" fill="#475569">Ref: visual_scorecard_flow_flip.json (Flow Flip Quick Start_vv.svg) via MonotonePchip1D</text>
  </g>
</svg>`;
}

writeSvg("fig01_end_to_end_light_path.svg", buildFig01());
writeSvg("fig04_camera_isp_distortion.svg", buildFig04());
writeSvg("fig05_flash_glare_geometry.svg", buildFig05());
writeSvg("fig06_calibration_label_blueprint.svg", buildFig06());
writeSvg("fig08_flash_protocols_and_diffusers.svg", buildFig08());
writeSvg("fig09_simplified_smart_fiducial_label.svg", buildFig09());
writeSvg("fig10_fiducial_dimensions_and_scorecard.svg", buildFig10());
