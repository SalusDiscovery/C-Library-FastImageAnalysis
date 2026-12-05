# C-Library-FastImageAnalysis (`fia`): Analytical Methods, Mathematical Formulation & Modular Streaming Architecture

> **Document Status:** Living Methods & Engineering Reference (v1.0 — synced with `C-Library-FastImageAnalysis` `CHANGELOG.md` Entry #018)  
> **Repository:** `C-Library-FastImageAnalysis` (`tools/`, `computers/lfa/`, `wasm/`, `examples/web_demo/`)  
> **Intended Audience:** (1) Scientific manuscript Methods / Supplemental Information, (2) long-term open-source engineering documentation, and (3) canonical architectural & interface specification for building smartphone PWAs, R Shiny apps (`R-Package-USBCamera`), and future live video `IComputer` analyzers.

---

## 1. Overview & Design Philosophy

**`C-Library-FastImageAnalysis`** (`namespace fia`) is a zero-dependency **C++17 → WebAssembly (WASM)** real-time image and 1D signal analysis engine designed for quantitative point-of-care and laboratory optical instrumentation—beginning with free-hand smartphone and USB microscope (e.g., ANMO Dino-Lite) **Lateral Flow Assay (LFA)** strip quantification.

Traditional browser-to-server workflows (e.g., streaming frames to R Shiny or Python backends) incur 200–2,000 ms round-trip latency, preventing live alignment feedback, real-time focus/glare gating, and multi-frame noise averaging. `fia` solves this by executing all computer vision and 1D signal processing **client-side inside a dedicated Web Worker** compiled to a lightweight **`~273 KB` WASM binary** (`~95 KB` gzipped, zero external libraries such as OpenCV or Eigen), streaming compact, standardized **`ResultPacket`** JSON packets (`schema_version: "1.0"`) and zero-copy `Float32Array` profile vectors at **12–19 ms/frame (30–60 FPS)**.

The architecture enforces three strict engineering principles:
1. **Strict Separation of Primitives vs. Applications:** General-purpose image, geometry, filtering, baseline, peak, and statistical primitives live in **`fia::tools`** (`tools/`). Domain-specific pipelines implement the uniform **`IComputer`** interface (`computers/lfa/`), composing `fia::tools` so future analyzers (e.g., 4×3 tube arrays, colorimetric cuvettes, barcode readers) share the exact same streaming, overlay, and host-integration infrastructure.
2. **Single Consistent Output Packet Across All Modes:** Whether running single-frame analysis (`rolling_frames = 1`) or real-time rolling multi-frame aggregation (`rolling_frames ∈ {3, 5, 7, 9, 11, 13, 15}`), every `compute()` call emits the exact same single `ResultPacket` schema and references a single medoid key raw frame (`key_frame_index`) for archival capture.
3. **Graceful Quality Gating & Honest Scale Semantics:** Rather than blindly outputting corrupt measurements on out-of-focus, glare-saturated, or unframed strips, `LfaComputer` gates output through explicit `Searching → Tracking → Degraded → Locked` states and reports raw pixel-unit AUCs alongside scale-invariant `T/C` ratios (`ratio_to_control` and `auc_ratio_to_control`) and the live scale estimate (`px_per_mm`).

---

## 2. Five-Layer Modular System Architecture

![Figure 1. Modular Five-Layer Architecture & Real-Time Streaming Contracts](figures/fig1_architecture.svg)

1. **Layer 1 — Video / Image Frame Source (`wasm/js/fia-camera-source.js`, `wasm/js/fia-stream.js`):** Captures RGBA8 (or Gray8) frames from smartphone WebRTC cameras, USB microscopes (`R-Package-USBCamera`), static photos, or synthetic simulators. Uses **single-in-flight drop-if-busy backpressure** so slow devices simply drop intermediate video frames rather than accumulating processing lag.
2. **Layer 2 — Web Worker + C++17 WASM Engine (`wasm/js/fia-worker.js`, `wasm/src/lfa_wasm_api.cpp`, `computers/lfa/`):** Runs `LfaComputer::compute()` off the UI thread. Exposes a minimal C ABI (`_fia_lfa_create`, `_fia_configure`, `_fia_compute_rgba`, `_fia_compute_burst_average`, `_fia_result_vector_*`) with hot-reloadable JSON configuration.
3. **Layer 3 — Universal `ResultPacket` Contract (`schema_version: "1.0"`):** Carries `meta`, `status`, `data` (pose, display hints, quality/rolling stats, Control & Test line metrics), `overlays[]` (1:1 sensor-pixel primitives), and optional `vectors` (`x_mm`, `raw`, `bg`, `sig_rel`, `smooth`) transferred either as zero-copy binary `Float32Array` buffers or downsampled JSON arrays.
4. **Layer 4 — Three Modular Fast Views (Zero Server Round-Trips):**
   - **View 1 (`wasm/js/fia-overlay.js`):** 1:1 sensor-pixel-locked SVG/Canvas2D overlays directly over `<video>` (viewfinder guide, rotated strip box, Control label at top, Test label at bottom).
   - **View 2 (`<fia-lfa-plot>` in `wasm/js/fia-plot.js`):** 60 FPS Canvas2D live rolling profile view (`~0.25 ms/frame`), Control-anchored X-axis, fixed/`asinh` Y-axis, toggleable 1P/2P layout, shaded Warrick peak shoulders, and flush aligned strip image underneath.
   - **View 3 (`<fia-lfa-capture>` in `wasm/js/fia-plot.js`):** Standalone captured-result component with interactive mouseover crosshair, aligned cropped strip image as the visual X-axis, full Peak/AUC/Ratio KPI cards, and `exportSnapshot()` for R Shiny or Firebase upload.
5. **Layer 5 — Host Applications:** Standalone HTML/JS, offline-first smartphone Firebase PWAs, or R Shiny apps (`R-Package-USBCamera`), where live preview runs 100% in the browser and R/Firebase receives only the single captured `ResultPacket` + cropped key strip image.

---

## 3. Optical Extraction, Control-Line-Anchored Registration & Stage-2 Refinement

![Figure 2. Control-Line-Anchored Registration, Augmented Context Kernel & Stage-2 Corridor Refinement](figures/fig2_detection_registration.svg)

### 3.1 Channel Extraction & Monochrome Fallback
For color cameras (`RGBA8`, `RGB8`, `BGRA8`), `fia::tools::extractChannel()` defaults to the **Green channel (`G`)**, which maximizes absorbance contrast for gold-nanoparticle and red/pink/magenta/purple latex conjugates (`dG >> dR`). For monochrome sensors (`Gray8`, `GrayF32`), raw luminance passes through directly without channel-conversion overhead. Alternative quantification modes (`R`, `B`, `Luma`, `G/R`, `R/G`) remain hot-selectable via `channel`.

### 3.2 Dual-Scale Proposal Pyramid & Augmented Control-Line Context Kernel
Global white-rectangle segmentation fails on white plastic LFA cassettes (locking onto outer 70 mm housings or white desk clutter). Instead, `LfaComputer::detectStripByControlLine()` anchors detection directly on **Control-line candidates** using a dual-channel pyramid:
1. **Unified Dark-Ridge Pyramid (`440 px` working scale, 4 octaves):** Runs `fia::tools::detectDarkRidgesMultiScale()`—an analytical 2D Hessian principal-curvature ridge detector ($\lambda_1 > 0$ for dark lines across $0^\circ$–$180^\circ$) with cross-scale non-maximum suppression (NMS).
2. **Pure-Chroma Pyramid (`280 px`, 3 octaves):** Computes $C_{\text{mag}}(x,y) = \max(0, \max(R, B) - G)$, suppressing black printed cartridge text, QR codes, and barcodes while highlighting magenta/red/purple dye bands.
3. **Augmented Multi-Cue Context Verification:** Each ridge proposal at $(x, y, \theta, w)$ is evaluated by:
   - **Dynamic Transverse Walk:** Walks perpendicular to the strip axis along $\mathbf{v} = (-\sin\theta, \cos\theta)$ to discover the line's physical endpoints $[v_{\text{top}}, v_{\text{bot}}]$, estimating strip/window width $H = v_{\text{bot}} - v_{\text{top}}$.
   - **Symmetric Clean-White Flanks:** Verifies clean, low-variance, low-saturation membrane pixels at $\pm 1.6 w$ along $\mathbf{u} = (\cos\theta, \sin\theta)$, rejecting step edges, printed text blocks, and barcodes.
   - **Bipolar Parallel Wall Detection (All 3 Real-World Optical Regimes):** Handles (i) **Dark/Dark** bare strips on dark benches, (ii) **Dark/Bright** directional-lit cassettes (one shadow wall, one lit bevel), and (iii) **Bright/Bright** deeply shaded recessed windows inside brighter white housings (`findWindowWallsByGradient()`, snapping to the inner membrane bevel whenever `(dark_mag >= 2.2 && dark_mag >= 0.40 * bright_mag) || (dark_mag >= bright_mag)`).
   - **Chromatic & Collinear Pair Scoring:** Applies chromatic conjugate weighting (soft `0.22×` neutral-black/gray suppression under `conjugate_color = "magenta"` so dark violet lines still pass under cool LED lighting) and boosts collinear parallel `C + T` line pairs sharing the same bounded corridor (`1.45×`).

### 3.3 Guided Viewfinder Spatial & Angular Priors
When `guide_orientation` is set to `"landscape"` ($\theta_g = 0^\circ$) or `"portrait"` ($\theta_g = -90^\circ$), the engine emits a dashed centerline (`guide_axis`) and a Control alignment dot/ring (`guide_tick` at normalized position `guide_tick_norm = 0.65`). Detection restricts proposals to the central $\pm 32\%$ corridor and weights candidates by:

$$W_{\text{guide}}(\mathbf{p}, \theta) = \underbrace{\left(0.06 + 0.94 \exp\!\left(-\frac{d_{\perp}^2}{2(0.65 \sigma_p)^2}\right)\right)}_{\text{perpendicular to guideline}} \cdot \underbrace{\left(0.12 + 0.88 \exp\!\left(-\frac{d_{\text{tick}}^2}{2(1.25 \sigma_p)^2}\right)\right)}_{\text{proximity to Control dot}} \cdot \exp\!\left(-\frac{\Delta\theta^2}{2\sigma_\theta^2}\right)$$

Inside the extracted canonical patch, the projected Control tick coordinate $g_x$ breaks ties when a strong positive Test line is darker than Control ($T_A \ge C$):

$$S_{\text{ctrl}}(i) = \frac{V_i}{\text{DistRank}_i^{\,p}} \cdot \left(0.08 + 0.92 \exp\!\left(-\frac{(x_i - g_x)^2}{2(2.8 \cdot \text{ppm})^2}\right)\right)$$

### 3.4 Stage-2 Full-Corridor Parallel-Wall Refinement & Canonical Hysteresis
Hand-deposited Control ink lines frequently exhibit a $1^\circ$–$4^\circ$ natural slant relative to physical strip edges. After initial longitudinal window tracing determines visible length $L_{\text{vis}}$, **Stage-2 Refinement** resamples **15 evenly spaced full-resolution transverse slices** across $[0.08, 0.92] \cdot L_{\text{vis}}$ (skipping slices on dark `C`/`T` bands) and jointly fits both top and bottom strip/window edges via MAD-weighted IRLS (`fitRobustLineXofY`). When parallel wall inliers $\ge 6$, the strip axis locks to the physical walls and suppresses ink-band tilt overrides—reducing angle error on `01_valeri_high` from **`3.97° → 0.00°`** across all 5 framing variants.

To prevent $\pm 0.2\text{ mm}$ cassette window-length jitter across 2 mm canonical quantization steps from clearing the rolling buffer mid-stream, `eff_len_mm` is **hysteresis-locked within $\pm 3.0\text{ mm}$** of the active rolling buffer's canonical length.

### 3.5 Note on Scale Semantics (`mm` vs. Strip-Width Units)
Because free-hand photographs contain no physical calibration ruler, `strip_width_mm` (default `4.5 mm`, matching standard 3–5 mm LFA strips) serves as a nominal scale anchor converting measured strip width $H_{\text{px}}$ into an estimated scale $\text{ppm} = H_{\text{px}} / \text{strip\_width\_mm}$. All internal spatial dimensions (Control line thickness $\approx 0.2 H_{\text{px}}$, profile band width $0.60 H_{\text{px}}$, search windows) scale proportionally to $H_{\text{px}}$. For complete scale independence, `test_spacing_mode = "strip_width_mult"` expresses Test offsets directly in multiples of $H$, AUC is integrated in **raw pixel units**, and `auc_ratio_to_control` ($\text{AUC}_T / \text{AUC}_C$) cancels camera zoom entirely.

---

## 4. Two-Step ALS Baseline, Gaussian Test-Line Prior & Warrick Quantification

![Figure 3. Two-Step ALS Baseline, Gaussian Test-Line Localization & Warrick Peak Shoulders on Real Data](figures/fig3_two_step_als_and_warrick.png)

### 4.1 Step-1 Global Asymmetric Least Squares (`O(N)` Pentadiagonal `LDLᵀ`)
Along the canonical strip centerline, the 1D band-averaged intensity profile $I(x)$ is inverted to absorbance space $z(x) = 255 - I(x)$. Smooth illumination gradients and membrane shading (~85–90% of background drift) are estimated via Eilers & Boelens Asymmetric Least Squares (ALS), minimizing:

$$J(z_{\text{bg}}) = \sum_{i=1}^{L} w_i \left(z_i - z_{\text{bg}, i}\right)^2 + \lambda \sum_{i=2}^{L-1} \left(\Delta^2 z_{\text{bg}, i}\right)^2, \qquad w_i^{(t+1)} = \begin{cases} p & z_i > z_{\text{bg}, i}^{(t)} \\ 1 - p & z_i \le z_{\text{bg}, i}^{(t)} \end{cases}$$

where $\lambda = \text{sw\_px} \cdot \text{als\_lambda\_factor}$ (or $10^{\text{als\_log10\_lambda}}$) and $p = 10^{-5.5} \approx 3.16 \times 10^{-6}$. Because $(W + \lambda D^T D)$ is symmetric positive-definite and strictly **pentadiagonal (bandwidth = 2)**, `fia::tools::baselineALS()` solves each iteration via an in-place **$O(L)$ Pentadiagonal Cholesky ($LDL^T$) factorization** (`~0.7 ms` for $L = 1305$, zero external linear-algebra libraries).

The profile is stretched relative to $z_{\text{bg}}$ **without clipping negative excursions** (`baseline_clip_negative = false`, soft floor `-25.0`):

$$s_{\text{raw}}(x) = 255 \cdot \frac{z(x) - z_{\text{bg}}(x)}{255 - z_{\text{bg}}(x)}$$

Preserving negative noise excursions around zero prevents upward clipping bias during subsequent Step-2 local baseline fitting. Quiet background noise $\sigma_{\text{MAD}}$ is estimated via `estimateBackgroundMAD()` (minimum rolling-range plateau of centered rolling MADs).

### 4.2 Local Gaussian Peak Averaging & Flip-Invariant Gaussian Test-Line Prior
After optional nonlinear low-signal suppression (`suppressNoise`), peak quantification averages across the crest using a narrow Gaussian kernel matching the original `FlowAnalysisScripts.py` & `LFAReaderApp.R` specification:

$$z_3(x) = \left(s_{\text{rel}} * G_{\sigma}\right)(x), \qquad w = \text{peak\_smooth\_mult} \cdot \text{sw\_px} \quad (\text{default } w = \text{sw\_px} / 4)$$

This maximizes faint-line sensitivity while quelling single-pixel noise spikes without requiring exact sub-pixel peak centering.

**Flip-Invariant Test-Line Localization:** Control line detection is held fixed at $x_C$. When `auto_test_direction = true`, the search direction automatically points from $x_C$ toward the longer interior half of the strip ($d_{\text{dir}} = -1$ if $x_C \ge 0.5 L$, else $+1$), placing the guessed Test location at $x_{\text{guess}} = x_C + d_{\text{dir}} \cdot |\text{offset}_{\text{mm}}| \cdot \text{ppm}$. Within the open Voronoi corridor (staying $\ge 1.8 \cdot \text{sw\_px}$ from $x_C$ and clear of border bevels), all interior 1D local maxima $\{x_k, y_k\}$ are scored by a **Gaussian positional prior** modeling manufacturing line-placement variability ($\sigma_{\text{px}} = \text{test\_search\_sigma\_mm} \cdot \text{ppm}$, default $3.15\text{ mm}$):

$$\text{score}_k = \frac{\max(0, y_k)}{\text{DistRank}_k^{\,p_{\text{test}}}} \cdot \exp\!\left(-\frac{1}{2}\left(\frac{x_k - x_{\text{guess}}}{\sigma_{\text{px}}}\right)^2\right)$$

The local quantification anchor pulls from $x_{\text{guess}}$ to the winning peak $x_{k^*}$ **only if** $y_{k^*} \ge \max(\text{min\_peak\_mad\_mult} \cdot \sigma_{\text{MAD}},\; \text{min\_peak\_abs\_floor})$ (default `3.5 × MAD`, floor `4.0`). Strong positive lines shifted by manufacturing tolerances lock dead-on, while negative strips remain anchored cleanly at $x_{\text{guess}}$ with zero false-positive jumping.

### 4.3 Step-2 Local Shoulder ALS & The Warrick `window.auc` Peak-Shoulder Method

![Figure 3B. Geometric Definition of the Warrick window.auc Peak-Shoulder & AUC Method](figures/fig3b_warrick_chord_schematic.png)

For every line slot (Control `C` and each Test line `T_A`, …), **Step-2 localized shoulder ALS** always runs first on the neighborhood `[anchor_x - local_bg_win_mult * sw_px .. anchor_x + local_bg_win_mult * sw_px]` (with stiffness `local_als_lambda_mult * λ`), removing any residual broad conjugate pedestal and defining the clean local baseline **`y = 0`** as:

$$d(x) = z_3(x) - z_{\text{local\_als}}(x)$$

Peak shoulder boundaries $[x_1, x_2]$ and trapezoidal AUC are then determined on $d(x)$ via **`fia::tools::findPeaksWindowAUC()` (the Warrick Method)**:
1. Slide an odd centered window of width $W = \text{odd}(\text{round}(\text{peak\_win\_mult} \cdot \text{sw\_px}))$ across the padded local neighborhood of $d(x)$.
2. Construct the straight chord $L(k) = d[0] + m k$ connecting the window's first and last samples, with $m = (d[W-1] - d[0]) / (W - 1)$.
3. Mark points strictly above the chord: $\text{above}[k] \iff d[k] - L(k) > \varepsilon$ ($\varepsilon = \text{peak\_edge\_precision}$, default $10^{-4}$).
4. Walk left from window center $c = (W - 1)/2$ to the last sample $x_1 \le c$ where $\neg\text{above}[x_1]$:
   - If $L(x_1) - d[x_1] \le \varepsilon$ (*case $a < \text{precision}$ in Figure 3B*), **include $x_1$** as the left shoulder.
   - If $L(x_1) - d[x_1] > \varepsilon$ (*case $b > \text{precision}$*), **exclude $x_1$** ($x_1 \leftarrow x_1 + 1$).
5. Apply the symmetric rule walking right from $c$ to find right shoulder $x_2 \ge c$ (excluding $x_2 \leftarrow x_2 - 1$ if $L(x_2) - d[x_2] > \varepsilon$). Require a multi-point peak ($x_1 < x_2$).
6. Integrate raw pixel-unit trapezoidal AUC over $[x_1, x_2]$ down to the Step-2 local ALS baseline `y = 0` (or above the chord $L(x)$ if `warrick_subtract_chord = true`), deduplicate unique $(x_1, x_2, x_{\text{peak}})$ across rolling windows, and rank descending by `auc` then `peak_max`.

Both quantification modes (`local_bg_mode = "als"` and `"warrick"`) share the exact Step-2 local ALS `y = 0` reference, producing **`0.0`-count agreement** on every real peak while reporting exact shoulders `[left_x_mm, right_x_mm]`, raw pixel-unit `auc`, peak `ratio_to_control` ($T/C$), scale-invariant `auc_ratio_to_control` ($\text{AUC}_T/\text{AUC}_C$), `snr` ($\text{signal} / \max(0.5, \sigma_{\text{MAD}})$), and vicinity-weighted call confidence:

$$\text{conf} = \left(1 - \exp\!\left(-\frac{1}{2}\left(\frac{\text{SNR}}{\text{min\_line\_snr}}\right)^2\right)\right) \cdot \left(0.25 + 0.75 \exp\!\left(-\frac{(x_{\text{peak}} - x_{\text{guess}})^2}{2\sigma_{\text{mm}}^2}\right)\right)$$

---

## 5. Real-Time Rolling 1D Profile Aggregation & Rosner ESD Outlier Culling

![Figure 4. Multi-Frame Rolling Noise Collapse, Scale-Penalty Regularization & Outlier Rejection](figures/fig4_rolling_esd_and_scale_penalty.png)

### 5.1 Pre-Suppression Illumination-Flattened Buffering (`sig_rel_raw`)
Every valid frame buffers its **pre-`suppressNoise`, Step-1 illumination-flattened 1D profile $s_{\text{raw}}^{(k)}(x)$** into a ring buffer of odd length $N \in \{1, 3, 5, 7, 9, 11, 13, 15\}$ (recommended live preset: **$N = 9$**). Buffering $s_{\text{raw}}^{(k)}$ solves two subtle pitfalls discovered empirically:
1. Aggregating raw unflattened profiles allows frame-to-frame smartphone auto-exposure flicker or shifting shadows to order frames monotonically, causing pointwise median to select a single frame instead of canceling temporal noise.
2. Aggregating post-`suppressNoise` profiles double-smooths even at $N = 1$ and attenuates ultra-faint LoD peaks before noise averaging occurs. Combining $s_{\text{raw}}^{(k)}$ achieves exact $N = 1$ identity and suppresses noise *prior* to peak detection—eliminating the positive peak-selection bias (`mean(max(noise))`) that plagues separate-frame scalar averaging.

Duplicate video timestamps are skipped automatically, and sustained `NO_STRIP_FOUND` ($\ge 2$ frames) clears the rolling buffer cleanly.

### 5.2 Two-Phase Regularized Control-Anchored Profile Registration
Camera Z-breathing (hand moving slightly closer/farther during capture) stretches the 1D profile length. Because faint Test-line positions are too noisy to anchor scaling, registration proceeds in **two pixel-wise phases** against the median-scale frame $r$ in the rolling window:
- **Phase 1 (Control Peak Shift-Only Lock, $s = 1.0$):** Finds sub-pixel shift $\delta_k$ (`0.25 px` grid) minimizing squared error around the Control peak ($u \in [-2\,\text{sw}, +2\,\text{sw}]$):
  $$\delta_k^* = \arg\min_{\delta} \sum_{x \in \mathcal{W}_C} \left(s_{\text{raw}}^{(r)}(x) - s_{\text{raw}}^{(k)}(x_C^{(k)} + \delta + (x - x_C^{(r)}))\right)^2$$
- **Phase 2 (Regularized Control-Anchored Scaling, anchored at $u = 0$):** Searches $s \in [1 - s_{\max},\; 1 + s_{\max}]$ (default $\pm 6\%$) minimizing full-profile normalized MSE plus a quadratic penalty favoring unity scale:
  $$s_k^* = \arg\min_{s} \left[ \frac{\text{MSE}_k(s)}{\max(1.0,\; \text{MSE}_k(1.0))} + \lambda_s (s - 1)^2 \right], \qquad x_s(x) = x_C^{(k)} + \delta_k^* + \frac{x - x_C^{(r)}}{s}$$

Empirical ablation under $\pm 5\%$ uncompensated Z-breathing (Figure 4B) confirmed a crisp U-shaped optimum at **`burst_scale_penalty` $\lambda_s = 8.0$**: it achieves the lowest ultra-faint LoD RMSE (`0.23`), highest separability ($d' = 15.2$), and **$3.3\times$ lower moderate-line RMSE** than shift-only ($s = 1$).

### 5.3 One-Sided Rosner Generalized ESD Outlier Culling (1 KB Student-t LUT)
When `rolling_outlier_confidence` $C = 1 - \alpha > 0$ (e.g., `0.95` for $N = 5$, `0.99` for $N \ge 7$; `0.0` disabled for controlled bench microscopes):
1. Compute the robust **pointwise median reference profile** $M(x) = \text{median}_k\,\tilde{s}^{(k)}(x)$ across all $N$ aligned profiles.
2. Score each frame by its full-corridor **RMSE discrepancy** $d_k = \sqrt{\frac{1}{|\Omega|}\sum_{x \in \Omega} (\tilde{s}^{(k)}(x) - M(x))^2}$ against $M(x)$ (avoiding the artificial zero created by comparing to a medoid frame, and amplifying localized glare streaks over L1 MAE).
3. Run **Iterative One-Sided Upper Rosner Generalized ESD** (`detectUpperOutliersESD()`) for up to $r_{\max} = \min(\text{max\_cull},\; \lfloor (N - 1)/2 \rfloor)$ iterations. At step $k$ ($n = N - k + 1$ remaining frames), compute $R_k = (d_{\max} - \mu) / \max(s,\; 0.15\,\text{med}(d))$ and compare against the exact Bonferroni-adjusted one-sided critical value:
   $$G_{\text{crit}}(n, \alpha) = \frac{n - 1}{\sqrt{n}} \sqrt{\frac{t^2_{1 - \alpha/n,\; n - 2}}{n - 2 + t^2_{1 - \alpha/n,\; n - 2}}}$$
   where $t_{1-p,\,\text{df}}$ is interpolated in $\log(p)$ and $1/\text{df}$ from an exact 1 KB static table ($\text{df} = 1..30 + \infty$, accuracy $< 0.2\%$, nanosecond evaluation). The backward scan selects the **largest $k^*$** where $R_{k^*} > G_{\text{crit}}$—defeating 2-outlier masking while culling 0 frames on clean benches.
4. **Mean-aggregate the $N - k^*$ retained clean profiles** (recovering optimal $1/\sqrt{N - k^*}$ Gaussian noise reduction!) and select the **medoid `key_frame_index`** (retained frame with minimum RMSE to the final aggregate) as the single raw capture picture. Total overhead for live $N = 7$ rolling ESD is **`+0.35 ms/frame`** native (`~16 ms/frame` total in WASM).

---

## 6. Three Modular Fast Views & Visualization Mathematics (`wasm/js/fia-plot.js`)

To eliminate R-Shiny server plotting bottlenecks and keep live display portable across R Shiny (`R-Package-USBCamera`), Firebase PWAs, and desktop browsers, visualization is split into three zero-dependency client units:

1. **Fast View 1 — Overlaid Video (`fia-overlay.js`):** Projects `packet.overlays[]` 1:1 onto `<video>` at full frame rate using the current live frame's pose (zero visual lag). `control_line` labels sit above the top edge; `test_line_label` primitives anchor below the bottom edge (or opposite side in Portrait).
2. **Fast View 2 — Live Rolling Profile (`<fia-lfa-plot>` / `FiaPlot.createLiveView()`):**
   - **Control-Anchored X-Axis:** Pins $x = 0$ (Control peak) at a fixed horizontal screen fraction (`0.70` when Control is on the right, `0.30` on the left) so the Control peak never jitters horizontally during hand motion.
   - **Fixed & `asinh` Y-Axis:** Defaults to fixed linear `[−12, 150]` (`plot_y_max = 150`) to eliminate distracting auto-scale jumps, with an optional inverse hyperbolic sine transform $y' = \text{asinh}(y / c)$ (`plot_asinh = true`, cofactor $c = 5.0$ default)—linear for $|y| \ll c$ and logarithmic for $|y| \gg c$—making faint near-noise-floor peaks (`y = 2..10`) immediately legible alongside strong Control lines (`y = 150..250`).
   - **Fixed-Height 1-Panel / 2-Panel Layout & Strip-Image X-Axis:** Auto-defaults to 1-panel on mobile (`< 768 px`) and 2-panel (`Raw + Global ALS` above `SigRel + Smooth + Shaded Warrick Shoulders`) on desktop. The un-numbered X-axis sits at a **fixed vertical pixel coordinate**, reserving a clipped band directly beneath it for the **flush-aligned cropped strip image** (`extractAlignedStripCrop()`, `10 px` transverse / `30 px` longitudinal end padding), preventing CSS layout reflow.
3. **Fast View 3 — Captured Result Unit (`<fia-lfa-capture>` / `FiaPlot.createCaptureView()`):** Standalone custom element with interactive **mouseover crosshair** (interpolated `Smooth`, `SigRel`, `Raw`, `ALS BG`, and `ΔC`), flush aligned key-frame strip crop, KPI cards (`C`, `T_A`, `T/C Peak`, `C/T AUC px`, `T/C AUC`, `Scale px/mm`, `SNR`, `confidence`, `rolling N / culled`), and `exportSnapshot()`.

---

## 7. Complete Interface Contracts & Parameter Reference (AI & App Builder Guide)

### 7.1 `LfaConfig` Hot-Reloadable JSON Parameters (`configure()`)

| Group | JSON Key | Type / Values | Default | Interfaces With / Purpose |
|---|---|---|---|---|
| **Mode & Optics** | `registration_mode` | `"auto_strip"`, `"guide_assisted"`, `"fixed_roi"` | `"auto_strip"` | Free-hand detection vs. fixed-crop ReferenceScripts parity |
| | `channel` | `"G"`, `"R"`, `"B"`, `"Luma"`, `"G/R"`, `"R/G"` | `"G"` | Color channel quantified (`G` optimal for magenta; monochrome auto-passthrough) |
| | `conjugate_color` | `"magenta"`, `"any"` | `"magenta"` | Soft `0.22×` neutral-black/gray text suppression during detection |
| | `rotate_cw_deg` | `0`, `90`, `180`, `270` | `0` | Pre-analysis sensor rotation (e.g., Dino-Lite mount orientation) |
| **Viewfinder Guide** | `guide_orientation` | `"auto"`, `"landscape"`, `"portrait"` | `"auto"` | Enables center guideline + Control dot prior & locks flow direction |
| | `guide_tick_norm` | float `(0..1)` | `0.65` | Control dot position along viewfinder centerline |
| | `guide_tick_style` | `"dot"`, `"tick"` | `"dot"` | Overlay marker style rendered by `fia-overlay.js` |
| | `guide_color`, `guide_tick_color`, `guide_line_width`, `guide_dot_radius` | CSS color / px | slate / amber / `1.5` / `6.0` | Live viewfinder overlay styling |
| **Scale & Test Prior** | `strip_length_mm`, `strip_width_mm`, `stripe_width_mm` | float (nominal mm) | `22.0`, `4.5`, `0.9` | Nominal scale anchor (`px_per_mm = H_px / strip_width_mm`) |
| | `test_spacing_mode` | `"mm"`, `"strip_width_mult"`, `"auto"` | `"mm"` | How guessed Test-line location is specified |
| | `test_offset_mm` / `test_offset_strip_mult` | float | `-5.5` / `-1.25` | Guessed Test-line offset relative to Control anchor |
| | `test_search_sigma_mm` | float `> 0` (mm) | `3.15` | Gaussian positional prior SD around Test guess (manufacturing variability) |
| | `test_dist_rank_power` | float `>= 0` | `0.0` | Optional `1 / DistRank^p` multiplier on Gaussian Test prior |
| | `auto_test_direction` | bool | `true` | Flip-invariant search from Control toward strip interior |
| | `min_peak_mad_mult`, `min_peak_abs_floor` | float | `3.5`, `4.0` | Minimum `# of MADs` (and floor) to pull Test peak from guess |
| **2-Step ALS & Warrick** | `als_lambda_factor`, `als_log10_lambda`, `als_p` | double | `8.0`, `-1` (off), `3.16e-6` | Step-1 global ALS baseline smoothness & asymmetry |
| | `local_als_lambda_mult`, `local_als_p`, `local_bg_win_mult` | double / float | `2.0`, `-1`, `1.5` | Step-2 localized shoulder ALS (`y = 0` for both `als` & `warrick`) |
| | `peak_smooth_mult` | float | `0.25` | Local Gaussian peak average width (`0.25 = stripeWidth / 4`) |
| | `baseline_clip_negative`, `baseline_neg_floor` | bool / float | `false`, `-25.0` | Preserves negative excursions to prevent Step-2 baseline clipping bias |
| | `local_bg_mode` | `"als"`, `"warrick"` (alias `"window_auc"`) | `"als"` | Peak selector on Step-2 local-ALS-subtracted curve |
| | `warrick_subtract_chord`, `peak_win_mult`, `peak_edge_precision` | bool / float | `false`, `3.2`, `1e-4` | Warrick chord subtraction toggle, odd window mult, and `a`/`b` precision |
| | `compute_auc`, `min_line_snr` | bool / float | `true`, `4.0` | Raw pixel-unit AUC + `auc_ratio_to_control` & SNR confidence scale |
| **Rolling & ESD** | `rolling_frames` | odd int `{1,3,5,7,9,11,13,15}` | `1` (rec. `9` live) | Live rolling profile window size (`1` = single frame) |
| | `rolling_outlier_confidence`, `rolling_max_cull` | float `[0..0.9999]`, int | `0.0` (off), `0` (auto) | Rosner ESD confidence (`0.95` for `N=5`, `0.99` for `N>=7`) |
| | `burst_agg_mode`, `burst_scale_penalty`, `burst_max_scale_dev` | enum / float | `"profile_median"`, `8.0`, `0.06` | Aggregation mode & Phase-2 scale regularization $\lambda_s$ |
| **Display & Crop** | `plot_y_max`, `plot_asinh`, `plot_asinh_cofactor` | float / bool / float | `150.0`, `false`, `5.0` | Passed via `data.display` to `<fia-lfa-plot>` & `<fia-lfa-capture>` |
| | `crop_pad_trans_px`, `crop_pad_long_px` | float (px) | `10.0`, `30.0` | Padding used by `FiaPlot.extractAlignedStripCrop()` |

### 7.2 Universal `ResultPacket` JSON Schema (`schema_version: "1.0"`)

```json
{
  "schema_version": "1.0",
  "meta": { "analyzer_id": "lfa", "version": "0.1.0", "frame_index": 42, "timestamp_ms": 1400.0, "elapsed_ms": 14.2, "width": 960, "height": 640 },
  "status": { "state": "locked", "ok": true, "stable": true, "confidence": 0.98, "codes": [], "message": "Locked" },
  "data": {
    "pose": { "valid": true, "cx": 482.1, "cy": 318.4, "angle_deg": 1.02, "px_per_mm": 14.41, "strip_length_px": 317.0, "strip_width_px": 64.8, "control_norm_x": 0.662 },
    "display": { "plot_y_max": 150.0, "plot_asinh": false, "plot_asinh_cofactor": 5.0, "crop_pad_trans_px": 10.0, "crop_pad_long_px": 30.0 },
    "quality": { "focus_var": 48.2, "glare_fraction": 0.0, "bg_noise_mad": 0.18, "burst_frames": 8, "rolling_buffer_count": 9, "rolling_target": 9, "rolling_culled": 1, "key_frame_index": 39 },
    "control": { "id": "C", "signal": 173.4, "peak_hi": 175.1, "peak_lo": 1.7, "peak_x_mm": 0.0, "left_x_mm": -1.15, "right_x_mm": 1.15, "edges_valid": true, "auc": 3890.5, "matched_response": 62.4 },
    "lines": [
      { "id": "T_A", "signal": 221.5, "ratio_to_control": 1.277, "peak_hi": 223.0, "peak_lo": 1.5, "expected_x_mm": -5.5, "peak_x_mm": -7.60, "left_x_mm": -9.17, "right_x_mm": -6.26, "edges_valid": true, "snr": 443.0, "confidence": 0.85, "auc": 4912.0, "auc_ratio_to_control": 1.263 }
    ]
  },
  "overlays": [ /* guide_axis, guide_tick, strip_box, scan_center, control_line, test_line, test_line_label */ ],
  "vectors": { "x_mm": [...], "raw": [...], "bg": [...], "sig_rel": [...], "smooth": [...] }
}
```

### 7.3 Host Integration Patterns (R Shiny & Smartphone Firebase PWAs)
- **Web Components (`wasm/js/fia-plot.js`):** Drop `<fia-lfa-plot id="live">` and `<fia-lfa-capture id="cap">` directly into any HTML, R Shiny `tags$div(...)`, or Firebase PWA template. Call `live.update(pkt, vectors, liveCrop)` per worker tick (`~0.25 ms`), and on Capture click call `cap.setResult(pkt, videoEl)` + `cap.exportSnapshot()` to send the single compact `{ packet, cropDataUrl }` JSON payload to `Shiny.setInputValue("lfa_capture", snap)` or Firestore/Cloud Storage.
- **Adding Future `IComputer` Analyzers:** Implement `fia::IComputer` (`id()`, `configure()`, `compute()`, `reset()`) composing `fia::tools`, export thin C functions in `wasm/src/`, and reuse `fia-worker.js`, `fia-stream.js`, and `fia-overlay.js` unchanged.

---

## 8. Empirical Validation & Real-World Benchmarks

![Figure 5. 100-Frame Real-World Guided Benchmark & Rolling Positive/Negative Separation](figures/fig5_guided_100_benchmark.png)

### 8.1 100-Frame Real-World Guided vs. Unguided Benchmark (`20 real masters × 5 framing tiers`, `12.2 ms/frame` WASM)

| Benchmark Slice | Frames | Guided GT C-Lock | Unguided GT C-Lock | Gain | Guided Med C-Err | Guided Med Ang-Err |
|---|---:|---:|---:|---:|---:|---:|
| **All 100 Real Frames** *(incl. 5 blue-line)* | 100 | **84/100 (84.0%)** | 52/100 (52.0%) | +32.0% | **3.9 px** | **0.63°** |
| **95 Magenta-Line Frames** *(excl. blue-line)* | 95 | **82/95 (86.3%)** | 48/95 (50.5%) | +35.8% | **3.9 px** | **0.63°** |
| Bare / Open Strips | 35 | **33/35 (94.3%)** | 25/35 (71.4%) | +22.9% | 3.3 px | 0.91° |
| Plastic Cassettes | 65 | **51/65 (78.5%)** | 27/65 (41.5%) | +36.9% | 5.1 px | 0.61° |
| Landscape Viewfinder | 50 | **48/50 (96.0%)** | 33/50 (66.0%) | +30.0% | 3.1 px | 0.63° |
| Tier: Tight ($\pm 1^\circ$, $\sim 1.5\%$) | 20 | **19/20 (95.0%)** | 11/20 (55.0%) | +40.0% | 4.7 px | 0.90° |
| Hard Positive ($T_A \ge C$) | 15 | **12/15 (80.0%)** | 2/15 (13.3%) | **+66.7%** | 8.9 px | 1.28° |

- **Gaussian Test-Line Localization (`test_search_sigma_mm = 3.15`):** Recovered every strong-positive cassette across all 5 framing tiers (`08_siemens_clinitest`: `T_A = 221.3–222.7`, `T/C = 1.28–1.29`, `< 0.3%` CV; `10_oab`: `232.4`; `12_covid_res`: `144.9`; `15_lft`: `41.3`; `16_ireland`: `159.5`; `17_acon`: `175.8`; `19_nadal`: `199.7`) with **`0.0`-count ALS/Warrick parity** and **zero false positives** across all negative strips (`0.5–1.1`).
- **`"magenta"` vs. `"any"` A/B Test:** Provided `+5.0%` Unguided lift (`47 → 52/100`, cutting barcode/text false locks `22 → 19`) while maintaining identical `82/95 (86.3%)` Guided accuracy with 1 fewer wrong lock.

### 8.2 Multi-Frame Rolling Profile, Ultra-Faint LoD & Outlier Benchmarks

| Experiment | Metric | Single Frame ($N=1$) | Separate-Frame Mean ($N=9$) | Registered `ProfileMean` ($N=9$) | Registered `ProfileMedian` / ESD |
|---|---|---:|---:|---:|---:|
| **Real Jitter (5 masters, $\sigma=7$)** | BG Noise MAD ($N=15$) | 0.609 | 0.653 | **0.280** | **0.284** |
| **Ultra-Faint LoD (True $T_A = 3.32$, $\sigma=11$)** | Neg Bias / Faint RMSE / $d'$ | 1.34 / 0.75 / 4.3 | 1.23 / 0.31 / 12.5 | **0.50 / 0.24 / 13.8** | **0.58 / 0.24 / 14.3** |
| **$\pm 5\%$ Z-Breathing Ablation ($N=9$)** | Faint RMSE / Mod RMSE | — | — | **0.23 / 0.96** ($\lambda_s=8$) | vs. `0.43 / 3.13` (shift-only) |
| **1 Glare Outlier ($N=5$ / $N=9$)** | $T_A$ RMSE (Max Err) | — | 3.11 / 1.99 | 3.06 (5.9) / 1.88 (3.3) | **0.29 (0.7) / 0.28 (0.5)** |
| **20-Master Rolling $N=9$ + 1 Smudge** | Medoid Key Clean Rate | — | — | — | **19/19 (100% clean)** |

---

## 9. Reproducibility & Living-Project Workflow

All tests, WASM builds, benchmarks, figures, and this PDF regenerate cleanly from tracked source files:

```bash
make test                                  # Zero-warning C++17 unit, harsh-lighting, 6-trajectory & rolling ESD tests
make wasm && node tests/wasm/test_lfa_wasm.mjs  # Compile ~273 KB WASM & verify <25 ms/frame + Warrick rolling
make eval_guided                           # Rebuild 100 real-photo frames + 20-master rolling catalog
make eval_burst                            # Run 3-study multi-frame jitter, LoD, scale-penalty & outlier suite
make docs                                  # Regenerate R ggplot2 figures + publication PDF (generate_figures.R + build_pdf.mjs)
```
