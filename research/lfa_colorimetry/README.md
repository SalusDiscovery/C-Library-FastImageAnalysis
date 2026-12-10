# Quantitative Smartphone Lateral Flow Assay (LFA) Colorimetry: Physics, Color Science & Calibration Reference Research

> **Research Goal:** Establish a rigorous, white-box physical and mathematical framework to maximize **quantitative precision (repeatability)**—getting the **exact same LFA answer** across **any smartphone camera, lighting condition, zoom, glare, or blur**, focused first on **DCN / Asahi Kasei NanoAct™ Red Cellulose Nanobeads (340 nm)**, so lot-specific standard curves map cleanly to reference-material equivalent concentrations without black-box AI or phone-specific enclosures.

![Figure 1. End-to-End Physical and Radiometric Forward Model](figures/fig01_end_to_end_light_path.svg)

---

## Executive Synthesis (The Seven Big Findings)

1. **Canonical Recommended v1 Workflow — 2-Ink Smart Fiducial Label + Direct Calibrated `AUC_lin` Ratio + Dual Wet/Dry Lot Curves:**
   Measuring each assay lot's calibration strips **once wet** (at standard read time) and **once after drying** (zero extra strips!) lets you use **Direct Calibrated `AUC_lin(T) / AUC_lin(C)`** selected via an explicit `hydration_state` (`"wet"` / `"dry"`) widget parameter:
   - **Dry reads** (Dry lot curve): **2.0–2.6% CV** across 45 light/phone contexts, **`+0.9%`** under 12% strip-only glare, **`+2.0%`** under 0.50 mm defocus blur!
   - **Wet reads** (Wet lot curve): **`0.0%` vs. wet** under 0.50 mm blur and **`+0.2%` vs. wet** even under simultaneous 10% strip-only glare + 0.40 mm blur—completely sidestepping the wet+glare masking issue of nonlinear KM models!
   - **No 3D matte dome, no spot-gloss varnish, and no mandatory scan gesture required:** A flat 1-pass matte sticker + **stationary 9-frame hold with self-referencing glare & inter-fiducial consistency warnings** (approaching-clip `≥ 245 DN` in `max(R,G,B)`, 4-corner `W 90%` planar twist / `K 5%` spread, 6-knot neutral smoothness + achromaticity, crimson ordering + `ccm_fit_rmse`) prompts the user to shift angle *only* when localized/clipping glare is actually present. *(For future automated mixed dry/wet reads without a manual toggle, see the unified `r_unified` Gaussian-KM AUC metric in `05_inverse_problem_and_hybrid_solver.md`.)*

2. **Your Adjacent Calibration Label Simplifies Down to 4 Sleek 2-Ink Corner Fiducials (No Green/Blue, No Spot Gloss!):**
   Folding pose/scale (sub-pixel X-junctions), 4-corner $5^\circ$ slanted-edge MTF, 2D shading (`W 90%`), flare floor (`K 5%`), 6-knot monotone PCHIP CRF, and **3 Crimson-Red steps** into four $7\times 7\text{ mm}$ corner quads actually **beats** a 13-patch full-gamut ColorChecker on NanoAct Red (**1.9–3.8% RMSE** vs. 4.4–7.8%), prints in **1-pass dead-matte OBA-free stock** (printable sheet ready at [`printable/lfa_smart_fiducial_sheet_1to1.svg`](printable/lfa_smart_fiducial_sheet_1to1.svg)), and leverages **wet NC vs. dry matte label** for glare & hydration sensing!

3. **NanoAct™ Red (340 nm CNB) vs. Colloidal Gold — Key Optical Differences:**
   - **12.5× higher color depth per particle** than 60 nm gold (`1.00` vs `0.08`, and `5.9×` deeper than 350 nm latex `0.17`) gives huge low-concentration SNR, while requiring **black-floor calibration ($R=0.05$) and Saunderson inversion** at high OD (keeping quantitative assays in $c \le 2.0$, $R_G \ge 0.10$).
   - **Lower intrinsic illuminant metamerism (3.5% CV vs. 4.9% for AuNP)** because its organic crimson dye spectrum matches matte printed red inks more closely than plasmonic gold.
   - **Dual-Channel `G→B` HDR beats `G→R`:** Smoothly blending Green KM $\to$ scaled Blue KM below $R_G \approx 0.12$ cuts Strong-line absolute CV from **6.4% → 4.3%** without amplifying noise.

4. **Simply Switching from sRGB Drop to $-\log(R/R_0)$ Without a Reference Fixes Almost Nothing:**
   In our NanoAct Red simulation, assuming nominal sRGB $\gamma=2.2$ and computing Optical Density $-\log_{10}(R/R_0)$ (`M2`) yielded **114.7% RMSE** vs. **113.2%** for `fia`'s current sRGB Green drop (`M1`). Without inverting the *actual* phone S-curve, glare, and CCM via the label, a monotonic 1D remap of a corrupted Green channel produces the exact same error.

5. **Smartphone Flash Usually HURTS Free-Hand Macro LFA Imaging (Use 2-Position Parallel Glide Backup in Dark Rooms):**
   At $100\text{ mm}$ macro distance, a coaxial phone LED ($\theta \approx 4.6^\circ$) fires straight down the specular glare cone and creates $1/r^2$ hotspots. Use diffuse ambient light + the 2-ink label as default; in dark rooms (`<50 lux`), use the **Zero-Tilt 2-Position Parallel OFF/ON Glide** (shifting flat by $\pm 32\text{ mm}$ sends specular glare $36^\circ$ away from the lens while measuring flash dominance $\eta_{\text{flash}}$).

6. **Defocus Blur Breaks Kubelka–Munk AUC via Jensen's Inequality — While `AUC_lin` Is 100% Immune:**
   Optical PSF blur acts in linear radiance space. While `AUC_lin` is **100.0% blur-invariant**, convex $F(R)$ drops by **-35.5%** at $\sigma_{\text{PSF}} = 0.35\text{ mm}$. Embedding a $5^\circ$ slanted `K/W` edge inside all 4 fiducial corners measures exact $\sigma_{\text{PSF}}\text{ (mm)}$ every frame for live focus gating.

7. **Unified Pure-Warrick Peak Scoring + Skewed Beta Prior (`test_search_sigma_mm = 1.5 mm`):**
   Scanning the full `[3.5, 11.0] mm` Test region with Control's adaptive Warrick shoulder width `w_auc`, ranking candidates by pedestal-free local chord prominence ($H_i = y_{\text{peak}} - y_{\text{chord}}$) multiplied by $W_{\text{Beta}}(d_i) \cdot M_{\text{chroma}}(x_i)$, and quantifying the winner against Step-2 local ALS (`subtract_chord = false`) finds genuine Warrick peaks on **100.0% of true negatives** (zero fallback needed). Across 6,800 Monte Carlo trials ([`07_peak_scoring_and_lod_study.md`](07_peak_scoring_and_lod_study.md)), updating `test_search_sigma_mm` from `1.0 → 1.5 mm` ($k = 4$) achieves **100% off-center detection at `-8.0 mm`** down to `3 DN` (9-frame rolling) / `7 DN` (single-frame, ~Visual Score 1) with **zero LoB penalty** (`0.53 DN` rolling-9) and tight blank localization (`-5.20 ± 0.73 mm`).

---

## "What Else Might We Be Missing?" — Master Confounder Checklist

Beyond lighting, camera model, conjugate color, zoom, and glare, literature and first-principles optical physics reveal **14 distinct confounders**—and our proposed design accounts for every one:

| # | Confounder (Often Missed!) | Physical Mechanism | Error Magnitude if Ignored | Solution in Our System |
| :-: | :--- | :--- | :---: | :--- |
| 1 | **ISP CCM Channel Cross-Talk** | Off-diagonal negative terms (`-0.26 R` in Green) that shift dynamically with CCT | **25–60%** | 7 matte chromatic swatches + Finlayson Root-Poly ($3\times 6$) |
| 2 | **Proprietary S-Curve & Local Tone Mapping (HDR)** | Spatial-neighborhood adaptive contrast curves (`f_local != sRGB γ=2.2`) | **20–45%** | 6-step matte neutral wedge placed **$<4\text{ mm}$** from strip + PCHIP |
| 3 | **Wet vs. Dry Nitrocellulose Scattering** | Water ($n=1.33$) replaces air ($n=1.00$) in NC ($n=1.50$), cutting $S$ by $\sim 2.6\times$ | **100–160%!** | Fixed hydration protocol + blank-NC vs. 90%-white label wetness proxy |
| 4 | **Jensen's Inequality Under Defocus Blur** | Convex $F(R)$ underestimates integrated $K/S$ when blurred in linear radiance | **15–55%** | $5^\circ$ slanted-edge MTF target ($\sigma_{\text{PSF}} \le 0.25\text{ mm}$ gate or 1D deconv) |
| 5 | **Saunderson Internal/External Boundary Reflection** | Fresnel $k_1 \approx 0.035$ floor & $k_2 \approx 0.55$ TIR saturate raw KM at high $c$ | **15–40%** | Saunderson inversion before $F(R_\infty)$ |
| 6 | **Ink-vs-Conjugate Spectral Metamerism** | Fluorescent $546\text{ nm}$ Hg spike sits right on NanoAct Red ($\sim 545\text{ nm}$) & AuNP flank | **3–6%** | Root-Poly reduces NanoAct Moderate to **2.5%** (AuNP 3.6%); matched witness cuts to **2.1%** |
| 7 | **Optical Brightening Agents (OBAs) in Label Paper** | UV daylight triggers blue fluorescence in normal paper, breaking white balance | **10–25%** | Mandatory **OBA-free matte synthetic label** (verify dark under 365 nm UV!) |
| 8 | **Uniform Lens Veiling Glare / Dirty Lens** | Adds white floor $+L_{\text{flare}}$, crushing dark-line contrast & $K/S$ ceiling | **20–50%** | Automatically subtracted by neutral step wedge (down to $R=0.05$) |
| 9 | **4:2:0 WebRTC/JPEG Chroma Subsampling** | Half-resolution color planes smear narrow red/magenta test lines | **5–15%** | Fiducial zoom gate enforcing `ppm >= 12 px/mm` |
| 10 | **Auto-Exposure Clipping of White Membrane** | Dark bench + white plastic cassette drives white NC to `255` clip | **Catastrophic** | Matte 50% neutral gray label surround + highlight clip gate (`y <= 245`) |
| 11 | **50/60 Hz Fluorescent/LED Flicker Banding** | Rolling shutter captures horizontal dark/bright stripes under AC lamps | **5–15%** | `fia` rolling multi-frame median averaging (already built!) |
| 12 | **Halftone Dots on Cheap Printed Labels** | Macro camera resolves printer dots $\to$ Bayer moiré color noise | **5–12%** | $\ge 1440\text{ DPI}$ stochastic pigment print + eroded median swatch ROI |
| 13 | **Mixed-Illuminant Spatial Chromatic Gradients** | Daylight window on left + warm lamp on right shifts CCT across strip | **5–10%** | Left & right 90% white bars detect shading asymmetry |
| 14 | **Display-P3 vs. sRGB Gamut Mapping** | Modern iPhones output Display-P3 primaries vs. standard sRGB Androids | **5–15%** | Automatically absorbed by per-frame Root-Polynomial mapping to D65 sRGB |

---

## Repository Contents & Reading Guide

### Technical Theory & Engineering Documents
1. [**01_forward_optical_model.md**](01_forward_optical_model.md) — Radiometric equation, Kubelka–Munk derivation, Saunderson correction, conjugate spectra (AuNP vs. Blue Latex vs. Carbon), wet vs. dry nitrocellulose scattering, and Jensen's inequality under optical blur.
2. [**02_camera_isp_and_color_science.md**](02_camera_isp_and_color_science.md) — Bayer SSFs, Luther–Ives condition, AWB/von Kries, CCT-dependent CCM cross-talk proof, CRF/S-curves/Local Tone Mapping, WebRTC 4:2:0/P3 traps, RAW vs. WebRTC, and Finlayson Root-Polynomial regression.
3. [**03_illumination_glare_and_flash.md**](03_illumination_glare_and_flash.md) — Lighting SPD taxonomy (daylight, cloudy, incandescent, fluorescent Hg spikes, white LED cyan dip), Shafer's Dichromatic Reflection Model, and the complete physics analysis of smartphone flash & Flash/No-Flash ambient subtraction.
4. [**04_reference_label_design.md**](04_reference_label_design.md) — Scaled $56 \times 24\text{ mm}$ die-cut calibration label engineering specification, orthogonal target elements, OBA-free matte material/printing specs, lot spectrophotometer metrology, and metamerism tiers.
5. [**05_inverse_problem_and_hybrid_solver.md**](05_inverse_problem_and_hybrid_solver.md) — Exact 7-step inverse algorithm, 45-context benchmark table, physics-informed low-DOF hybrid calibration (no black-box AI), $T/C$ ratio physics, and C++17/WASM integration plan for `fia::LfaComputer`.
6. [**06_literature_review.md**](06_literature_review.md) — Comparative matrix of literature methods and verified annotated bibliography (with DOIs).
7. [**07_peak_scoring_and_lod_study.md**](07_peak_scoring_and_lod_study.md) — Explicit skewed Beta distance-penalty & Warrick chord-prominence scoring equations, side-by-side comparison vs. legacy Python/R rank/boxcar scoring, and 6,800-trial positive/negative Monte Carlo LoD & LoB study justifying `test_search_sigma_mm = 1.5 mm`.
8. [**08_cassette_phantom_validation_kit.md**](08_cassette_phantom_validation_kit.md) — 3D rounded-bezel recessed cassette simulation (`11.5×15.5 → 8.5×12.0 mm`, `3 mm` deep, `5 mm` strip, `22°–54°` cast shadows onto the strip, `±1 mm / ±2.5°` sticker shift), required `fia` cassette config (`strip_length_mm: 11.4`), 48-scene benchmark (`48/48` OK, `0.6–2.7%` CV), and live-phone printable phantom guide.

### Visual Diagrams & Quantitative Physics Plots (`figures/`)
- [`fig01_end_to_end_light_path.svg`](figures/fig01_end_to_end_light_path.svg) — Complete 6-stage forward radiometric chain mapped to the 5 label calibration modules.
- [`fig02_spectral_overlap_metamerism.png`](figures/fig02_spectral_overlap_metamerism.png) — 5 real-world illuminant SPDs, AuNP/Blue-Latex/Carbon/Magenta-Ink reflectance curves, and Bayer sensor overlap.
- [`fig03_km_vs_beerlambert_vs_srgb.png`](figures/fig03_km_vs_beerlambert_vs_srgb.png) — Linearity of KM vs. OD vs. sRGB, Wet-vs-Dry & Glare curves, and Jensen's inequality under defocus blur.
- [`fig04_camera_isp_distortion.svg`](figures/fig04_camera_isp_distortion.svg) — Forward smartphone ISP chain vs. strict non-commutative inverse order + gray-wedge CCM blindness proof.
- [`fig05_flash_glare_geometry.svg`](figures/fig05_flash_glare_geometry.svg) — Coaxial macro flash specular trap vs. $45^\circ/0^\circ$ geometry, Shafer dichromatic RGB diagram, and Flash/No-Flash WebRTC trap.
- [`fig06_calibration_label_blueprint.svg`](figures/fig06_calibration_label_blueprint.svg) — Scaled engineering blueprint of the adjacent matte calibration label.
- [`fig07_cross_context_benchmark.png`](figures/fig07_cross_context_benchmark.png) — Quantitative 45-context NanoAct Red benchmark showing concentration RMSE dropping from **113.2% / 232%* → 2.5% / 6.1% → 2.1% / 4.0%**.
- [`fig08_flash_protocols_and_diffusers.svg`](figures/fig08_flash_protocols_and_diffusers.svg) — Zero-tilt 2-position parallel OFF/ON flash protocol, flash-dominance gating $\eta_{\text{flash}}$, pocket cross-polarized diffuser clip (Design A), and shrouded integrating-dome hood (Design B).
- [`fig09_simplified_smart_fiducial_label.svg`](figures/fig09_simplified_smart_fiducial_label.svg) — **Recommended simplified 2-ink v1 label:** 1-pass dead-matte grayscale + 3 crimson-red steps in four $7\times 7\text{ mm}$ corner quads (no Green/Blue, no spot-gloss varnish; uses wet NC vs. dry matte label for glare & hydration sensing).
- [`fig10_fiducial_dimensions_and_scorecard.svg`](figures/fig10_fiducial_dimensions_and_scorecard.svg) — Strip-referenced `L × W` fiducial layout parameter diagram (`fiducial_rect_l_mm`, `fiducial_rect_w_mm`, `fiducial_square_mm`, tight border) and Flow Flip `0–9` visual scorecard mapping curve.
- [`fig11_peak_scoring_monte_carlo.png`](figures/fig11_peak_scoring_monte_carlo.png) — 4-panel 300-DPI Monte Carlo study of $W_{\text{Beta}}(d)$ vs. legacy `1/DistRank`, true-negative peak location & LoB distributions, and positive-strip identification rate across position and amplitude (`N = 6,800` trials).
- [`fig12_cassette_phantom_validation.png`](figures/fig12_cassette_phantom_validation.png) — 3D rounded-bezel recessed cassette previews, 48-scene SmartFiducial vs. Legacy parity plot (`1.069×` cavity AO slope, `48/48` vs. `24/48` OK), and per-phantom cross-camera precision CV% (`0.6–2.7%` for `r ≥ 0.45`, including `±1 mm / ±2.5°` misplaced stickers).
- [`printable/lfa_smart_fiducial_cassette_33x35mm.svg`](printable/lfa_smart_fiducial_cassette_33x35mm.svg) — **Adobe Illustrator 1:1 mm single-sticker master template (`37.0 × 39.0 mm` full-bleed = `33.0 × 35.0 mm` cut + `2.0 mm` gray bleed)** with seamless gray window fill (zero dashed lines), top scannable 1D Code 128C barcode (`12.54 × 6.0 mm`, black on gray), bottom 4-digit ID (`4.5 mm` cap height), left Flow Flip 1–9 scorecard, right `2.4×` `T`/`C` markers + `3×` ticks, and separate toggleable cutter die-path layer (`11.5 × 15.5 mm`, `R = 2.75 mm`).
- [`printable/lfa_smart_fiducial_sheet_1to1.svg`](printable/lfa_smart_fiducial_sheet_1to1.svg) — **24-up Landscape US Letter (`279.4 × 215.9 mm`) production sheet** (`6 × 4` individual `37 × 39 mm` gray tiles separated by `2.0 mm` white gaps, `39 × 41 mm` pitch, `235 × 165 mm` from top-left `5.0 mm` trim datum lines — fits `300 × 200 mm` cutter window in one pass, `≥ 0.39"` margins, compact `12 mm` vertical spectro lot strip, `100.0 mm` caliper bar, and hidden AI cutter layer).
- [`printable/lfa_test_phantom_sheet_1to1.svg`](printable/lfa_test_phantom_sheet_1to1.svg) — **12-up Landscape US Letter (`1:1 mm`) live-phone bench-test phantom sheet (`#0101–#0112`)** with realistic 3D curved-bezel recessed windows (`11.5×15.5 → 8.5×12.0 mm`), `22°–54°` cast shadows landing onto the `5.0 mm` LFA strip, `±1.0 mm / ±2.5°` sticker shifts, scannable Code 128C barcodes, and small-print expected `r=...` & `VS=...` printed right on every sticker corner.

### Reproducible Simulation & Figure Code (`code/` & `data/`)
All numbers and plots in this research folder are generated deterministically from first-principles spectral simulations:

```bash
# 1. Run full spectral forward model & 45-context inverse benchmark (zero-dependency Python 3)
python3 research/lfa_colorimetry/code/simulate_lfa_optics.py

# 2. Regenerate vector SVG engineering schematics (Node.js)
node research/lfa_colorimetry/code/generate_diagrams.mjs

# 3. Regenerate quantitative physics & benchmark PNG figures (R + ggplot2)
Rscript research/lfa_colorimetry/code/generate_plots.R

# 4. Re-run 6,800-trial C++17 Warrick + Beta Monte Carlo study & Fig 11 (after `make test`)
clang++ -std=c++17 -O3 -pthread -Itools/include -Icomputers/lfa/include -Itests/corpus \
  build/obj/tools/*.o build/obj/computers/lfa/lfa_computer.o build/obj/corpus/synthetic_lfa.o \
  research/lfa_colorimetry/code/sim_peak_scoring.cpp -o /tmp/sim_peak_scoring && /tmp/sim_peak_scoring
Rscript research/lfa_colorimetry/code/plot_peak_scoring.R

# 5. Regenerate 1:1 printable live-phone phantoms, 48-scene 3D cassette dataset & Fig 12
node research/lfa_colorimetry/code/generate_phantom_test_sheet.mjs
clang++ -std=c++17 -O3 -Itools/include -Icomputers/lfa/include \
  build/obj/tools/*.o build/obj/computers/lfa/lfa_computer.o \
  research/lfa_colorimetry/code/sim_cassette_dataset.cpp -o /tmp/sim_cassette_dataset && /tmp/sim_cassette_dataset
for f in /tmp/cassette_preview_*.ppm; do sips -s format png "$f" --out "${f%.ppm}.png" >/dev/null; done
Rscript research/lfa_colorimetry/code/plot_cassette_dataset.R
```

---

## Suggested Next Experimental Step (Validation Bench Protocol)

Before writing a single line of C++ for `fia`, you can validate this entire model on real hardware in **one afternoon**:
1. **Print a 1-page prototype label sheet** on **OBA-free matte archival paper** (e.g., Hahnemühle/Epson archival matte pigment print) matching [`fig06_calibration_label_blueprint.svg`](figures/fig06_calibration_label_blueprint.svg), and measure the 13 patches once with a spectrophotometer (or ColorChecker Passport Mini placed right beside the strip for the pilot!).
2. **Select 3 dried LFA strips** (weak, moderate, strong AuNP lines) mounted inside the cutout window.
3. **Capture a small validation matrix:** 3 smartphones (e.g., iPhone, Pixel/Samsung, older phone) × 4 real lights (outdoor shade/cloudy, indoor office fluorescent, warm incandescent lamp, indoor LED) × 2 distances/zooms = **24 photos per strip**.
4. **Run the exact PCHIP + Finlayson Root-Poly + Saunderson/KM pipeline** on the real photos and compare recovered $\text{AUC}_{\text{phys}}$ CV% against current `fia` sRGB Green drop!
