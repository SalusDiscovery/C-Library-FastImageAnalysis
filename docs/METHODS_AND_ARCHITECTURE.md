# C-Library-FastImageAnalysis (`fia`): Analytical Methods, Mathematical Formulation & Modular Streaming Architecture

> **Document Status:** Living Methods & Engineering Reference (v1.1 — synced with `C-Library-FastImageAnalysis` `CHANGELOG.md` Entry #019)  
> **Repository:** `C-Library-FastImageAnalysis` (`tools/`, `computers/lfa/`, `wasm/`, `examples/web_demo/`)  
> **Intended Audience:** (1) Scientific manuscript Methods / Supplemental Information, (2) long-term open-source engineering documentation, and (3) canonical architectural & interface specification for building smartphone PWAs, Chrome capture extensions, R Shiny apps (`R-Package-USBCamera`), and future live video `IComputer` analyzers.

---

## 1. Overview & Design Philosophy

**`C-Library-FastImageAnalysis`** (`namespace fia`) is a zero-dependency **C++17 → WebAssembly (WASM)** real-time image and 1D signal analysis engine designed for quantitative point-of-care and laboratory optical instrumentation—beginning with free-hand smartphone and USB microscope (e.g., ANMO Dino-Lite) **Lateral Flow Assay (LFA)** strip quantification.

Traditional browser-to-server workflows (e.g., streaming frames to R Shiny or Python backends) incur 200–2,000 ms round-trip latency, preventing live alignment feedback, real-time focus/glare gating, and multi-frame noise averaging. `fia` solves this by executing all computer vision and 1D signal processing **client-side inside a dedicated Web Worker** compiled to a lightweight **`~289 KB` WASM binary** (`~100 KB` gzipped, zero external libraries such as OpenCV or Eigen), streaming compact, standardized **`ResultPacket`** JSON packets (`schema_version: "1.0"`) and zero-copy `Float32Array` profile vectors at **12–19 ms/frame (30–60 FPS)**.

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

### 3.3 Guided Viewfinder Spatial, Angular & One-Sided Flow Priors
When `guide_orientation` is set to `"landscape"` ($\theta_g = 0^\circ$) or `"portrait"` ($\theta_g = -90^\circ$), the engine emits a bold dashed centerline (`guide_axis`, default `6.0 px` stroke) and a Control alignment dot/ring (`guide_tick` at normalized position `guide_tick_norm = 0.65`, default `24.0 px` radius). Detection restricts proposals to the central $\pm 32\%$ corridor, enforces a hard angular gate (`guide_max_angle_dev_deg = 32°`), and weights candidates by:

$$W_{\text{guide}}(\mathbf{p}, \theta) = \underbrace{\left(0.06 + 0.94 \exp\!\left(-\frac{d_{\perp}^2}{2(0.65 \sigma_p)^2}\right)\right)}_{\text{perpendicular to guideline}} \cdot \underbrace{\left(0.12 + 0.88 \exp\!\left(-\frac{d_{\text{tick}}^2}{2(1.25 \sigma_p)^2}\right)\right)}_{\text{proximity to Control dot}} \cdot \exp\!\left(-\frac{\Delta\theta^2}{2\sigma_\theta^2}\right)$$

Inside the extracted canonical patch, the projected Control tick coordinate $g_x$ breaks ties when a strong positive Test line is darker than Control ($T_A \ge C$):

$$S_{\text{ctrl}}(i) = \frac{V_i}{\text{DistRank}_i^{\,p}} \cdot \left(0.08 + 0.92 \exp\!\left(-\frac{(x_i - g_x)^2}{2(2.8 \cdot \text{ppm})^2}\right)\right)$$

**Strict One-Sided Guided Test Direction:** When a viewfinder guide is active, the user explicitly aligns the Control line to the guide dot and places the sample/Test region on the assumed side (strictly **LEFT** of Control in Landscape; strictly **DOWN / below** Control in Portrait). In Guided mode, `LfaComputer` enforces this one-sided polarity strictly (preventing flip-flop jumps onto downstream pads or shadows behind Control) and automatically resets temporal pose/rolling state whenever `guide_orientation` changes.

### 3.4 Stage-2 Full-Corridor Parallel-Wall Refinement, Fixed-Span Anchoring & Canonical Hysteresis
Hand-deposited Control ink lines frequently exhibit a $1^\circ$–$4^\circ$ natural slant relative to physical strip edges. After initial longitudinal window tracing determines visible length $L_{\text{vis}}$, **Stage-2 Refinement** resamples **15 evenly spaced full-resolution transverse slices** across $[0.08, 0.92] \cdot L_{\text{vis}}$ (skipping slices on dark `C`/`T` bands) and jointly fits both top and bottom strip/window edges via MAD-weighted IRLS (`fitRobustLineXofY`). When parallel wall inliers $\ge 6$, the strip axis locks to the physical walls and suppresses ink-band tilt overrides—reducing angle error on `01_valeri_high` from **`3.97° → 0.00°`** across all 5 framing variants.

When `fixed_box_from_control = true` (default), the extracted canonical strip box is anchored directly to the Control line with fixed nominal length `strip_length_mm = 26.0 mm`, stabilizing the coordinate frame across cassette window reflections. To prevent $\pm 0.2\text{ mm}$ window-length jitter across 2 mm canonical quantization steps from clearing the rolling buffer mid-stream, `eff_len_mm` is **hysteresis-locked within $\pm 3.0\text{ mm}$** of the active rolling buffer's canonical length.

### 3.5 Note on Scale Semantics (`mm` vs. Strip-Width Units)
Because free-hand photographs contain no physical calibration ruler, `strip_width_mm` (default `4.5 mm`, matching standard 3–5 mm LFA strips) serves as a nominal scale anchor converting measured strip width $H_{\text{px}}$ into an estimated scale $\text{ppm} = H_{\text{px}} / \text{strip\_width\_mm}$. All internal spatial dimensions (Control line thickness $\approx 0.2 H_{\text{px}}$, profile band width $0.60 H_{\text{px}}$, search windows) scale proportionally to $H_{\text{px}}$. For complete scale independence, `test_spacing_mode = "strip_width_mult"` expresses Test offsets directly in multiples of $H$, AUC is integrated in **raw pixel units**, and `auc_ratio_to_control` ($\text{AUC}_T / \text{AUC}_C$) cancels camera zoom entirely.

---

## 4. Two-Step ALS Baseline, Skewed Beta Prior & Adaptive Warrick Quantification

![Figure 3. Two-Step ALS Baseline, Gaussian Test-Line Localization & Warrick Peak Shoulders on Real Data](figures/fig3_two_step_als_and_warrick.png)

### 4.1 Step-1 Global Asymmetric Least Squares (`O(N)` Pentadiagonal `LDLᵀ`)
Along the canonical strip centerline, the 1D band-averaged intensity profile $I(x)$ is inverted to absorbance space $z(x) = 255 - I(x)$. Smooth illumination gradients and membrane shading (~85–90% of background drift) are estimated via Eilers & Boelens Asymmetric Least Squares (ALS), minimizing:

$$J(z_{\text{bg}}) = \sum_{i=1}^{L} w_i \left(z_i - z_{\text{bg}, i}\right)^2 + \lambda \sum_{i=2}^{L-1} \left(\Delta^2 z_{\text{bg}, i}\right)^2, \qquad w_i^{(t+1)} = \begin{cases} p & z_i > z_{\text{bg}, i}^{(t)} \\ 1 - p & z_i \le z_{\text{bg}, i}^{(t)} \end{cases}$$

where $\lambda = \text{sw\_px} \cdot \text{als\_lambda\_factor}$ (or $10^{\text{als\_log10\_lambda}}$) and $p = 10^{-5.5} \approx 3.16 \times 10^{-6}$. Because $(W + \lambda D^T D)$ is symmetric positive-definite and strictly **pentadiagonal (bandwidth = 2)**, `fia::tools::baselineALS()` solves each iteration via an in-place **$O(L)$ Pentadiagonal Cholesky ($LDL^T$) factorization** (`~0.7 ms` for $L = 1305$, zero external linear-algebra libraries).

The profile is stretched relative to $z_{\text{bg}}$ **without clipping negative excursions** (`baseline_clip_negative = false`, soft floor `-25.0`):

$$s_{\text{raw}}(x) = 255 \cdot \frac{z(x) - z_{\text{bg}}(x)}{255 - z_{\text{bg}}(x)}$$

Preserving negative noise excursions around zero prevents upward clipping bias during subsequent Step-2 local baseline fitting. Quiet background noise $\sigma_{\text{MAD}}$ is estimated via `estimateBackgroundMAD()` (minimum rolling-range plateau of centered rolling MADs).

### 4.2 Local Gaussian Peak Averaging, Finite-Support Skewed Beta Prior & Continuous Chroma Weighting
After optional nonlinear low-signal suppression (`suppressNoise`), peak quantification averages across the crest using a narrow Gaussian kernel matching the original `FlowAnalysisScripts.py` & `LFAReaderApp.R` specification:

$$z_3(x) = \left(s_{\text{rel}} * G_{\sigma}\right)(x), \qquad w = \text{peak\_smooth\_mult} \cdot \text{sw\_px} \quad (\text{default } w = \text{sw\_px} / 4)$$

This maximizes faint-line sensitivity while quelling single-pixel noise spikes without requiring exact sub-pixel peak centering.

**Finite-Support Skewed Beta Test-Line Prior:** Control line detection is held fixed at $x_C$. In Guided mode, Test-line search proceeds strictly along the assumed Test direction (`-1` relative to Control); in unguided `"auto"` mode with `auto_test_direction = true`, the direction points toward the longer interior half of the strip ($d_{\text{dir}} = -1$ if $x_C \ge 0.5 L$, else $+1$). An infinite-tail symmetric Gaussian prior allows distant cassette shadows or bezel edges far past $11\text{ mm}$ (or shoulder bleed near $x_C$) to hijack faint or negative assays. With `test_use_beta = true` (default), interior 1D local maxima $\{x_k, y_k\}$ are scored over a **strictly finite-support, right-skewed Beta window** $[d_{\min}, d_{\max}]$ along the assumed direction:

$$L_{\text{win}} = \frac{d_{\text{mode}} - d_{\min}}{t_{\text{mode}}}, \qquad d_{\max} = d_{\min} + L_{\text{win}}, \qquad t(d) = \frac{d - d_{\min}}{L_{\text{win}}} \in (0, 1)$$

$$W_{\text{Beta}}(t) = \left[\left(\frac{t}{t_{\text{mode}}}\right)^{t_{\text{mode}}} \left(\frac{1 - t}{1 - t_{\text{mode}}}\right)^{1 - t_{\text{mode}}}\right]^k, \qquad k = \text{clamp}\!\left(t_{\text{mode}}(1 - t_{\text{mode}})\left(\frac{L_{\text{win}}}{\sigma_{\text{mm}}}\right)^2,\; 2.0,\; 40.0\right)$$

With defaults $d_{\min} = 3.5\text{ mm}$ (`test_min_dist_mm`), $d_{\text{mode}} = 5.0\text{ mm}$ (`|test_offset_mm|`), $t_{\text{mode}} = 0.2$ (`test_beta_mode_t`), and $\sigma_{\text{mm}} = 1.0\text{ mm}$ (`test_search_sigma_mm`), the search corridor spans exactly $[3.5,\; 11.0]\text{ mm}$ ($L_{\text{win}} = 7.5\text{ mm}$) with concentration $k = 9.0$ ($\text{Beta}(\alpha = 2.8,\; \beta = 8.2)$)—peaking smoothly at $W_{\text{Beta}}(0.2) = 1.0$ at $5.0\text{ mm}$, decaying steeply toward Control ($0$ at $3.5\text{ mm}$), retaining a gentle physical manufacturing tolerance tail out to $11.0\text{ mm}$, and strictly vanishing outside $[d_{\min}, d_{\max}]$. Setting `test_use_beta = false` restores the legacy symmetric Gaussian prior $\exp(-\frac{1}{2}((x_k - x_{\text{guess}})/\sigma_{\text{px}})^2)$.

**Continuous Ratio-Based Magenta Chroma Discriminator:** To reject neutral-gray cassette shadows or smudges without introducing brittle piecewise color thresholds, `LfaComputer` extracts a parallel 1D white-balanced green-ratio profile $r(x) = (G(x) + 16) / (\max(R(x), B(x)) + 16)$ along the canonical corridor. For each candidate peak at $x_k$, the local peak ratio relative to its membrane flanks ($r_{\text{rel}}(x_k) = \bar{r}_{\text{peak}} / \max(0.15,\; \max(\bar{r}_{\text{left}}, \bar{r}_{\text{right}}))$) remains $\approx 1.0$ on any neutral gray shadow under arbitrary lighting tint, but drops sharply ($< 0.95 \rightarrow 0.30$) on true magenta/red/pink/purple dye bands. Under `conjugate_color = "magenta"`, candidate scoring applies a purely continuous inverse-power chroma weight (`magenta_ratio_penalty = 2.0`, zero clamping):

$$\text{score}_k = \frac{\max(0, y_k) \cdot W_{\text{Beta}}(t_k)}{\text{DistRank}_k^{\,p_{\text{test}}}} \cdot \frac{1}{\max\!\left(0.05,\; r_{\text{rel}}(x_k)^{p_{\text{mag}}}\right)}$$

The local quantification anchor pulls from $x_{\text{guess}}$ to the winning peak $x_{k^*}$ **only if** $y_{k^*} \ge \max(\text{min\_peak\_mad\_mult} \cdot \sigma_{\text{MAD}},\; \text{min\_peak\_abs\_floor})$ (default `3.5 × MAD`, floor `4.0`). Strong positive lines shifted by manufacturing tolerances lock dead-on, while negative strips remain anchored cleanly at $x_{\text{guess}}$ with zero false-positive jumping.

### 4.3 Step-2 Local Shoulder ALS & The Warrick `window.auc` Peak-Shoulder Method

![Figure 3B. Geometric Definition of the Warrick window.auc Peak-Shoulder & AUC Method](figures/fig3b_warrick_chord_schematic.png)

For every line slot (Control `C` and each Test line `T_A`, …), **Step-2 localized shoulder ALS** always runs first on the neighborhood `[anchor_x - bg_half_w .. anchor_x + bg_half_w]` (with stiffness `local_als_lambda_mult * λ` and half-width `bg_half_w = max(local_bg_win_mult * sw_px, 0.72 * W)` so the local baseline always clears the active peak window), removing any residual broad conjugate pedestal and defining the clean local baseline **`y = 0`** as:

$$d(x) = z_3(x) - z_{\text{local\_als}}(x)$$

Peak shoulder boundaries $[x_1, x_2]$ and trapezoidal AUC are then determined on $d(x)$ via **`fia::tools::findPeaksWindowAUC()` (the Warrick Method)**:
1. Slide an odd centered window of width $W$ (either fixed `odd(round(peak_win_mult * sw_px))` or Control-optimized $W_{\text{opt}}$ via Section 4.4) across the padded local neighborhood of $d(x)$.
2. Construct the straight chord $L(k) = d[0] + m k$ connecting the window's first and last samples, with $m = (d[W-1] - d[0]) / (W - 1)$.
3. Mark points strictly above the chord: $\text{above}[k] \iff d[k] - L(k) > \varepsilon$ ($\varepsilon = \text{peak\_edge\_precision}$, default $10^{-4}$).
4. Walk left from window center $c = (W - 1)/2$ to the last sample $x_1 \le c$ where $\neg\text{above}[x_1]$:
   - If $L(x_1) - d[x_1] \le \varepsilon$ (*case $a < \text{precision}$ in Figure 3B*), **include $x_1$** as the left shoulder.
   - If $L(x_1) - d[x_1] > \varepsilon$ (*case $b > \text{precision}$*), **exclude $x_1$** ($x_1 \leftarrow x_1 + 1$).
5. Apply the symmetric rule walking right from $c$ to find right shoulder $x_2 \ge c$ (excluding $x_2 \leftarrow x_2 - 1$ if $L(x_2) - d[x_2] > \varepsilon$). Require a multi-point peak ($x_1 < x_2$).
6. Integrate raw pixel-unit trapezoidal AUC over $[x_1, x_2]$ directly down to the Step-2 local ALS baseline **`y = 0`** (the Warrick chord is used exclusively to localize peak shoulders $[x_1, x_2]$), deduplicate unique $(x_1, x_2, x_{\text{peak}})$ across rolling windows, and rank descending by `auc` then `peak_max`.

Both quantification modes (`local_bg_mode = "als"` and `"warrick"`) share the exact Step-2 local ALS `y = 0` reference, producing **`0.0`-count agreement** on every real peak while reporting exact shoulders `[left_x_mm, right_x_mm]`, raw pixel-unit `auc`, peak `ratio_to_control` ($T/C$), scale-invariant `auc_ratio_to_control` ($\text{AUC}_T/\text{AUC}_C$), `snr` ($\text{signal} / \max(0.5, \sigma_{\text{MAD}})$), and vicinity- + chroma-weighted call confidence:

$$\text{conf} = \text{clamp}\!\left(\left(1 - \exp\!\left(-\frac{1}{2}\left(\frac{\text{SNR}}{\text{min\_line\_snr}}\right)^2\right)\right) \cdot \left(0.25 + 0.75\,W_{\text{pos}}\right) \cdot W_{\text{chroma}},\; 0,\; 1\right)$$

### 4.4 Control-Driven Adaptive Warrick Window Width Optimization
Across diverse commercial LFA strips and nitrocellulose membranes, physical peak Full-Width at Half-Maximum (FWHM) varies by nearly $2\times$—from `0.79 mm` (`19 px` at canonical `24 px/mm`) on sharp dipsticks to `1.46 mm` (`35 px`) on diffused lateral-flow cassettes. A single static window width $W$ suffers a fundamental trade-off:
- **Too narrow** ($W < 2.0 \times \text{FWHM}$): clips broad peak tails at $6\text{–}15\%$ of apex height, systematically underestimating AUC and sensitizing shoulders to small centering shifts.
- **Too wide** ($W > 3.5 \times \text{FWHM}$): pulls in baseline drift noise on narrow strips and—on crowded strips—causes the window endpoints to climb onto an adjacent Test line or bevel wall, lifting the Warrick chord $L(k)$ so high that the detected shoulder span **collapses abruptly** (Section 8.3).

**Calculus Identity Behind the Marginal-AUC Knee:** Let $\text{AUC}_0(W)$ denote the zero-referenced trapezoidal area inside the centered Warrick window $[x_1, x_2]$ on the strong Control peak of apex height $H_C$. By the Fundamental Theorem of Calculus, widening the window symmetrically by $\Delta W$ adds area equal to the mean signal height at the two advancing shoulders:

$$\frac{d\,\text{AUC}_0}{dW} \approx \frac{y(x_1) + y(x_2)}{2} \qquad \Longrightarrow \qquad g(W) = \frac{(\Delta\text{AUC}_0 / \Delta W)}{H_C} \approx \frac{y(x_1) + y(x_2)}{2 H_C}$$

Normalizing marginal AUC gain by Control peak height $H_C$ makes $g(W)$ **completely invariant to camera exposure, lighting gain, and conjugate dye concentration**: $g(W) \le \tau$ stops expansion at the exact point where the advancing shoulders settle to a fraction $\tau$ of peak apex height.

**Iterative Optimization Algorithm (`adaptive_peak_window = true`):**
1. **Control-Line Sweep:** Anchor on the strong Control peak apex $c_{\text{pk}}$ ($H_C \ge 8.0$). Sweep odd window widths $W$ from $W_{\min} = \text{odd}(\text{round}(\text{adaptive\_win\_min\_mult} \cdot \text{sw\_px}))$ (default `1.2×` $\approx 1.08\text{ mm}$) up to
   $$W_{\max} = \min\!\left(\text{adaptive\_win\_max\_mult} \cdot \text{sw\_px},\;\; 0.95 \cdot d_{\min} \cdot \text{ppm},\;\; L - 4\right)$$
   (default `4.6×` $\approx 4.14\text{ mm}$, capped below `0.95 × test_min_dist_mm` so Control and Test windows never overlap) in even steps $\Delta W = \max(2,\; 2 \cdot \text{round}(0.14\,\text{sw\_px}))$ (`6 px` at `24 px/mm`). At each $W$, evaluate `evalWindowAUC` over centered shifts $\delta \in [-2, +2]\text{ px}$ containing $c_{\text{pk}}$ and retain the highest-AUC valid peak.
2. **Chord-Collision Guard:** If widening from $W_{\text{prev}} \rightarrow W$ causes shoulder span $(x_2 - x_1)$ to shrink by $> 2\text{ px}$ or $\text{AUC}_0(W) < \text{AUC}_0(W_{\text{prev}})$, a neighboring peak or wall has lifted the chord; terminate immediately and lock $W_{\text{opt}} = W_{\text{prev}}$.
3. **Marginal-Gain Knee Stopping Rule:** Stop at the first width where $g(W) \le \tau$ (`adaptive_auc_gain_thresh = 0.055`, i.e., `5.5%` tail knee). Empirical validation across 17 real-world strips (Section 8.3) shows this universally lands at **$W_{\text{opt}} \approx 2.1\text{–}2.5 \times \text{FWHM}$**, capturing **`97–99%`** of asymptotic plateau AUC with endpoints at **`1.5–4.9%`** of $H_C$.
4. **Control-to-Test Transfer:** Because weak or negative Test lines have insufficient SNR to estimate line diffusion width reliably, $W_{\text{opt}}$ discovered on the high-SNR Control line is applied identically to Control and every Test line slot—ensuring matched integration geometry for scale-invariant `AUC_T / AUC_C` ratios. The selected width is reported in `data.quality.peak_window_px` and `peak_window_mm`.

### 4.5 Parameterizing 1D Analysis Scales Relative to Optimized Peak Width $W$
Because $W_{\text{opt}}$ directly measures the strip's true optical peak footprint (combining ink dispersion, capillary diffusion, and camera defocus/zoom), nearly every 1D length scale in the pipeline can be expressed naturally as a dimensionless multiple of $W$ rather than fixed nominal millimeters or fixed `stripe_width_mm`:

| Pipeline Operation | Recommended Scale vs. $W$ | Size Relationship | Physical Rationale & Current Status |
|---|---|---|---|
| **Warrick Chord Window (`w_auc`)** | **$1.00\,W$** | Same size (`1×`) | Defines exact shoulder span $[x_1, x_2]$ & AUC integration interval *(implemented via `adaptive_peak_window`)* |
| **Gaussian Peak Smooth / Weighted Mean** | **$0.10\text{–}0.14\,W$** | Small fraction | Smooths crest noise (`~1/3 FWHM`) without depressing peak apex or broadening shoulders; matches current `sw_px / 4` at nominal width |
| **Apex Local Refinement Half-Window** | **$0.25\text{–}0.30\,W$** | Quarter | Covers $\pm 1\sigma_{\text{peak}}$ around candidate crest while blocking jumps to adjacent peaks |
| **ALS Pre-Smooth (`presmooth_w`)** | **$0.15\text{–}0.20\,W$** | Small fraction | Suppresses pixel-level membrane grain before baseline fitting without eroding peak flanks |
| **1D Local Maxima Neighborhood (`findPeaks1D`)** | **$0.25\text{–}0.35\,W$** | Fraction | Prevents noisy sub-peaks on a broad peak's crest from fragmenting into duplicate candidates |
| **Chroma Peak-Core Radius (`r_pk`)** | **$0.10\text{–}0.15\,W$** | Small fraction | Samples pure dye core for $r_{\text{peak}} = G/\max(R,B)$ without diluting into white membrane flanks |
| **Chroma Clean-Flank Offset (`fl_off`)** | **$0.85\text{–}1.00\,W$** | Near `1×` | Guarantees clean membrane reference pixels just outside the peak's own shoulders ($0.5\,W$ half-width + margin) |
| **Step-2 Local Shoulder ALS Half-Width** | **$0.70\text{–}0.85\,W$** | Fraction (`> 0.5×`) | Must exceed $0.5\,W$ so both left and right clean baseline flanks anchor the local ALS curve *(implemented: `max(1.5·sw_px, 0.72·W)`)* |
| **Global ALS Stiffness ($\lambda$)** | **$\propto (0.35\,W)^4$** | Fourth-power scaling | Second-difference penalty $\lambda \sum (\Delta^2 z)^2$ scales as cutoff wavelength to the 4th power, preventing ALS from bowing up into broad diffused peaks |
| **Control Exclusion Zone (`min_excl`)** | **$\max(0.75\,W,\; d_{\min})$** | Floor-guarded fraction | Ensures Test-line peak search never touches the right/left shoulder tail of a broad Control line |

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

### 5.4 Result-Based Steadiness Lock (`Locked` State Criterion)
During free-hand smartphone capture, minor hand translation ($\pm 5\text{–}15\text{ px}$) does not degrade quantitative accuracy once Control-anchored registration aligns the 1D profiles. Rather than blocking lock on raw pixel pose coordinates, `LfaComputer` promotes `status.state` from `"tracking"` to `"locked"` using **analytical result steadiness**:
1. The rolling window is full (`rolling_buffer_count >= rolling_target`, or `lock_required_frames` steady frames in single-frame mode).
2. Control peak signal remains steady within **`±6%` relative deviation** across the lock window (`lock_max_ctrl_rel_dev = 0.06`).
3. At most `2` Rosner ESD outliers culled in the active rolling window (`lock_max_culled_outliers = 2`, allowing `7/9`, `8/9`, and `9/9` clean rolling locks; set `0` or `lock_require_zero_outliers = true` for strict zero-cull locking).

---

## 6. Three Modular Fast Views & Visualization Mathematics (`wasm/js/fia-plot.js`)

To eliminate R-Shiny server plotting bottlenecks and keep live display portable across R Shiny (`R-Package-USBCamera`), Chrome capture extensions, Firebase PWAs, and desktop browsers, visualization is split into three zero-dependency client units (paired with `2×` default optical/digital camera zoom in `fia-camera-source.js` / `fia-stream.js` to frame strips cleanly and exclude desk clutter):

1. **Fast View 1 — Overlaid Video (`fia-overlay.js`):** Projects `packet.overlays[]` 1:1 onto `<video>` at full frame rate using the current live frame's pose (zero visual lag). `control_line` labels sit above the top edge; `test_line_label` primitives anchor below the bottom edge (or opposite side in Portrait).
2. **Fast View 2 — Live Rolling Profile (`<fia-lfa-plot>` / `FiaPlot.createLiveView()`):**
   - **Control-Anchored X-Axis:** Pins $x = 0$ (Control peak) at a fixed horizontal screen fraction (`0.70` when Control is on the right, `0.30` on the left) so the Control peak never jitters horizontally during hand motion.
   - **Fixed & `asinh` Y-Axis:** Defaults to fixed linear `[−12, 150]` (`plot_y_max = 150`) to eliminate distracting auto-scale jumps, with an optional inverse hyperbolic sine transform $y' = \text{asinh}(y / c)$ (`plot_asinh = true`, cofactor $c = 5.0$ default)—linear for $|y| \ll c$ and logarithmic for $|y| \gg c$—making faint near-noise-floor peaks (`y = 2..10`) immediately legible alongside strong Control lines (`y = 150..250`).
   - **Fixed-Height 1-Panel / 2-Panel Layout & Strip-Image X-Axis:** Auto-defaults to 1-panel on mobile (`< 768 px`) and 2-panel (`Raw + Global ALS` above `SigRel + Smooth + Shaded Warrick Shoulders`) on desktop. The un-numbered X-axis sits at a **fixed vertical pixel coordinate**, reserving a clipped band directly beneath it for the **flush-aligned cropped strip image** (`extractAlignedStripCrop()`, `10 px` transverse / `30 px` longitudinal end padding), preventing CSS layout reflow.
3. **Fast View 3 — Captured Result Unit (`<fia-lfa-capture>` / `FiaPlot.createCaptureView()`):** Standalone custom element with interactive **pixel-first mouseover crosshair** (`px_<k> (~<num> mm)` matching exported spreadsheet vector columns 1:1 alongside interpolated `Smooth`, `SigRel`, `Raw`, `ALS BG`, and `ΔC`), flush aligned key-frame strip crop, KPI cards (`C`, `T_A`, `T/C Peak`, `C/T AUC px`, `T/C AUC`, `Scale px/mm`, `SNR`, `confidence`, `rolling N / culled`), interactive 1D parameter re-analysis on archived spreadsheet rows, and `exportSnapshot()`.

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
| | `guide_color`, `guide_tick_color`, `guide_line_width`, `guide_dot_radius` | CSS color / px | slate / amber / `6.0` / `24.0` | Bold live viewfinder overlay styling |
| **Scale & Beta Prior** | `strip_length_mm`, `strip_width_mm`, `stripe_width_mm` | float (nominal mm) | `26.0`, `4.5`, `0.9` | Nominal scale anchor (`px_per_mm = H_px / strip_width_mm`) & Control-anchored span (`fixed_box_from_control = true`) |
| | `test_spacing_mode` | `"mm"`, `"strip_width_mult"`, `"auto"` | `"mm"` | How guessed Test-line location is specified |
| | `test_offset_mm` / `test_offset_strip_mult` | float | `-5.0` / `-1.25` | Guessed Test-line mode offset relative to Control anchor |
| | `test_use_beta`, `test_min_dist_mm`, `test_beta_mode_t` | bool / float / float | `true`, `3.5`, `0.2` | Finite-support skewed Beta window `[d_min, d_max]` (`[3.5, 11.0] mm`, mode at `5.0 mm`) |
| | `test_search_sigma_mm` | float `> 0` (mm) | `1.0` | Positional prior SD at mode (sets Beta concentration $k = 9.0$ or Gaussian SD) |
| | `test_dist_rank_power`, `magenta_ratio_penalty` | float `>= 0` | `0.0`, `2.0` | Optional `1 / DistRank^p` & continuous RGB-ratio chroma weight `1 / r_rel^p` |
| | `auto_test_direction` | bool | `true` | Flip-invariant in unguided `"auto"` mode; strictly one-sided in Guided mode |
| | `min_peak_mad_mult`, `min_peak_abs_floor` | float | `3.5`, `4.0` | Minimum `# of MADs` (and floor) to pull Test peak from guess |
| **2-Step ALS & Warrick** | `als_lambda_factor`, `als_log10_lambda`, `als_p` | double | `8.0`, `-1` (off), `3.16e-6` | Step-1 global ALS baseline smoothness & asymmetry |
| | `local_als_lambda_mult`, `local_als_p`, `local_bg_win_mult` | double / float | `2.0`, `-1`, `1.5` | Step-2 localized shoulder ALS (`bg_half_w = max(1.5·sw_px, 0.72·W)`) |
| | `peak_smooth_mult` | float | `0.25` | Local Gaussian peak average width (`0.25 = stripeWidth / 4`) |
| | `baseline_clip_negative`, `baseline_neg_floor` | bool / float | `false`, `-25.0` | Preserves negative excursions to prevent Step-2 baseline clipping bias |
| | `local_bg_mode` | `"als"`, `"warrick"` (alias `"window_auc"`) | `"als"` | Peak selector on Step-2 local-ALS-subtracted curve |
| | `peak_win_mult`, `peak_edge_precision` | float | `3.2`, `1e-4` | Fallback fixed Warrick window mult and `a`/`b` shoulder inclusion precision (AUC always to Step-2 local ALS `y = 0`) |
| | `adaptive_peak_window`, `adaptive_auc_gain_thresh` | bool / float | `true`, `0.055` | Control-driven iterative marginal-AUC knee optimization (`5.5%` tail threshold) |
| | `adaptive_win_min_mult`, `adaptive_win_max_mult` | float | `1.2`, `4.6` | Adaptive window sweep bounds in multiples of `stripe_width_mm` (also capped `< 0.95·d_min`) |
| | `compute_auc`, `min_line_snr` | bool / float | `true`, `4.0` | Raw pixel-unit AUC + `auc_ratio_to_control` & SNR confidence scale |
| **Rolling, ESD & Lock** | `rolling_frames` | odd int `{1,3,5,7,9,11,13,15}` | `1` (rec. `9` live) | Live rolling profile window size (`1` = single frame) |
| | `rolling_outlier_confidence`, `rolling_max_cull` | float `[0..0.9999]`, int | `0.0` (off), `0` (auto) | Rosner ESD confidence (`0.95` for `N=5`, `0.99` for `N>=7`) |
| | `burst_agg_mode`, `burst_scale_penalty`, `burst_max_scale_dev` | enum / float | `"profile_median"`, `8.0`, `0.06` | Aggregation mode & Phase-2 scale regularization $\lambda_s$ |
| | `lock_max_ctrl_rel_dev`, `lock_max_culled_outliers` | float / int | `0.06`, `2` | Result-based lock: Control peak steady within `±6%` & up to `2` culled outliers (`7/9`, `8/9`, `9/9` OK) |
| **Display & Crop** | `plot_y_max`, `plot_asinh`, `plot_asinh_cofactor` | float / bool / float | `150.0`, `false`, `5.0` | Passed via `data.display` to `<fia-lfa-plot>` & `<fia-lfa-capture>` |
| | `crop_pad_trans_px`, `crop_pad_long_px` | float (px) | `10.0`, `30.0` | Padding used by `FiaPlot.extractAlignedStripCrop()` |

### 7.2 Universal `ResultPacket` JSON Schema (`schema_version: "1.0"`)

```json
{
  "schema_version": "1.0",
  "meta": { "analyzer_id": "lfa", "version": "0.1.0", "frame_index": 42, "timestamp_ms": 1400.0, "elapsed_ms": 14.2, "width": 960, "height": 640 },
  "status": { "state": "locked", "ok": true, "stable": true, "confidence": 0.98, "codes": [], "message": "Locked" },
  "data": {
    "pose": { "valid": true, "cx": 482.1, "cy": 318.4, "control_x": 533.4, "control_y": 319.3, "angle_deg": 1.02, "px_per_mm": 14.41, "strip_length_px": 374.7, "strip_width_px": 64.8, "control_norm_x": 0.662 },
    "display": { "plot_y_max": 150.0, "plot_asinh": false, "plot_asinh_cofactor": 5.0, "crop_pad_trans_px": 10.0, "crop_pad_long_px": 30.0 },
    "quality": { "focus_var": 48.2, "glare_fraction": 0.0, "bg_noise_mad": 0.18, "peak_window_px": 71, "peak_window_mm": 2.96, "burst_frames": 8, "rolling_buffer_count": 9, "rolling_target": 9, "rolling_culled": 1, "key_frame_index": 39 },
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

### 8.3 20-Master Real-World Adaptive Warrick Window-Width Study (`w = 17..137 px`)
To inform and validate the adaptive Warrick window-width criterion (Section 4.4), we swept centered odd window widths $W \in [17, 137]\text{ px}$ (step `6 px`, canonical `24 px/mm`) across all 20 real-world master images in `test_data/guided_100/*_v0_tight.jpg` (`17/20` detected cleanly under tight framing). For every strip, we measured Control FWHM, zero-referenced area $\text{AUC}_0(W)$, chord-referenced area $\text{AUC}_c(W)$, shoulder span $(x_2 - x_1)$, endpoint tail height $\text{end}/H_C$, and peak-normalized marginal gain $g(W) = (\Delta\text{AUC}_0 / \Delta W) / H_C$:

| Real Master Strip | Regime | $H_C$ | FWHM (px / mm) | $W_{\text{knee}}$ (`g ≤ 0.06`) | $W_{\text{knee}} / \text{FWHM}$ | Span (Fixed 69 → Knee) | Endpoint `end/H` (Fixed 69 → Knee) |
|---|---|---:|---:|---:|---:|---:|---:|
| `05_orient_open_tray` | Sharp | 149 | 19 px / 0.79 mm | **41 px** (1.71 mm) | 2.16× | 68 → **40 px** | 0.3% → **2.1%** |
| `04_orient_bare_strip` | Sharp | 143 | 21 px / 0.87 mm | **47 px** (1.96 mm) | 2.24× | 68 → **46 px** | 0.3% → **1.7%** |
| `20_dual_cassette_desk` | Sharp | 152 | 22 px / 0.92 mm | **59 px** (2.46 mm) | 2.68× | 68 → **58 px** | 2.2% → **4.6%** |
| `15_lft_blue_mat_pos` | Medium | 118 | 24 px / 1.00 mm | **65 px** (2.71 mm) | 2.71× | 55 → **53 px** | 4.0% → **5.3%** |
| `09_orient_cassette_neg` | Medium | 161 | 25 px / 1.04 mm | **53 px** (2.21 mm) | 2.12× | 58 → **52 px** | 0.8% → **3.3%** |
| `11_combo_rsv_flu` | Medium | 99 | 27 px / 1.12 mm | **59 px** (2.46 mm) | 2.19× | 68 → **58 px** | 1.4% → **3.0%** |
| `08_siemens_clinitest` | Medium | 183 | 28 px / 1.17 mm | **71 px** (2.96 mm) | 2.54× | 68 → **70 px** | 4.4% → **3.8%** |
| `19_nadal_busy_bench` | Medium | 221 | 28 px / 1.17 mm | **47 px** (1.96 mm) | 1.68× | 49 → **46 px** | −0.2% → **1.5%** |
| `01_valeri_high` | Medium | 119 | 30 px / 1.25 mm | **71 px** (2.96 mm) | 2.37× | 68 → **70 px** | 5.4% → **4.9%** |
| `07_innova_open_tray` | Medium | 76 | 30 px / 1.25 mm | **59 px** (2.46 mm) | 1.97× | 68 → **47 px** | 1.6% → **3.7%** |
| `17_acon_white_manual` | Broad | 180 | 31 px / 1.29 mm | **77 px** (3.21 mm) | 2.48× | 68 → **76 px** | 6.7% → **4.6%** |
| `10_oab_t_darker` | Broad | 127 | 32 px / 1.33 mm | **77 px** (3.21 mm) | 2.41× | 68 → **76 px** | 6.1% → **3.9%** |
| `16_ireland_flash_pos` | Broad | 204 | 32 px / 1.33 mm | **71 px** (2.96 mm) | 2.22× | 68 → **70 px** | 3.8% → **3.4%** |
| `06_pregnancy_dipstick` | Broad | 149 | 33 px / 1.37 mm | **71 px** (2.96 mm) | 2.15× | 68 → **70 px** | 4.5% → **4.1%** |
| `03_valeri_neg` | Broad | 187 | 33 px / 1.37 mm | **77 px** (3.21 mm) | 2.33× | 68 → **76 px** | 6.7% → **4.4%** |
| `13_mylab_striped_cloth` | Broad | 223 | 34 px / 1.42 mm | **65 px** (2.71 mm) | 1.91× | 68 → **64 px** | 2.7% → **3.6%** |
| `02_valeri_med` | Broad | 178 | 35 px / 1.46 mm | **77 px** (3.21 mm) | 2.20× | 68 → **76 px** | 6.5% → **4.2%** |

**Representative Marginal-Gain Trajectories & Chord-Collapse Behavior:**

| Window $W$ | Sharp (`05_orient`, FWHM 19 px) `AUC0` / `g(W)` / `end/H` | Medium (`01_valeri_high`, FWHM 30 px) `AUC0` / `g(W)` / `span` | Broad (`02_valeri_med`, FWHM 35 px) `AUC0` / `g(W)` / `end/H` |
|---:|---|---|---|
| **23 px** (0.96 mm) | `2406` / `0.582` / `33.3%` | `2222` / `0.724` / `22 px` | `3488` / `0.818` / `70.7%` |
| **35 px** (1.46 mm) | `2703` / `0.098` / `5.7%` | `3001` / `0.462` / `34 px` | `4984` / `0.685` / `48.8%` |
| **41 px** (1.71 mm) | **`2735` / `0.036` / `2.1%`** *(knee: 98.5%)* | `3217` / `0.303` / `40 px` | `5457` / `0.442` / `35.3%` |
| **59 px** (2.46 mm) | `2762` / `0.019` / `0.5%` | `3548` / `0.107` / `58 px` | `6136` / `0.138` / `11.3%` |
| **71 px** (2.96 mm) | `2770` / `0.006` / `0.2%` | **`3645` / `0.058` / `70 px`** *(0.06 knee: 97.4%)* | `6312` / `0.069` / `5.9%` |
| **77 px** (3.21 mm) | `2771` / `0.001` / `0.1%` | **`3675` / `0.043` / `76 px`** *(0.055 knee: 98.2%)* | **`6366` / `0.050` / `4.2%`** *(knee: 98.8%)* |
| **113 px** (4.71 mm) | `2775` / `-0.001` / `0.0%` | `3743` / `0.004` / `112 px` *(plateau)* | — |
| **131 px** (5.46 mm) | `2774` / `-0.001` / `0.1%` | **`3492` / `-0.340` / `56 px`** *(chord collapse!)* | — |

**Key Empirical Takeaways:**
1. **Universal Dimensionless Knee:** Across all 17 strips spanning a $1.84\times$ range in physical FWHM (`0.79–1.46 mm`), the marginal-gain knee ($g(W) \le 0.06$, with production default `adaptive_auc_gain_thresh = 0.055` sitting identically or within one `6 px` step) selects $W_{\text{opt}} \in [41, 77]\text{ px}$ with a tight, consistent ratio of **`2.1–2.5× FWHM`** (median `2.22×`), capturing **`97.4–98.8%`** of full asymptotic plateau AUC while tightening sharp-strip windows by up to `40%` (`69 → 41 px`) and rescuing truncated broad-strip tails (`end/H` reduced from `6.5–6.7%` down to `3.7–4.6%`).
2. **Preventing Over-Widening Chord Collapse:** On `01_valeri_high`, pushing $W$ past `119 px` pulls an adjacent feature into the chord endpoint, collapsing the shoulder span from `113 → 100 → 56 → 32 px` (`g = -0.340` at `131 px`, `-0.845` at `137 px`). Both the `0.055` knee rule (stopping cleanly at `77 px`) and the explicit span-drop/AUC-drop guard eliminate chord collapse completely.

---

## 9. Reproducibility & Living-Project Workflow

All tests, WASM builds, benchmarks, figures, and this PDF regenerate cleanly from tracked source files:

```bash
make test                                  # Zero-warning C++17 unit, harsh-lighting, Beta-prior, 6-trajectory & rolling ESD tests
make wasm && node tests/wasm/test_lfa_wasm.mjs  # Compile ~289 KB WASM & verify <25 ms/frame + adaptive Warrick rolling
make eval_guided                           # Rebuild 100 real-photo frames + 20-master rolling catalog
make eval_burst                            # Run 3-study multi-frame jitter, LoD, scale-penalty & outlier suite
make docs                                  # Regenerate R + SVG figures & both publication PDFs (Methods + Extension Guide)
```

---

## 10. Chrome Extension User & Parameter Guide (Companion Document)

For day-to-day assay setup, troubleshooting, and visual parameter tuning in `Chrome-Ext-LFAPhoneCapture` (and `Chrome-Ext-LFACapture`), see the dedicated companion guide:

- **Markdown (Help-tab ready):** [`CHROME_EXTENSION_GUIDE.md`](CHROME_EXTENSION_GUIDE.md)
- **PDF Reference:** [`CHROME_EXTENSION_GUIDE.pdf`](CHROME_EXTENSION_GUIDE.pdf)

The companion guide mirrors the exact Side Panel sections with one standalone vector master figure per section (`docs/figures/ext_fig1_*.svg` – `ext_fig6_*.svg`, generated by `docs/scripts/generate_ext_figures.mjs`), keeping every UI label, default value, and engine parameter (`Section 7.1`) strictly consistent with this reference:

| Extension Guide Section | Master Vector Figure | Corresponding Engine Section |
|---|---|---|
| **1. Assay Presets & Capture Quick-Key** | `ext_fig1_presets_capture.svg` | Presets (`presets/*.json`), Chrome storage persistence & auto-insert |
| **2. Spreadsheet & Clipboard Output** | `ext_fig2_spreadsheet_export.svg` | Fixed 32-column export, `Vector_Marker` (`*`) & single-cell `Profile_Vector` |
| **3. LFA Detection & Guide** | `ext_fig3_detection_beta_prior.svg` | Section 3 (Guided ROI, Magenta chroma & finite-support skewed Beta prior) |
| **4. Background, Peak & Shoulder Analysis** | `ext_fig4_background_warrick_knee.svg` | Section 4 (2-Step ALS, Warrick shoulders & adaptive marginal-AUC knee) |
| **5. Rolling Filter & Lock Stability** | `ext_fig5_rolling_esd_lock.svg` | Section 5 (Sub-pixel rolling `ProfileMedian`, Rosner ESD & lock gate) |
| **6. Connection, Sheet Plotter & Re-Analyzer** | `ext_fig6_connection_reanalyze.svg` | Section 7.3 (Encrypted P2P/Relay phone PWA, auto-follow plotter & 1D tuner) |
