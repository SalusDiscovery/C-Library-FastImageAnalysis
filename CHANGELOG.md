# Engineering Changelog & Development Story Arc

> **Purpose:** This file is the chronological engineering journal for `C-Library-FastImageAnalysis`. Unlike a terse release-notes list, it records the **story arc** of how the library evolves—why we made key choices, what broke, what troubleshooting revealed, how benchmarks improved, and which approaches were abandoned so future work builds directly on hard-won lessons.
>
> **Companion Document:** See [`ProjectPlan.md`](ProjectPlan.md) for the current architecture, interface contracts, active milestone checklist, ADRs, and Approaches Ruled Out ledger.

---

## Entry Template (For Future Updates)

```markdown
## [YYYY-MM-DD] Entry #NNN — <Short Title> (<Phase>)
- **Context / Goal:** What we were trying to accomplish or solve.
- **Changes Made:** Key files, modules, or architectural updates.
- **Experiments & Benchmarks:** Quantitative measurements (latency, WASM size, accuracy/parity).
- **Troubleshooting & Pitfalls Discovered:** Bugs, hardware/browser quirks, or failed attempts and their root causes.
- **Decisions & Lessons Learned:** What stuck, what was ruled out, and why.
- **Next Up:** Immediate next milestone.
```

---

## [2026-12-04] Entry #001 — Project Genesis, Reference Audit & Architectural Alignment (Phase 0)

### Context / Goal
Establish a reusable, real-time image and video-stream analysis library (`C-Library-FastImageAnalysis`, namespace `fia`) capable of powering live camera feedback inside web apps—starting with an **ANMO Dino-Lite Edge 3.0** USB camera in R Shiny (via [`R-Package-USBCamera`](../R-Package-USBCamera)) for live **Lateral Flow Assay (LFA)** quantification, and extending cleanly to free-hand phone cameras (Firebase PWAs) and future lab tools (4×3 tube arrays, barcode scanning, inventory bottle cataloging).

Previously, running image analysis in R Shiny required sending captured images from the browser to R/Python and waiting for plots/results to return (`ReferenceScripts/LFAReaderApp.R`), causing 500 ms–2+ s round-trip latency and making real-time overlays and alignment impossible.

### Changes Made
- Created [`ProjectPlan.md`](ProjectPlan.md) defining the 5-layer modular architecture, uniform `IAnalyzer` / `ResultPacket` / `OverlayPrimitive` contracts, free-hand angular & zoom-scale registration design, synthetic LFA strip simulator plan, cross-repo `R-Package-USBCamera` plugin contract, ADRs 001–007, and the Dead-Ends Ledger.
- Initialized this `CHANGELOG.md` to track the ongoing development narrative.

### Audit Findings & Pitfalls Discovered Early (Before Writing Code)
1. **Reference LFA Scripts (`ReferenceScripts/`):**
   - **Massive Real-Time Acceleration Opportunities:**
     - `FlowAnalysisScripts.py` uses dense 2D `cv.filter2D` with a `(ny*W, 3*W)` rectangular stripe kernel; because it is a 3-box piecewise-constant wavelet, an **Integral Image (Summed-Area Table)** computes the exact same response in **$O(1)$/pixel** (>100× faster).
     - `jbase.py::baselineALS` and `.Rprofile::calculate.baseline` solve $(W + \lambda D^T D)z = Wx$ via general sparse solvers 30 times per baseline; exploiting its fixed pentadiagonal (bandwidth = 2) SPD structure via a dedicated **$O(N)$ Pentadiagonal Cholesky ($LDL^T$) solver** drops this to ~10 µs with zero external dependencies.
   - **Bugs & Subtle Discrepancies Caught in Reference Code:**
     - `ROIs.py:77` has `i = i + 1` indented inside the `else:` branch of `LineProfile.getProfile()`, which silently breaks non-horizontal angled profiles (it only worked previously because horizontal scans had `deltaX == 0`). Also relies on `scipy.interpolate.interp2d`, which was removed in SciPy ≥ 1.14.
     - `FlowAnalysisScripts.py:175` has a variable-name typo (`im_r == 0` instead of `im_R == 0`) in the `G/R` channel branch.
     - `FlowAnalysisScripts.py:82` scores local maxima by `value / DistRank`, whereas the saved Deepnote run in `Flow direct - LAM.ipynb` computed `value / DistRank^2` (matching the commented line in `jbase.py:123`). We will make `dist_rank_power` configurable (default `2.0`).
     - `LFAReaderApp.R` / `.Rprofile` (`baseline::baseline.als`) parameterizes `lambda` logarithmically ($10^\lambda$), whereas `FlowAnalysisScripts.py` / `jbase.py` passes linear `LAMBDA = stripeWidth * bg_LAMBDA`. Both conventions are now explicitly documented so parity tests don't get tripped up.
     - `FlowAnalysisScripts.py:287-292` hardcodes 2 test lines (`T_A`, `T_B`) with negative offsets (`ssA < ssB < 0`). Our C++ `LfaConfig` generalizes this to an arbitrary list of $N$ named lines with symmetric Voronoi search windows for positive or negative offsets.
   - **Future Reference Asset Discovered:** `ReferenceScripts/Points.py` already contains a clean 4×3 tube-array geometric registration and 6-sector annular well masking algorithm—slotted cleanly into Phase 5 (`TubeArrayAnalyzer`).
2. **Existing `R-Package-USBCamera` Audit:**
   - Already solves the hardest real-world USB WebRTC issues (Dino-Lite Cypress FX3 400 ms bus cooldowns, browser permission label unmasking, hotplug/unplug watchdogs, Shiny custom-message handler arity patching, CSS transforms, and 1:1 sensor-pixel SVG overlays).
   - Missing only a generic, analyzer-agnostic client-side frame loop + Web Worker hook to convert the live `<video>` stream into a live stream of compact Result Packets and instant local overlays.
3. **Local Development Environment Check (macOS):**
   - Installed: `clang++`, `R`, `Rscript`, `python3`, `node`, `npm`.
   - Not yet installed: `cmake` (needed in Phase 1) and Emscripten `em++` (needed in Phase 3 for WASM builds).

### Decisions & Lessons Learned
- **Mental Model Locked In:** *"Plug a precompiled WASM analyzer function into a video stream to transform frames into a stream of Result Packets (metrics + instant local overlay primitives + optional 1D profiles)"*, with single-in-flight drop-if-busy backpressure so lag never accumulates.
- **Zero-Dependency C++17 Core for LFA (ADR-001):** Decided against OpenCV in the core to keep the WASM bundle tiny (~100–150 KB vs. ~10 MB), avoid third-party codec/license/SBOM complexity, and minimize FDA/IEC 62304 SOUP burden if ever integrated into diagnostic instruments. Heavy specialized libraries (e.g., `zxing-cpp` for barcodes) will remain opt-in future plugins.
- **WASM-First Focus (ADR-002):** Because all user interfaces are built as web apps (Shiny, Firebase, browser PWAs), production builds target C++17 → WebAssembly first; native Mac/PC distribution is deferred (while local `clang++` runs fast sub-second developer unit tests).
- **Free-Hand Camera Readiness (ADR-007):** Elevated **angular misalignment correction** and **self-adjusting zoom scale** (`mm` → live `px_per_mm`) directly into the core LFA roadmap rather than assuming a rigid fixed camera mount.
- **Synthetic-First Validation:** Real Dino-Lite test images aren't in the repo yet, so Phase 1 will include a ground-truth **Synthetic LFA Strip Simulator** (arbitrary tilt, zoom, lighting gradients, noise, weak/strong lines) to rigorously validate invariance immediately and complement real-image parity tests once images arrive.

### Next Up
- **Phase 1A:** Build the 4-Tier LFA Stress-Test Corpus & Non-Compounding Affine/Lighting Video Trajectory Simulator before implementing the C++17 core primitives (Phase 1B).

---

## [2026-12-04] Entry #002 — Minimal Universal Packet Schema, Dual ROI→SVG, Paired Capture & 4-Tier Stress-Test Corpus (Phase 0 Refinement)

### Context / Goal
Refine the stream-to-packet contract to maximize cross-application reusability (so `USBCamera` makes minimal assumptions beyond what all camera apps share), clarify how live video analysis interacts with image capture, and design a diverse real-world + simulated-video benchmark corpus upfront to prevent overfitting to a single camera or synthetic image style.

### Changes Made
- Updated [`ProjectPlan.md`](ProjectPlan.md) with:
  - **Minimal Universal Result Packet (`schema_version: "1.0"`):** Only `meta`, `status` (structured object with `state`, `ok`, `stable`, `confidence`, `codes[]`, `message`), and flexible `data` are required; `overlays` and `vectors` are optional host-accelerated blocks (**ADR-008**).
  - **Dual ROI-to-SVG Architecture:** C++ emits pure geometric ROI primitives (`line`, `rect`, `polygon`, `circle`, `point`, `polyline`, `text`); `USBCamera` renders them locally in JS at 0 ms RTT for live video, AND exposes a matching R-side `cameraOverlayROIs(rois, width, height)` helper in `R/overlay.R` for guide authoring, snapshots, and reports (**ADR-009**).
  - **Unified Paired Capture (`CaptureBundle`) + Pose-Registered Multi-Frame Burst Averaging:** Preserves `USBCamera::capture()` and upgrades it to pair the exact analyzed frame with its full-resolution Result Packet (`vectors_mode = "full"`), plus optional `burst_frames` averaging **aligned in canonical physical strip space** via each frame's sub-pixel pose (with blur/glare outlier rejection) so burst stacking works even free-hand and yields $\sqrt{N}$ SNR boost + reduced pixel-grid aliasing (**ADR-009**).
  - **Anti-Aliased Coarse-to-Fine Sub-Pixel Registration:** Downsampling uses area/box averaging (never nearest-neighbor decimation) solely for fast coarse localization; final registration uses full-resolution intensity-weighted centroids + 3-point parabolic peak interpolation (~0.05–0.1 px precision) to preserve sub-pixel alignment across frames.
  - **Phase 1A — 4-Tier LFA Stress-Test Corpus & Video Trajectory Simulator:** Public open datasets (LFT-Grounding, Zenodo COVID-19 LFA Time-Series, LFAnalytics, Roboflow, Figshare/Kaggle) + non-compounding affine/lighting video trajectories (warping every frame $t$ directly from the original master image) + synthetic ground-truth phantoms + lab Dino-Lite golden set (**ADR-010**).

### Decisions & Lessons Learned
- **Minimal Host Assumptions Win:** Moving domain-specific fields like `pose` into `data` (instead of top-level) keeps `USBCamera` clean and equally natural for barcodes, sample tubes, bottle cataloging, or custom JS analyzers.
- **Why Separate `vectors`:** Strictly a transport optimization—zero-copy `Float32Array` across WASM ↔ Worker ↔ Browser JS, and a single generic `vectors_mode = "none" | "downsampled" | "full"` throttle for Shiny WebSockets.
- **Browser WebRTC Capture Reality:** Confirmed from `R-Package-USBCamera/inst/www/usb_camera.js:568-614` that `capture()` draws a single oriented frame from the `<video>` buffer. For USB UVC microscopes (Dino-Lite Edge 3.0), the video stream *is* the optical feed—so pairing the analyzed frame with its full-res Result Packet (and optionally averaging $N$ frames on capture for mounted strips) avoids race conditions, avoids USB bus renegotiation lockups, and yields strictly higher SNR than single-frame capture.

### Next Up
- **Phase 1A:** Implement reusable `tools/` base primitives first under the `tools/` + `computers/` + `wasm/` taxonomy.

---

## [2026-12-04] Entry #003 — Phase 1A Complete: Zero-Dependency C++17 `tools/` Foundation & Benchmarks

### Context / Goal
Reorganize the repository into a clean 3-pillar layout—**`tools/`** (reusable, domain-agnostic C++17 image & 1D signal primitives, like a home-grown lightweight OpenCV), **`computers/`** (specialized domain algorithms built from `tools/`), and **`wasm/`** (compiled per-computer `.wasm` bundles + JS Stream SDK)—and implement and verify the entire `tools/` foundation first.

### Changes Made
- **Build & Project Hygiene:** Added `.gitignore`, `Makefile` (zero-setup local `clang++ -std=c++17 -O3 -Wall -Wextra -Wpedantic -Werror`), and `CMakeLists.txt` (native test + Emscripten WASM ready).
- **Core Base Headers (`tools/include/fia/tools/`):**
  - `types.hpp`: `ImageView` (with zero-copy `.subview()`), `ImageF32`, `ImageU8`, `PixelFormat`, `Point2f`, `Rect`, `Pose2D`.
  - `result.hpp` + `tools/src/result.cpp`: Universal `ResultPacket` (`schema_version: "1.0"`) with rich `AnalysisStatus`, `OverlayPrimitive` factories, and compact JSON serializer supporting `None | Downsampled | Full` vector modes.
  - `computer.hpp`: `IComputer` interface (`id`, `version`, `configure`, `compute`, `reset`) and `ComputerRegistry`.
- **Reusable Primitives (`tools/src/`):**
  - `color.cpp`: Fused channel extraction (`R`, `G`, `B`, `Luma`, `G/R`, `R/G` with zero-guard) + crop + 90° rotations, bilinear sampling, `sampleOrientedPatch`, anti-aliased `downsampleArea`/`downsampleToMaxDim`, `computeLaplacianVariance` (focus), `computeSaturationFraction` (glare).
  - `geometry.cpp`: `patchToImage` / `imageToPatch`, `transformOverlayPatchToImage` (auto-converts rotated rects to 4-corner polygons), `fitRobustLineXofY` (OLS + MAD outlier rejection), `resampleLinear1D`.
  - `filter.cpp`: Double-precision `IntegralImage`, $O(1)$/px `boxFilter` & 3-band `stripeMatchedFilter`, separable `gaussianBlur2D`, $O(1)$/px 3-pass `fastGaussianBlur2D` (Wells/Kovesi), `findLocalMaxima2D`, `computeOtsuThreshold`, single-seed BFS `measureConnectedRegionBFS`, and full `findConnectedRegions` with 2nd central moments (`angle_deg`, `major_length`, `minor_length`).
  - `signal.cpp`: `extractLineProfile` (axis-aligned fast path + angled bilinear path, `Mean` & `Quantile`), `adjustIntensity` (scalar & baseline-vector overloads), `rollGaussian1D`, `rollingMedian1D`, `suppressNoise` & `suppressNoise2`, exact $O(N)$ SPD Pentadiagonal Cholesky ($LDL^T$) `baselineALS`, `refinePeakParabolic1D`, `findMaxPeakInWindow1D`, `trapezoidAUC`.
- **Unit Test & Micro-Benchmark Suite:** `tests/tools/test_tools.cpp`.

### Experiments & Benchmarks (Native `clang++ -O3`, `1305 × 348` LFA ROI)
- `extractChannel (RGBA -> F32)`: **0.613 ms**
- `stripeMatchedFilter (61×61)` via `IntegralImage`: **2.201 ms** (exact match to naive 2D conv, `max_err < 1e-4`)
- `fastGaussianBlur2D (3-box, sigma=9x18)`: **2.960 ms** *(vs. 8.498 ms for exact separable Gaussian)*
- `findLocalMaxima2D`: **0.316 ms**
- `extractLineProfile (band=170, len=1305)`: **0.228 ms**
- `baselineALS (len=1305, 30 iters)` via Pentadiagonal $LDL^T$: **0.854 ms** (exact match to dense Gaussian elimination of $(W + \lambda D^T D)z = Wx$, `max_diff < 1e-4` in float32)
- **Total End-to-End Pipeline:** **7.172 ms** (~140 FPS native!)

### Troubleshooting & Pitfalls Discovered
1. **Otsu Bimodal Plateau Tie Bug (Caught Immediately by Unit Test):** On a clean bimodal image (`25` vs. `215`), all empty bins `25..214` tie for maximum between-class variance. Selecting the *first* tied bin returned `25.0`, causing `v >= thresh` to select the entire image. Fixed `computeOtsuThreshold` to pick the **midpoint of the tied maximum plateau** (`~119.5`), matching `skimage.filters.threshold_otsu`.
2. **Large-Kernel Separable Gaussian Cost:** At `1305×348` with large vertical smoothing (`sigma=18`), exact separable Gaussian took `8.5 ms`—dominating the frame budget. Adding a 3-pass $O(1)$ box-Gaussian (`fastGaussianBlur2D`) via `IntegralImage` cut that to `2.96 ms` independent of kernel size.
3. **Local Python Environment:** System `python3` does not have `numpy`/`scipy` installed; mitigated by adding a self-contained explicit dense-matrix Gaussian elimination parity check directly inside `tests/tools/test_tools.cpp`.

### Next Up
- **Phase 1A (cont.):** Port remaining 1D vector, background estimation, rolling, peak/AUC, and crossing utilities from `.Rprofile` and `jbase.py`.

---

## [2026-12-04] Entry #004 — Completed Full 1D Vector, Background Estimation & Peak/AUC Toolbox in `tools/signal`

### Context / Goal
Complete parity with all vetted 1D vector analysis, background estimation, rolling statistics, peak/valley AUC integration, and threshold-crossing routines from `ReferenceScripts/.Rprofile` and `ReferenceScripts/jbase.py` so `tools/` is a genuinely comprehensive, reusable C++17 signal toolbox for LFA and future assays (fluorescence kinetics, LAMP/PCR, chromatography/gel profiles, tube profiles).

### Changes Made
- Extended `tools/include/fia/tools/signal.hpp` and `tools/src/signal.cpp` with:
  - **Background & Noise-Floor Estimation:** `medMAD`, `estimateBackgroundMAD` (`jbase.getBGMad`), `getWeightedBG` (`.Rprofile::getWeightedBG`, fixing the `.Rprofile:5451` `sd.fun=='median'` typo to check `use_median_center`), `weightedMeanSubtraction` (`.Rprofile::weightedMeanSubtraction`), `weightedQuantile`, `quantileMean`, `quantileMedian`.
  - **Rolling, Ranking & Derivatives:** `computeRanks` (`jbase.getRanks`), `normalizeMinMax`, `rollingMean1D` ($O(N)$ prefix sums), `rollingMin1D`, `rollingMax1D`, `rollingSD1D`, `rollingRank1D` (partial-window `Center | Left | Right` alignment matching `zoo::rollapply`), `derivative1D` (3-point Lagrange quadratic derivative for even or uneven spacing).
  - **Peak/Valley, AUC & Threshold Crossings:** `findPeaks1D`, `calculatePeakAUCs` (`.Rprofile::calculate.peak.AUCs` + `get.left.right` with exact interpolated fractional endpoint trapezoids), `aucDiff` & `rollingAUCDiff`, `findFirstUpCrossing`, `findFirstReliableUpCrossing` (debounced consecutive-point crossing), `findFirstDownCrossing`.
- Added unit tests for all new primitives in `tests/tools/test_tools.cpp` (`make test`: 100% pass, 0 warnings under `-Werror`).

### Next Up
- **Phase 1B:** Build the 4-Tier LFA Stress-Test Corpus & Non-Compounding Affine/Lighting Video Trajectory Simulator.

---

## [2026-12-04] Entry #005 — Phase 1B Complete: 4-Tier Corpus, Smooth Camera Trajectory Simulator & Sub-Pixel Registered Averaging Proof

### Context / Goal
Build a realistic, non-compounding video-stream simulator with smooth physical movement arcs, band-limited human hand tremor, quiet dwell phases, lighting/glare sweeps, and independent per-frame CMOS shot + read noise—plus the reproducible public LFA dataset manifest/fetcher—so we can rigorously stress-test temporal tracking and quantitatively validate pose-registered multi-frame averaging against brute averaging.

### Changes Made
- **Public Corpus Infrastructure (`tests/corpus/`):**
  - `manifest.json`: 4-Tier Stress-Test Corpus catalog (LFT-Grounding, Zenodo COVID-19 Time-Series `10.5281/zenodo.10582232`, Valeri LFA Quant, LFAnalytics, Roboflow Test Kit Membrane, simulated trajectories, synthetic ground-truth phantoms, and local `test_data/lab_dinolite/`).
  - `fetch_corpus.py`: Zero-dependency Python CLI (`--list`, `--fetch`, `--inspect`) with PNG/JPEG/PPM header probing.
- **Synthetic Master & Non-Compounding Video Trajectory Simulator (`tests/corpus/synthetic_lfa.hpp/.cpp`):**
  - `renderMasterLfaScene()`: Generates realistic RGBA8 LFA strips (gold-nanoparticle RGB absorption spectra, subtle membrane shading, soft optical strip edges, multi-line ground truth including faint LoD lines).
  - `generateTrajectory()`: 6 smooth $C^2$ continuous physical trajectories (`SlideInAndLock`, `QuietStationaryNoise`, `FreeHandJitterHold`, `ZoomAndTiltArc`, `LightingAndGlareArc`, `FocusShakeBurst`) using Perlin smootherstep easing + band-limited incommensurate-sinusoid hand tremor.
  - `renderTrajectoryFrame()`: Warps every frame directly from the original master scene (zero compounding!) with directional lighting gradients, exposure shifts, specular glare hotspots, optional defocus blur, and deterministic per-frame CMOS read + shot noise. Includes `writePPM()` for visual inspection.
- **Verification & Benchmark (`tests/corpus/test_simulator.cpp`, wired into `Makefile` & `CMakeLists.txt`):**
  - Validated frame-to-frame smoothness across all 6 trajectories and quantitatively benchmarked 16-frame averaging under both stationary and free-hand jitter scenarios.

### Experiments & Benchmarks (16-Frame Burst Averaging)
| Scenario | Single Frame RMSE | Brute Unregistered Avg RMSE | Pose-Registered Canonical Avg RMSE | Control Peak (GT=72.4) |
| :--- | ---: | ---: | ---: | :--- |
| **Quiet Stationary Dwell** (CMOS noise) | `1.750` | — | **`0.328`** *(5.33× lower)* | Exact |
| **Free-Hand Jitter Hold** (drift + tremor + ±2.2° roll + zoom breathing + lighting ramp + CMOS noise) | `1.642` | `1.019` *(motion-blurred)* | **`0.340`** *(3.00× lower than brute, 4.83× lower than single; `0.11°` max angle error!)* | Brute `67.5` vs. **Registered `72.8`** |

### Troubleshooting & Pitfalls Discovered
1. **Trajectory Phase-Seam Discontinuity Caught Immediately:** `testTrajectorySmoothness()` caught a 10° angle step (`-15° → -25°`) between frames 14 and 15 of `ZoomAndTiltArc`. Fixed to hold `-25°` smoothly into the zoom/tilt ramp.
2. **Coarse-Grid Scale Quantization Floor (Crucial Finding!):** On our first run using *only* the 240 px downsampled mask's `minor_length` for `px_per_mm`, coarse pixel quantization introduced a ~3% systematic scale shift that left a ~1.5–2.6 RMSE floor that could not average away across 16 frames. Adding **full-resolution sub-pixel edge crossing refinement** (`findFirstUpCrossing` / `findFirstDownCrossing` on full-res transverse and longitudinal probes) immediately collapsed registered RMSE from `2.65` → **`0.34`**—making a jittery handheld stream match a rigidly mounted microscope (`0.340` vs. `0.328`)!

### Next Up
- **Phase 2:** Implement `computers/lfa/` (`LfaComputer`).

---

## [2026-12-04] Entry #006 — Phase 2 Complete: `LfaComputer` + Harsh Lighting, Tilt, Zoom & 6-Trajectory Verification

### Context / Goal
Implement our first specialized domain computer (`computers/lfa/` — `LfaComputer` implementing `IComputer`) on top of `fia::tools`, specifically engineered to handle free-hand angular misalignment, self-adjusting zoom scale, harsh lighting gradients/dim exposures, specular glare, hand-shake blur, and pose-registered multi-frame burst averaging—plus full `ReferenceScripts/` `fixed_roi` compatibility.

### Changes Made
- **LFA Computer (`computers/lfa/include/fia/computers/lfa_computer.hpp` & `computers/lfa/src/lfa_computer.cpp`):**
  - **Illumination-Flattened Strip Detection:** Subtracts a large local `boxFilter` background (`0.75 * min(w, h)`) on an anti-aliased `240 px` downsampled frame before Otsu + elongated-region filtering so steep shadows and dim exposures don't break segmentation.
  - **Lighting-Invariant Sub-Pixel Edge Refinement:** Uses 1D `derivative1D` + `refinePeakParabolic1D` extrema on full-resolution transverse/longitudinal probes to locate physical strip edges (completely invariant to directional shadows and exposure gain!).
  - **Generalized N-Line Voronoi Quantification:** Full pipeline matching `LFAReaderApp.R` + `FlowAnalysisScripts.py` (channel extract → $O(1)$ `stripeMatchedFilter` → `DistRank^p` peak ranking → BFS centroid → multi-band tilt refinement → `extractLineProfile` → global `baselineALS` → baseline-relative contrast stretch → `suppressNoise` → `rollGaussian1D` → per-line Voronoi shoulder `baselineALS` → peak `hi - lo`, `T/C` ratios, optional `trapezoidAUC`).
  - **5-State Quality & Temporal Lock (`Searching` / `Degraded` / `Tracking` / `Locked` / `Error`) + Built-in Registered Burst Accumulator (`computeRegisteredBurstAverage()`).**
  - **Hot-Reloadable JSON `configure()` + 1:1 Sensor-Pixel Overlays** via `transformOverlayPatchToImage()`.
- **Stress-Test Suite (`tests/computers/test_lfa_computer.cpp`, wired into `Makefile` & `CMakeLists.txt`):**
  - 7 harsh lighting/exposure/tilt/zoom stress cases + all 6 simulated continuous video trajectories + `FixedRoi` & JSON hot-reload tests.

### Experiments & Benchmarks (`LfaComputer`, native `-O3`, `960 × 640` RGBA frames)
- **Harsh Lighting / Tilt / Zoom Stress Table:**
  - `Nominal (1.0x, flat, 0°)`: `dAng = 0.00°`, `dScale = 0.0%`, `C = 79.6`, `TB = 20.3`, `TA = 5.1`, `TB/C = 0.255` (`2.99 ms`)
  - `Dim Exposure (0.50x, -12°)`: `dAng = 0.91°`, `dScale = 0.0%`, `C = 79.3`, `TB = 20.7`, `TA = 5.7`, `TB/C = 0.261` (`3.95 ms`)
  - `Bright Exposure (1.08x, +10°)`: `dAng = 0.01°`, `dScale = 0.0%`, `C = 79.2`, `TB = 19.6`, `TA = 5.2`, `TB/C = 0.248` (`3.22 ms`)
  - `Steep Shadow (+60X/-35Y, +16°)`: `dAng = 0.04°`, `dScale = 0.0%`, `C = 77.6`, `TB = 20.2`, `TA = 5.8`, `TB/C = 0.260` (`2.76 ms`)
  - `Reverse Shadow (-60X/+35Y, -18°)`: `dAng = 0.02°`, `dScale = 0.0%`, `C = 83.6`, `TB = 19.7`, `TA = 5.5`, `TB/C = 0.235` (`2.75 ms`)
  - `Zoomed Out (0.72x) + Shadow (+45X)`: `dAng = 0.04°`, `dScale = 0.0%`, `C = 77.8`, `TB = 20.1`, `TA = 5.4`, `TB/C = 0.258` (`2.46 ms`)
  - `Zoomed In (1.22x) + Shadow (-45X)`: `dAng = 0.02°`, `dScale = 0.0%`, `C = 82.0`, `TB = 19.9`, `TA = 5.5`, `TB/C = 0.242` (`2.96 ms`)
- **All 6 Continuous Trajectories:**
  - `SlideInAndLock`: `0` empty false positives, `20/20` quiet locked frames.
  - `ZoomAndTiltArc`: `too_far=23`, `sweet_spot_ok=26`, `clipped=9`, `recovered=6`.
  - `LightingAndGlareArc`: `shadow_sweep_ok=42`, `glare_flagged=16` (`data: null` during glare).
  - `FocusShakeBurst`: `pre_locked=14`, `blur_flagged=6`, `post_locked=15`.
  - `FreeHandJitterHold`: `30/30` valid at **`2.85 ms/frame`**; 16-frame registered burst average cuts `bg_noise_mad` **4.66×** (`0.549 → 0.118`).

### Troubleshooting & Pitfalls Discovered
1. **Glare Threshold vs. Bright Membrane Shot Noise:** Setting `glare_thresh = 252.0` caused well-exposed white nitrocellulose (`~243`) + CMOS shot noise to false-trigger `GLARE_SATURATED`. Raising `glare_thresh` to `254.0` cleanly targets genuine 8-bit sensor saturation clipping (`254–255`).
2. **Exposure-Dependent Focus Metric:** Raw Laplacian variance scales with `exposure^2`, making a single threshold either miss moderate blur at bright exposure or false-trigger on dim exposure. Replacing it in free-hand mode with **contrast-normalized edge sharpness** (`0.5 * (max_grad + min_grad) / contrast` from `findSubpixelEdgesByGradient`) reliably caught `6/6` moderate-to-heavy blur frames while staying 100% immune to `0.50×` dim exposure.
3. **Illumination-Flattening Box Size at High Zoom:** Using `bg_k = 0.45 * min(w, h)` (`72 px`) was only `1.7×` a zoomed-in strip's width (`41 px`), partially absorbing the darker side of a `1.22×` strip under a `-45X` shadow ramp and shifting its coarse centroid. Widening `bg_k` to `0.75 * min(w, h)` (`~120 px`) eliminated the bias completely (`dAng = 0.02°`, `dScale = 0.0%`).

### Next Up
- **Phase 3:** Compile `computers/lfa/` + `tools/` to WebAssembly (`wasm/`).

---

## [2026-12-04] Entry #007 — Phase 3 Complete: `180 KB` WebAssembly Build (`4.96 ms/frame`), JS Stream SDK & Standalone Demo

### Context / Goal
Compile `LfaComputer` + `fia::tools` into a compact, zero-dependency WebAssembly module with zero-copy linear-memory frame input and binary `Float32Array` vector side-channels, build the framework-agnostic JS Streaming SDK (`wasm/js/`), verify WASM accuracy and latency in Node.js, and ship a standalone zero-backend live demo (`examples/web_demo/index.html`).

### Changes Made
- **Stable C99 ABI & WASM Entrypoint:**
  - `tools/include/fia/fia_c_api.h` & `wasm/src/lfa_wasm_api.cpp`: Opaque handle lifecycle (`fia_lfa_create`, `fia_configure`, `fia_reset`, `fia_destroy`), reusable WASM linear memory (`fia_alloc`/`fia_free`), `fia_compute_rgba`, `fia_compute_burst_average`, and binary `Float32Array` side-channels (`fia_result_vector_*`).
  - Added `make wasm` and `make test_wasm` targets in `Makefile`.
- **Framework-Agnostic JS Streaming SDK (`wasm/js/`):**
  - `fia-worker.js`: Generic Web Worker hosting any compiled FIA `.wasm` computer off the UI thread with `Transferable` `Float32Array` vector transfers.
  - `fia-overlay.js`: 1:1 sensor-pixel ROI-to-SVG (`overlaysToSVGString`, `renderOverlaysToContainer`) and ROI-to-Canvas2D (`renderOverlaysToCanvas`) renderer.
  - `fia-stream.js`: `FIAStream` video-to-ResultPacket controller with single-in-flight drop-if-busy backpressure, orientation baking, live overlay updates, and atomic `capturePaired()` (with 16-frame pose-registered burst averaging).
  - `fia-camera-source.js`: Standalone WebRTC camera source (Dino-Lite USB 400 ms cooldown + phone rear-camera `facingMode: "environment"`).
- **Standalone Web/Phone Demo:** `examples/web_demo/index.html` (supports live USB/phone cameras, image file drop, and a 1-click built-in live synthetic LFA stream, plus live 1D profile plot, parameter sliders, and paired burst capture).
- **Automated Node.js WASM Test:** `tests/wasm/test_lfa_wasm.mjs`.

### Experiments & Benchmarks (WebAssembly in Node.js, `960 × 640` RGBA)
- **Compiled Artifact Size:** `wasm/dist/lfa_computer.wasm` = **`180.4 KB`**; `wasm/dist/lfa_computer.js` = **`10 KB`** (>55× smaller than `opencv.js`!).
- **Runtime Latency:** **`4.96 ms/frame`** on tilted (`+14.5°`), shadowed (`+45X`) `960 × 640` RGBA frames.
- **Accuracy & Burst Capture:** `angle = 14.48°` (`0.02°` error), `px/mm = 30.00` (`0.00%` error), `C = 77.8`, `TB = 20.3` (`ratio = 0.262`), `TA = 5.2`, 6-frame registered burst `bg_MAD = 0.059`, 5 binary `Float32Array` vector series verified.

### Troubleshooting & Pitfalls Discovered
- **Emscripten Sysroot Cache on macOS Homebrew:** Overriding `EM_CACHE=/tmp/...` triggered a relative-path bug due to macOS `/tmp -> /private/tmp` symlinking; letting Homebrew Emscripten populate its default sysroot cache once (`/opt/homebrew/Cellar/emscripten/7.0.1/libexec/cache`) resolved it cleanly so all subsequent `make wasm` builds run in ~1 s.

### Next Up
- **Phase 4:** Augment `R-Package-USBCamera` with the analyzer-agnostic live-analysis plugin host, dual JS+R ROI-to-SVG helpers, paired burst capture, and live Dino-Lite Shiny demo.

---

## [2026-12-04] Entry #008 — Phase 4 Complete: `R-Package-USBCamera` Pluggable Live-Analysis Host, Dual ROI→SVG & Live LFA Shiny App

### Context / Goal
Connect `C-Library-FastImageAnalysis` WASM computers cleanly into [`R-Package-USBCamera`](../R-Package-USBCamera) without hardcoding any LFA logic inside `USBCamera`, providing instant 0 ms client-side overlays, throttled Result Packets to Shiny, matching R-side `cameraOverlayROIs()`, atomic paired burst capture, and a ready-to-run live Dino-Lite LFA Shiny app.

### Changes Made
- **In `R-Package-USBCamera` (100% analyzer-agnostic):**
  - `R/overlay.R` & `NAMESPACE`: Added and exported `cameraOverlayROIs(rois, width, height, style)` converting standardized ROI primitives (`line`, `rect`, `polygon`, `circle`, `point`, `polyline`, `text`) into 1:1 sensor-pixel-locked `cameraOverlaySVG()` tags.
  - `inst/www/usb_camera.js`: Added `window.USBCameraAnalyzers` registry (`register`, `get`, `list`), built-in client-side ROI-to-SVG renderer (`renderROIsToSVG`, delegating to `FIAOverlay` if present), single-in-flight drop-if-busy backpressure loop with orientation baking (`drawOrientedVideoToCanvas`), `attachAnalyzer` / `updateAnalyzerConfig` / `detachAnalyzer` / `resetAnalyzer` / `setAnalysisRunning`, and upgraded `capture()` to emit atomic paired `snapshot + full-res analysisJson` (using pose-registered burst averaging when available).
  - `R/usb_camera.R`: Exposed `cam$analysis_result()`, `cam$attach_analyzer()`, `cam$update_analyzer_config()`, `cam$detach_analyzer()`, `cam$reset_analyzer()`, `cam$set_analysis_running()`, and upgraded `cam$capture(..., include_analysis = TRUE, use_burst_average = TRUE, max_burst_frames = 16)` with `snap$analysis` parsed into an R list.
- **In `C-Library-FastImageAnalysis`:**
  - `wasm/js/usbcamera-adapter.js`: Thin adapter auto-resolving Shiny resource paths from `document.currentScript.src`, registering `"fia_lfa"` with `window.USBCameraAnalyzers`, and exposing `FIARegisterUSBCameraAnalyzer()` for future computers.
  - `examples/shiny_lfa_demo/app.R`: Live Dino-Lite LFA Reader Shiny app with 0 ms client-side overlays, 5-state coaching banner, live KPI cards, live 1D baseline-corrected profile plot, hot-reload parameter sliders, paired burst capture logging, and CSV export.

### Verification
- `node --check` passed on all 5 JS SDK files (`wasm/js/*.js`) and `R-Package-USBCamera/inst/www/usb_camera.js`.
- `Rscript` syntax checks passed on `examples/shiny_lfa_demo/app.R` and `R-Package-USBCamera/R/usb_camera.R`; functional R test verified `cameraOverlayROIs()` outputs valid pixel-locked `<svg viewBox="0 0 1280 960">` containing `<polygon>`, `<line>`, and labels.
- Full C++ + WASM regression suite (`make test && node tests/wasm/test_lfa_wasm.mjs`) passed 100% (`180.4 KB` WASM, `4.85 ms/frame`).

### Next Up
- **Hardware & Real-Image Validation:** Test `examples/web_demo/index.html` and `examples/shiny_lfa_demo/app.R` live with your **ANMO Dino-Lite Edge 3.0** and drop real lab LFA photos into `test_data/lab_dinolite/` for numerical parity verification against `ReferenceScripts/FlowAnalysisScripts.py`.
- **Phase 5 (Toolbox Expansion):** Add next computers (`TubeArrayComputer` from `ReferenceScripts/Points.py`, `PipelineComputer`, optional `BarcodeComputer`, `LabelCaptureComputer`).

---

## [2026-12-05] Entry #009 — Browser Web Worker `.wasm` Resolution Fix (`locateFile`) & Standalone Demo Hardening (Phase 3/4 Bugfix)

### Context / Goal
Diagnose `404` on `/examples/web_demo/` during local serving and audit the standalone browser demo (`examples/web_demo/index.html`) + Web Worker loader (`wasm/js/fia-worker.js`) for browser-runtime issues that do not trigger in Node.js.

### Troubleshooting & Pitfalls Discovered
1. **Working Directory `404`:** Running `python3 -m http.server 8080` outside the repository root returns `404` for `/examples/web_demo/`. Added `make serve` in `Makefile` so the server always launches from the repo root and prints the exact demo URL.
2. **Critical Emscripten Web Worker `locateFile` Bug (Browser-Only!):** Inside a Web Worker (`ENVIRONMENT_IS_WORKER`), Emscripten sets `_scriptName = self.location.href` (`.../wasm/js/fia-worker.js`), causing `scriptDirectory` to resolve to `.../wasm/js/` instead of `.../wasm/dist/`. Without an explicit `locateFile` override, `await factory()` fetched `.../wasm/js/lfa_computer.wasm` (404) in browsers even though Node.js `tests/wasm/test_lfa_wasm.mjs` passed cleanly (because Node uses `__dirname`).
3. **Simulated Loop Backpressure & Favicon 404:** `#btn-start-sim` in `examples/web_demo/index.html` gated sends on `stream.inFlight`, which is only toggled by `startVideo()` (not `analyzeElementOnce()`). Added a dedicated `simInFlight` guard, guarded empty `capturePaired()` clicks, and added `<link rel="icon" href="data:,">` to silence `/favicon.ico` 404s.

### Changes Made
- `wasm/js/fia-worker.js`: Passed `{ locateFile: (filePath) => new URL(filePath, wasmJsUrl).href }` to `await factory(...)` and normalized `wasmJsUrl` via `new URL(msg.wasmJsUrl, self.location.href).href`.
- `examples/web_demo/index.html`: Added `<link rel="icon" href="data:,">`, proper `simInFlight` backpressure in `#btn-start-sim`, and empty-result guard in `#btn-capture`.
- `Makefile`: Added `make serve` target.

---

## [2026-12-05] Entry #010 — Real-World 24-Image Single-Frame WASM Benchmark & Visual Overlay Catalog

### Context / Goal
Evaluate `wasm/dist/lfa_computer.wasm` cold (single-frame, zero temporal state) across a diverse library of real public LFA photographs—including bare strips, portrait & landscape plastic cassettes, multi-cassette scenes, cluttered desks/hands/printed manuals/boxes, and negative distractors—and generate an inspectable visual overlay catalog so real-world busy-background failure modes are immediately visible.

### Changes Made
- **Expanded Reproducible Tier 1 Corpus (`tests/corpus/manifest.json` & `tests/corpus/fetch_corpus.py`):**
  - Added `wikimedia_lfa` dataset fetcher (with Wikimedia API thumbnailing and automatic CC license/author `attribution.json` recording) bringing the auto-fetched real-image corpus to **24 images** across 7 categories: `bare_strip` (4), `bare_strip_on_surface` (1), `single_cassette_landscape` (3), `single_cassette_portrait` (5), `multi_cassette` (2), `busy_desk_clutter` (7), and `negative_distractor` (2).
- **Single-Frame Visual Catalog Generator (`tests/corpus/run_corpus_eval.mjs` + `make eval_corpus`):**
  - Decodes JPEG/PNG via macOS `/usr/bin/sips` (zero third-party dependencies), executes `wasm/dist/lfa_computer.wasm` cold on each image under Pass A (default `auto_strip`), Pass B (relaxed tilt `95°` / scale `4–180 px/mm`), and Pass C (`fixed_roi` for pre-cropped bare strips).
  - Generates self-contained interactive visual overlay catalog (`test_data/reports/lfa_corpus_catalog.html` with 1:1 sensor-pixel SVG overlays, raw-image toggle, category filters, and inline 1D ALS profile charts), Markdown summary (`test_data/reports/lfa_corpus_summary.md`), and raw JSON dump (`test_data/reports/lfa_corpus_results.json`).

### Real-World Benchmark Findings (24 Real Photos, Mean `4.9 ms/frame` WASM)
1. **Bare Nitrocellulose Strips Work Well in `fixed_roi` (`Orient_Gene_rapid_covid_test_strip.jpg`: `C = 107.7`, `T_B = 0.0`, `BG MAD = 0.36`, `3.4 ms`),** while `auto_strip` splits edge-to-edge bare strips when the brighter absorbent pad separates from the nitrocellulose membrane under Otsu thresholding.
2. **Primary Real-World Gap — Outer Plastic Cassette vs. Recessed Membrane Window:** On clean single cassettes (`SIEMENS_Healthineers_CLINITEST`, `Covid_result_positive`), bright-object segmentation locks onto the **entire white plastic housing** (~70 mm) rather than the small recessed nitrocellulose window (~18–22 mm) inside it, inflating `px_per_mm` ~3× and causing the matched filter to trigger on the sample-well/window shadow.
3. **Busy Desks & White-on-White Clutter:** Global largest-bright-component selection is easily captured by larger white distractors in the FOV (surgical mask in `Corona_positive`, sunlit open book in `Hand_holds_a_test_device`, white printed manual / foil pouch / barcode box in `Positive_COVID-19` and `Poland_01/02`).
4. **Zero False-Tracking on Clutter & Distractors:** Safety gates (`CLIPPED_EDGE` 18/24, `LOW_FOCUS` 11/24, `TILT_EXCESSIVE` 8/24, `GLARE_SATURATED` 1/24) prevented **all** 7 busy-desk scenes, 2 multi-cassette scenes, and 2 negative distractors from falsely reaching `tracking`/`locked`.
5. **Minor Config Gap Caught:** `min_focus_var` is not yet wired into `LfaComputer::configure()` JSON parsing, causing soft pre-cropped `valeri_lfa_quant` strips (`87×492`) to trigger `LOW_FOCUS` in `fixed_roi` Pass C.

### Next Up
- Decide next robustness milestone based on the visual catalog: (a) **recessed membrane-window detection inside white plastic cassettes** + **chromatic/line-signature candidate scoring** (so busy desks/books/masks/boxes are rejected in favor of the actual strip window), (b) **guide-assisted ROI box** for cluttered desks, and (c) **portrait auto-orientation** (accepting `±90°` cassettes cleanly).

---

## [2026-12-05] Entry #011 — Control-Line-Anchored Multi-Scale Detector & Augmented Context Kernel (Massive Real-World Breakthrough!)

### Context / Goal
Pivot away from global white-rectangle-first segmentation (which locked onto 70 mm outer plastic cassette housings and large white desk clutter like surgical masks, open books, and boxes) to a **Control-line-anchored multi-scale detector with local membrane + parallel-wall context**, directly inspired by the user's `getStripeKernel()` insight.

### Changes Made
- **Reusable Multi-Scale Ridge Detector (`tools/include/fia/tools/filter.hpp` & `tools/src/filter.cpp`):**
  - Added `fia::tools::detectDarkRidgesMultiScale()` — scale- & rotation-invariant (`0°..180°`) 2D Hessian dark-ridge detector with optional bright-flank gating and cross-scale NMS.
- **Control-Line-Anchored LFA Detector (`computers/lfa/include/fia/computers/lfa_computer.hpp` & `computers/lfa/src/lfa_computer.cpp`):**
  - **Dual-Channel Proposal Pyramid:** Runs 4-scale unified `line_map` (at `440 px`, catching carbon-black, blue, purple, and red lines) + 3-scale pure-chroma `chroma_small` (at `280 px`, where black text/QR/barcodes vanish while red/magenta/purple LFA dye lines glow).
  - **Augmented Multi-Cue Control-Line Context Kernel:** Dynamic transverse walk discovering `[v_top, v_bot]` (exact line span `H`), symmetric smooth neutral-white flank verification (anti-step-edge / anti-barcode / anti-text), bipolar flanking parallel strip/window edge cues at `±H/2` (handling BOTH dark-outside bare strips AND directional-lit recessed cassette windows with one dark shadow wall + one bright bevel wall), chromatic dye bonus, and collinear `C+T` pair clustering.
  - **Full-Resolution Parallel-Wall Corridor Registration & 1D Cleanliness Verification:** Multi-slice sub-pixel gradient-peak wall fitting (`findWindowWallsByGradient`), longitudinal membrane-window tracing (glides past narrow Test lines, stops at dark strip ends OR loss of parallel recessed window walls), 1D-vs-2D transverse variance rejection of text/QR/dials, automatic 180° flow-direction normalization, compact cassette-window canonical patch sizing, and `allow_portrait_90` cardinal tilt handling (`min_px_per_mm` default `6.5` for 1280px smartphone cassette windows; `min_focus_var` & `min_edge_sharpness` exposed in `configure()`).

### Verification & Before/After Real-World Benchmark
- **Native C++ (`make test`):** 100% pass across all unit tests, 7 harsh-lighting/shadow/tilt/zoom cases (`dAng = 0.00°–0.01°`, `dScale = 0.0%`, `6.0 ms/frame`), and all 6 simulated trajectories (`FreeHandJitterHold` 16-frame registered burst `4.87×` quieter).
- **WASM (`make wasm && node tests/wasm/test_lfa_wasm.mjs`):** **`205.2 KB`** binary, **`12.77 ms/frame`** on tilted/shadowed `960×640` RGBA (`angle = 14.49°`, `px/mm = 30.01`, `bg_MAD = 0.051`).
- **24-Image Real-World Single-Frame Catalog (`make eval_corpus`, mean `11.7 ms/frame` WASM):**
  - **Recessed Membrane Window Bullseyes (previously `0/8` cassettes, `0/7` busy desks):** Now locks directly onto the **recessed nitrocellulose window** (NOT the outer white plastic cassette!) on `SIEMENS_Healthineers_CLINITEST`, `Corona_positive` (busy bench with timer/mask/dropper/swab/leaflet!), `Rapid_SARS-CoV-2_Poland_01` & `02` (on white/green barcode box!), `Combination_COVID_flu_and_RSV` (~60° diagonal!), `COVID-19_rapid_test` (multi-cassette!), `Ireland` (white cassette on white desk under harsh flash!), `Pregnancy_test_strip` (bare dipstick on speckled counter!), and `Orient_Gene_strip` (bare strip on blue mat!).
  - **Negative Distractors:** `0/2` false-positives (`NHS` closed box & `SARS-CoV-2_01ASD` sealed pouch/swab both cleanly `NO_STRIP_FOUND`).
  - **Pre-Cropped Bare Strips (`fixed_roi` Pass C):** `4/4` `tracking (OK)` (`sample_high/med/neg` + `Orient_Gene_strip`, `BG MAD = 0.06–0.36`).
  - **Remaining Real-World Edge Cases Cataloged Honestly:** 2 false-feature locks on high-contrast black cassette markings (`ID: ____` underline in `Covid_rapid_flow_test`, QR bar in `LFT_positive`), 4 missed deeply shaded/wide-window cassettes (`Covid_result_positive`, `COVID_Self_Negative`, `Orient_gene_cassette`, `COVID-19-Antigen-with-Influenza-A-B`), and outer-edge expansion on 45° white-on-white `Positive_COVID-19_rapid_antigen_test.jpg`.

---

## [2026-12-05] Entry #012 — User-Selected Viewfinder Guides (`landscape`/`portrait` + Control Tick), Single `T_A` Default & 100-Frame Real-World Benchmark (`86%` Guided vs `49%` Unguided)

### Context / Goal
Build a clean 100-frame real-world quantifiable-strip benchmark (20 curated masters — both bare strips and cassettes, zero boxes/swabs/blank strips — × 5 handheld alignment perturbations), add user-selectable **Landscape / Portrait viewfinder guides with a center guideline and Control-line tick mark**, switch the default assay configuration to a single test line (`T_A`), and leverage tick-mark proximity to break close calls when `T_A` is as dark or darker than `C`.

### Changes Made
- **Viewfinder Guides & Single `T_A` Default (`computers/lfa/include/fia/computers/lfa_computer.hpp` & `computers/lfa/src/lfa_computer.cpp`):**
  - Added `LfaGuideOrientation` (`auto`, `landscape`, `portrait`) + `guide_tick_norm` (`0.65`), `guide_pos_sigma_frac` (`0.10`), `guide_angle_sigma_deg` (`12°`), and `guide_max_angle_dev_deg` (`32°`), all hot-configurable via JSON.
  - Emits 1:1 sensor-pixel `guide_axis` (dashed centerline) and `guide_tick` (`"C guide"` crossbar) overlays on every guided packet.
  - Guided detection focuses its ridge pyramid on the central `±32%` corridor around the guideline, weights candidates by angular + perpendicular + tick-mark proximity, locks `+u` direction to the chosen viewfinder orientation (zero 180° flips!), and projects the Control tick mark directly into `quantifyCanonicalPatch()` with a Gaussian proximity tie-breaker (`dist_rank^p` + `exp(-0.5*(dx_mm/2.8)^2)`) so `C` beats even a `3×` darker `T_A` line.
  - **Three Real-World Optical Fixes Discovered on the 100-Frame Benchmark:**
    1. Supported all 3 physical wall optics in `findWindowWallsByGradient()` & `wallEdgeSide()` (`Dark/Dark` bare strips, `Dark/Bright` directional-lit cassettes, and `Bright/Bright` deeply recessed shaded cassette windows inside brighter white plastic housings!).
    2. Relaxed `flank_sat` hard cliff (`0.30 → 0.52` guided) to tolerate cool-blue / warm-tungsten smartphone auto-white-balance on nitrocellulose.
    3. Evaluated `CLIPPED_EDGE` on the clamped quantification window corners rather than raw pre-clamp border contact on long edge-to-edge bare dipsticks.
  - Simplified default `LfaConfig::test_lines` to single Test line `{{"T_A", -5.5f}}` (updated `tests/wasm/test_lfa_wasm.mjs` and `examples/web_demo/index.html`, adding a **Viewfinder Guide Orientation** selector to the web demo).
- **100-Frame Quantifiable Real-Photo Benchmark (`tests/corpus/guided_masters.json`, `build_guided_dataset.mjs`, `eval_guided_100.mjs`, `make eval_guided`):**
  - 20 curated quantifiable real LFA masters (7 bare/open strips + 13 cassettes; 10 Landscape + 10 Portrait; including 3 `T_A >= C` strong-positive cassettes and busy desks) × 5 framing tiers (`Tight ±1°/1.5%`, `Nominal ±5°/5%`, `Loose ±9°/8%`, unknown zoom `0.80×–1.18×`) = **100 real-photo frames** with exact ground-truth `(ctrl_x, ctrl_y, angle_deg)`.
  - Head-to-head catalog & summary generated to `test_data/reports/lfa_guided_100_catalog.html` and `lfa_guided_100_summary.md`.

### Verification & 100-Frame Head-to-Head Results (`wasm/dist/lfa_computer.wasm`, `209.2 KB`, `12.5 ms/frame`)
- **All C++ tests (`make test`) & WASM tests (`test_lfa_wasm.mjs`):** 100% pass (`dAng = 0.00°–0.01°`, `dScale = 0.0%`, 16-frame registered burst `4.87×` quieter).
- **100-Frame Guided vs. Unguided GT Control-Line Lock Accuracy:**
  - **Overall:** **`86/100 (86.0%)`** Guided vs. `49/100 (49.0%)` Unguided (**`+37.0%` gain**, wrong-feature locks cut **`21 → 2`**, median C-error **`6.4 px`**, median angle error **`0.77°`**).
  - **Bare / Open Strips:** **`34/35 (97.1%)`** (`0` wrong locks) | **Cassettes:** **`52/65 (80.0%)`** vs. `24/65 (36.9%)` unguided (**`+43.1%`**).
  - **Landscape:** **`49/50 (98.0%)`** (`0` wrong locks) | **Portrait:** **`37/50 (74.0%)`**.
  - **By Alignment Closeness:** **Tight (`±1°, 1.5%`):** **`19/20 (95.0%)`** | **Nominal (`±5°, 5%`):** **`35/40 (87.5%)`** | **Loose (`±9°, 8%`):** **`32/40 (80.0%)`**.
  - **Hard Positives (`T_A >= C`):** **`13/15 (86.7%)`** vs. `2/15 (13.3%)` unguided (**`+73.3%` gain**, `0` wrong locks vs. `8` unguided!).


---

## [2026-12-05] Entry #013 — Stage-2 Full-Corridor Wall Refinement, Application Parameterization & Two-Phase Regularized 1D Profile Burst Evaluation

### Context / Goal
1. Eliminate residual alignment skew on clean strips where hand-deposited Control ink has a slight natural slant relative to the strip walls (e.g., `01_valeri_high_v0_tight.jpg` at `3.97°`).
2. Expose a clean, application-oriented parameter set separating detection optics (`conjugate_color`: `"magenta"` vs `"any"`), quantification optics (`channel`: default `"G"` green for magenta conjugate), two-step ALS baseline parameters (Step-1 global + Step-2 local shoulder + non-clipping negative floor + local `w/4` peak averaging), scale-invariant test-line spacing (`mm`, `strip_width_mult`, `auto`) with vicinity/SNR line confidence, and high-visibility dot/ring viewfinder guide styling.
3. Implement and empirically benchmark **Two-Phase Regularized 1D Profile Burst Registration** (`Phase 1:` Control-peak shift-only lock; `Phase 2:` Control-anchored full-profile pixel-wise scale optimization with configurable `burst_scale_penalty`), directly comparing `ProfileMean` vs. `ProfileMedian` vs. separate-frame quantification across real handheld jitter bursts, ultra-faint LoD strips, uncompensated ±5% camera Z-breathing, and transient glare/smudge outlier frames.

### Changes Made
- **Stage-2 High-Confidence Full-Corridor Refinement (`computers/lfa/src/lfa_computer.cpp`):**
  - After rough Control-line detection and longitudinal window tracing, resamples 15 evenly spaced full-resolution transverse slices across the entire visible strip/window lever arm (`[0.08..0.92] * vis_len`), jointly fitting top & bottom strip/window walls (`fit_t`, `fit_b`) for sub-0.1° orientation & exact `px_per_mm`.
  - Suppresses 5-band ink-line `tilt_refinement_deg` override whenever `wall_inliers >= 6` so naturally slanted deposited ink cannot skew strip-wall alignment.
- **Clean Application Parameterization (`computers/lfa/include/fia/computers/lfa_computer.hpp`, `lfa_computer.cpp`):**
  - **Optics:** `conjugate_color` (`"magenta"` default with soft `0.22×` neutral-black/gray suppression instead of hard cutoff so dark violet/purple lines survive cool LED lighting; `"any"` optional) + `channel` (`"G"`, `"Luma"`, `"R"`, `"B"`, `"G/R"`, `"R/G"`).
  - **Two-Step Baseline & Quantification:** `als_lambda_factor`, `als_log10_lambda`, `als_p`, `local_als_lambda_mult`, `local_als_p`, `local_bg_win_mult`, `peak_smooth_mult` (`0.25` = `w/4`), `baseline_clip_negative` (`false`), `baseline_neg_floor` (`-25.0`), `test_spacing_mode` (`"mm"`, `"strip_width_mult"`, `"auto"`), `test_offset_strip_mult`, `min_line_snr`, emitting per-line `snr` and vicinity-weighted `confidence`.
  - **Viewfinder Guide Styling:** `guide_tick_style` (`"dot"` default ring+center point, or `"tick"`), `guide_color`, `guide_tick_color`, `guide_line_width`, `guide_dot_radius`.
- **Two-Phase Regularized 1D Profile Burst (`computeRegisteredBurstAverage`, `quantifyFrom1DProfile`):**
  - Stores pre-`suppressNoise`, illumination-flattened `sig_rel_raw` profiles per frame (so frame-to-frame auto-exposure flicker and shifting shadows cannot hijack `ProfileMedian`, and `N = 1` matches single-frame quantification identically with zero double-smoothing!).
  - **Phase 1:** Sub-pixel (`0.25 px`) shift-only alignment locking every frame's Control peak onto the median-scale reference frame's Control peak (`s = 1.0`).
  - **Phase 2:** Anchored at `u = 0` (Control peak), searches `s ∈ [1 - burst_max_scale_dev, 1 + burst_max_scale_dev]` minimizing `MSE_norm(s) + burst_scale_penalty * (s - 1)^2` across the full profile (never relying on noisy faint Test-line positions!).
  - Supports `burst_agg_mode`: `"profile_median"` (default), `"profile_mean"`, `"image_median"`, `"image_mean"`, and `burst_frames` (default `5`).
- **Empirical Burst Benchmark (`tests/corpus/eval_burst_profiles.mjs`, `Makefile` target `eval_burst`):**
  - Generates visual SVG profile overlays and quantitative tables in `test_data/reports/lfa_burst_experiment.html` and `lfa_burst_experiment.md`.

### Verification & Empirical Results (`wasm/dist/lfa_computer.wasm`, `229.2 KB`)
- **C++ & WASM Test Suites (`make test`, `test_lfa_wasm.mjs`):** 100% pass; `FreeHandJitterHold` 16-frame burst noise floor drops **`10.80×`** (`0.572 → 0.053`); WASM `19.64 ms/frame` on tilted/shadowed `960×640` RGBA (`< 25 ms` budget).
- **100-Frame Guided Real-Photo Benchmark (`eval_guided_100.mjs`, `12.0 ms/frame` WASM):**
  - **`01_valeri_high`:** Angle error dropped from **`3.97°` → `0.00°`** across ALL 5 framing variants (`cErr = 2.5–3.6 px`).
  - **Overall Alignment Tightness:** Guided median C-error cut **39%** (**`6.4 px → 3.9 px`**), median angle error cut **`0.77° → 0.63°`**.
  - **Accuracy:** `84/100 (84.0%)` Guided vs `52/100 (52.0%)` Unguided (`+32.0%`), **`19/20 (95.0%)`** on Tight framing (`0` wrong locks), **`48/50 (96.0%)`** Landscape, **`33/35 (94.3%)`** Bare Strips (with `03_valeri_neg` 5/5 PASS after softening neutral-black suppression).
- **Multi-Frame Regularized 1D Profile Burst Studies (`make eval_burst`):**
  1. **Real-World Handheld Jitter (`5 real masters`, `N = 1..15`, `σ = 7` + ±2.5% zoom + lighting drift):** Exact `N = 1` identity (`MAD = 0.609` across all methods); `ProfileMean` MAD drops `0.609 → 0.280` and `ProfileMedian` drops `0.609 → 0.284` by `N = 15` (converging cleanly to real paper grain floor while separate-frame MAD stays stuck at `0.653`).
  2. **Ultra-Faint LoD Sensitivity (`True T_A = 3.32`, `True Neg = 0.06`, `σ = 11.0`, `N = 9`):**
     - `Single Frame (N=1)`: Neg bias = `1.34`, Faint Mean = `3.74`, Faint RMSE = `0.75`, LoD `d' = 4.3`.
     - `Separate-Frame Scalar Mean (N=9)`: Neg bias STILL `1.23` (averaging separate `max()` quantifications cannot cancel positive peak-selection noise bias!), Faint RMSE = `0.31`, `d' = 12.5`.
     - **`Registered ProfileMean (N=9)`:** Neg bias cut **2.5×** (`0.50`), **unbiased Faint Mean (`3.32` vs GT `3.32`)**, Faint RMSE = **`0.24`**, `BG MAD = 0.18`, `d' = 13.8`.
     - **`Registered ProfileMedian (N=9)`:** Neg bias = `0.58`, Faint Mean = `3.35`, Faint RMSE = **`0.24`**, **highest LoD `d' = 14.3`**.
  3. **Scale-Penalty Ablation (`±5.0%` uncompensated camera Z-breathing, `N = 9`):** Clean U-shaped regularization optimum at **`burst_scale_penalty = 8.0`**:
     - `penalty = 0.0` (unregularized): Faint RMSE `0.28`, `d' = 12.2`, Mod RMSE `0.97` (overfits faint noise slightly).
     - **`penalty = 8.0` (default optimum):** **Faint RMSE `0.23` (best)**, **`d' = 15.2` (best)**, **Mod RMSE `0.96`** (`3.3×` better than shift-only!).
     - `penalty = ∞` (shift-only `s = 1`): Faint RMSE degrades to `0.43` (`d' = 10.4`), Mod RMSE balloons `3.3×` to **`3.13`**.
  4. **Transient Outlier Glare/Smudge Stress Test (`1/5` or `1/9` frame corrupted at `T_A`):**
     - `N = 5`: `ProfileMean RMSE = 3.06 (maxErr = 5.9)` vs **`ProfileMedian RMSE = 0.29 (maxErr = 0.7)`** (**`10.6×` better outlier rejection!**).
     - `N = 9`: `ProfileMean RMSE = 1.88 (maxErr = 3.3)` vs **`ProfileMedian RMSE = 0.28 (maxErr = 0.5)`** (**`6.7×` better!**).

### Decisions & Lessons Learned
- **Always Aggregate Pre-`suppressNoise` Illumination-Flattened Profiles (`sig_rel_raw`):** Aggregating raw unflattened profiles lets per-frame auto-exposure/shadow ramps hijack `ProfileMedian` into selecting a single frame; conversely, aggregating post-`suppressNoise` profiles double-smooths even at `N = 1` and attenuates faint LoD lines before noise averaging occurs. Combining `sig_rel_raw` before `suppressNoise` solves both simultaneously.
- **Recommended Production Default:** **`burst_agg_mode = "profile_median"`** with **`burst_scale_penalty = 8.0`** and **`burst_frames = 5..9`** — it matches `ProfileMean` on ultra-faint LoD accuracy (`RMSE = 0.24`, highest `d' = 14.3`) while providing **`10.6×` better protection** against real-world handheld glare or motion-smear outlier frames.


---

## [2026-12-05] Entry #014 — Real-Time Rolling 1D Profile Aggregation, Rosner Generalized ESD Outlier Culling & LUMC `window.auc` Peak Shoulders

### Context / Goal
1. Stream stabilized multi-frame aggregated results at full camera frame rate (**rolling last-`N` frames**) while emitting a **single consistent `ResultPacket`** regardless of single-frame vs. rolling mode (one medoid key picture + one analysis packet on capture).
2. Provide a statistically consistent, small-`N`-safe outlier culling mechanism parameterized by confidence level (`rolling_outlier_confidence`) using a lightweight Student's-t lookup table instead of heavy exact p-value solvers.
3. Add the LUMC rolling endpoint-chord peak & shoulder detection algorithm (`window.auc` / `find.peaks` matching `ReferenceScripts/LUMC Paper Figure.png`) as a reusable `fia::tools` primitive, exposing left/right peak shoulder edges (`left_x_mm`, `right_x_mm`) on every quantified line and allowing users to choose between `local_bg_mode = "als"` (two-step `calculate_baseline`) and `"window_auc"`.

### Changes Made
- **Reusable 1D Signal Primitives (`tools/include/fia/tools/signal.hpp`, `tools/src/signal.cpp`):**
  - Added `evalWindowAUC()` & `findPeaksWindowAUC()` matching the exact endpoint-chord rule (`a < precision` included, `b > precision` excluded), deduplication by `(x1, x2, peak_index)`, and descending AUC ranking from `ReferenceScripts/LUMC Paper Figure.png`.
  - Added `studentTQuantile()` (1 KB exact `df = 1..30` + `df = ∞` lookup table with log-`p` and `1/df` interpolation, `< 0.2%` error), `grubbsUpperCriticalValue()`, and `detectUpperOutliersESD()` (one-sided upper **Rosner Generalized ESD** with backward scan to defeat 2-outlier masking and a relative scale floor to prevent false culling on quiet benches).
- **Rolling Profile Aggregation & Dual Local Background (`computers/lfa/include/fia/computers/lfa_computer.hpp`, `computers/lfa/src/lfa_computer.cpp`):**
  - Added `rolling_frames` (default `1`; `> 1` enables live rolling aggregation in `compute()`), `rolling_outlier_confidence` (default `0.0` disabled; e.g. `0.95`/`0.99` runs Rosner ESD on per-frame RMSE to the pointwise median profile before mean-aggregating retained frames), and `rolling_max_cull`.
  - Refactored shared `aggregateBufferedProfiles()` used by both live rolling `compute()` and explicit `computeRegisteredBurstAverage()`, tracking medoid `key_frame_index` (retained frame with lowest RMSE to final aggregated profile) and emitting `rolling_buffer_count`, `rolling_target`, `rolling_culled`, and `key_frame_index` inside the uniform `ResultPacket.data.quality` block.
  - Added `local_bg_mode` (`"als"` or `"window_auc"`), `window_auc_subtract_chord` (`false` = LUMC blue AUC down to global `y=0` baseline; `true` = subtract endpoint chord `L(x)`), `peak_win_mult` (`3.2`), and `peak_edge_precision` (`1e-4`), always emitting `left_x_mm`, `right_x_mm`, and `edges_valid` on both `control` and `lines[]`.
  - Automatically clears the rolling buffer on sustained `NO_STRIP_FOUND`/`NO_CONTROL_LINE` (`>= 2` frames) and skips duplicate video frames with identical non-zero timestamps.
- **Expanded Tests (`tests/tools/test_tools.cpp`, `tests/computers/test_lfa_computer.cpp`, `tests/wasm/test_lfa_wasm.mjs`):**
  - Added exact LUMC geometry parity test (`a < precision` vs `b > precision`), Student-t table accuracy checks, Rosner ESD 0 / 1 / 2-masked-outlier & ultra-quiet floor-guard tests, dual `local_bg_mode` + shoulder edge verification, live `N = 7` rolling ESD outlier culling test, and WASM `N = 5` rolling + `window_auc` latency test.

### Verification & Benchmarks
- **Native C++ (`make test`):** 100% pass with zero warnings (`-Wall -Wextra -Wpedantic -Werror`):
  - `[Dual Local BG]` `ALS TB = 19.5` | `WindowAUC TB = 21.3` (`edges = [-6.50, -4.50] mm`, `peak = -5.50 mm`, `AUC = 21.5`).
  - `[Rolling ESD N=7]` **`10.14 ms/frame`** (`+0.35 ms/frame` over single-frame `9.79 ms`), caught injected smear outlier (`culled = 1`, clean medoid `key_frame = 5`, `TB: Mean = 27.3` vs **`ESD = 19.2`**).
- **WASM (`make wasm && node tests/wasm/test_lfa_wasm.mjs`):** `252.7 KB` binary (~95 KB gzipped); 5-frame live rolling + Rosner ESD (`0.99`) + LUMC `window_auc` ran at **`16.14 ms/frame`** (`TA = 21.6`, `AUC = 21.7`, `edges = [-6.51, -4.47] mm`, `key = #5`, `0` false culls on clean frames).


---

## [2026-12-05] Entry #015 — Warrick Method Unification (`Step-2 Local ALS -> window.auc`), Cassette Rolling Hysteresis & Odd Rolling Window Sizes

### Changes Made
- **Warrick Method Unified on Step-2 Local ALS Baseline (`tools/include/fia/tools/signal.hpp`, `computers/lfa/include/fia/computers/lfa_computer.hpp`, `computers/lfa/src/lfa_computer.cpp`):**
  - Renamed the rolling endpoint-chord method to the **Warrick method** (`local_bg_mode = "warrick"`, with `"window_auc"` retained as an alias, and `warrick_subtract_chord`).
  - Always applies Step-2 localized shoulder `baselineALS` first and feeds `diff = z3 - local_als.baseline` (so `y = 0` is the clean local shoulder baseline!) into the Warrick `window.auc` detector—completely eliminating residual Step-1 pedestal differences (e.g., `02_valeri_med` `C = 116.8 / 116.8` and `T_A = 0.7 / 0.7` exact match between `als` and `warrick` across all 19 detectable real masters!).
- **Fixed Cassette Rolling-Buffer Boundary Reset (`eff_len_mm` Hysteresis):**
  - Hysteresis-locked `eff_len_mm` within `±3.0 mm` of the active rolling buffer's canonical width in `compute()`, stopping `±0.2 mm` cassette window-length jitter across 2 mm quantization steps from clearing `burst_patches_` mid-stream (`15_lft_blue_mat_pos` jumped `buf=1 → 8/9`, `18_boson_barcode_faint` jumped `buf=2 → 8/9`).
- **Odd Rolling Buffer Sizes `{1, 3, 5, 7, 9, 11, 13, 15}`:**
  - Enforced `sanitizeRollingFrames()` clamping/snapping `rolling_frames` to odd `{1, 3, 5, 7, 9, 11, 13, 15}` (recommended live preset `9`, single-frame default `1`).

### Verification & Empirical Findings
- **`make test` + `make wasm` + `node tests/wasm/test_lfa_wasm.mjs`:** 100% pass (`252.6 KB` WASM, `16.04 ms/frame` 5-frame rolling Warrick mode, `ALS TB = 19.5` vs `Warrick TB = 19.5`).
- **Updated 100-Frame + 20-Master Rolling Benchmark (`eval_guided_100.mjs`):**
  - **19/19 detectable real masters:** exact `0.0`-count `C` parity between `ALS` and `Warrick`, and **19/19 (100%)** medoid key frames stayed clean (never selected the injected glare frame `#5` in `N = 9` ESD `0.99`).
  - **95 magenta-line frames (excluding blue-line `11_combo_rsv_flu`):** **`82/95 (86.3%)`** Guided (`19/20 = 95%` Tight, `12.0 ms/frame` WASM).
- **`"magenta"` vs `"any"` Conjugate A/B Benchmark (100 frames):**
  - Unguided: **`+5.0%`** lift (`47/100 → 52/100`, cutting wrong locks `22 → 19`, especially on barcode-heavy `18_boson_barcode_faint` and `08_siemens_clinitest`).
  - Guided: identical `82/95 (86.3%)` with 1 fewer wrong lock (`3` vs `4`) because the viewfinder corridor already excludes out-of-window barcodes while `"any"` still keeps the chroma proposal pyramid.


---

## [2026-12-05] Entry #016 — Gaussian Distance-Penalized Test-Line Peak Localization & Non-Overlapping Bottom Test Labels

### Changes Made
- **Gaussian Positional Prior for Test-Line Peak Finding (`computers/lfa/include/fia/computers/lfa_computer.hpp`, `computers/lfa/src/lfa_computer.cpp`):**
  - Left Control-line detection untouched; replaced the brittle hard `±0.68 mm` Test-line search box with interior 1D peak discovery (`findPeaks1D`) ranked by Gaussian-penalized peak magnitude `val * exp(-0.5 * ((x - x_guess) / sigma)^2) / DistRank^p` around the guessed Test-line offset (respecting Voronoi midpoints between multiple Test lines and avoiding left bevel walls / Control band).
  - Exposed `test_search_sigma_sw` (default `3.5` stripe-widths, modeling manufacturing positional variability) and `test_dist_rank_power` (default `0.0` = pure smooth Gaussian prior); requires `val >= max(3.5 * bg_noise_mad, 4.0)` to pull the anchor away from the guessed location so negative strips stay anchored at `expected_x` with zero false-positive jumping.
  - Recentered Step-2 local shoulder ALS and Warrick `window.auc` shoulders directly on the winning Test peak.
- **Non-Overlapping Bottom Test-Line Labels (`appendOverlays`):**
  - Emits `test_line` without an inline top label and adds a dedicated `test_line_label` (`OverlayPrimitive::makeText`) anchored cleanly below the bottom endpoint of the Test line (or on the opposite side in Portrait), eliminating overlap with `control_line`'s top label.

### Verification
- **`make test` + `make wasm` + `node tests/wasm/test_lfa_wasm.mjs`:** 100% pass (`271.3 KB` WASM, `16.35 ms/frame` 5-frame rolling Warrick mode).
- **100-Frame Benchmark (`eval_guided_100.mjs`, `12.2 ms/frame` WASM):**
  - **`08_siemens_clinitest` (all 5 variants):** `C = 172.4–174.0`, **`T_A = 221.3–222.7`** (`T/C = 1.28–1.29`, `peak_x = -7.58..-7.63 mm`), bottom label 80 px below top `C` label.
  - **All strong-positive cassettes recovered with `0.0` count ALS/Warrick parity:** `08_siemens` (`4.6 → 221.1`), `10_oab_t_darker` (`2.1 → 232.4`), `12_covid_res` (`2.0 → 144.9`), `15_lft_blue_mat` (`0.7 → 41.3`), `16_ireland_flash` (`0.7 → 159.5`), `17_acon` (`1.2 → 175.8`), `19_nadal` (`3.6 → 199.7`), `06_pregnancy` (`55.1`).
  - **Zero false positives on negative strips:** `03_valeri_neg` (`1.0`), `04_orient_bare` (`0.6`), `05_orient_open` (`0.5`), `09_orient_cassette` (`1.1`), `13_mylab` (`1.1`), `20_dual_cassette` (`0.7`).


---

## [2026-12-05] Entry #017 — Flip-Invariant mm-Parameterized Test Search, Raw Pixel AUC Ratios & Modular 3-Fast-View JS Plotting (`wasm/js/fia-plot.js`)

### Changes Made
- **C++ / WASM Core Refinements (`computers/lfa/include/fia/computers/lfa_computer.hpp`, `computers/lfa/src/lfa_computer.cpp`):**
  - Parameterized Gaussian Test-line soft search SD directly in `mm` (`test_search_sigma_mm = 3.15f`, with `test_search_sigma_sw` retained as an alias).
  - Added flip-invariant interior Test-line search (`auto_test_direction = true`): automatically searches from Control toward the longer interior half of the detected strip regardless of 180° strip flip.
  - Exposed configurable peak-pull noise floor (`min_peak_mad_mult = 3.5f`, `min_peak_abs_floor = 4.0f`).
  - Switched `auc` to **raw pixel units** along the canonical x-axis (avoiding guessed-scale error on fixed-camera setups) and emitted scale-invariant **`auc_ratio_to_control`** (`AUC_T / AUC_C`) alongside peak **`ratio_to_control`** and **`pose.px_per_mm`** (`scale` estimate), with `compute_auc = true` by default.
  - Emitted crop geometry (`pose.strip_length_px`, `pose.strip_width_px`, `pose.control_norm_x`) and display/crop defaults (`display.{plot_y_max=150, plot_asinh=false, plot_asinh_cofactor=5, crop_pad_trans_px=10, crop_pad_long_px=30}`) inside `ResultPacket.data`.
- **Zero-Dependency 60 FPS Canvas2D Plotting & Capture Module (`wasm/js/fia-plot.js`):**
  - Provides both a framework-agnostic JS API (`window.FiaPlot`) and one-tag Custom Elements **`<fia-lfa-plot>`** (Fast View #2: live rolling packet view) and **`<fia-lfa-capture>`** (Fast View #3: standalone captured result with interactive mouseover crosshair + `exportSnapshot()`), pairing with `fia-overlay.js` (Fast View #1) for 3 modular fast views ready for R Shiny (`R-Package-USBCamera`) and Firebase PWAs.
  - Features Control-anchored X-axis (zero horizontal jitter), fixed Y-axis (`150` default) with optional **`asinh(y / cofactor)`** scaling (`cofactor = 5`), toggleable 1-panel (mobile default) / 2-panel (desktop default) fixed-height layout, shaded Warrick peak bands + shoulder point markers, and **`FiaPlot.extractAlignedStripCrop()`** (`10 px` transverse, `30 px` longitudinal end padding) rendered flush beneath the un-numbered X-axis as the visual X-axis reference.
- **Updated Web Demo (`examples/web_demo/index.html`):**
  - Wired all 3 fast views live with rolling window selector (`{1,3,5,7,9,11,13,15}`, default `9`), Rosner ESD dropdown, ALS/Warrick toggle, Test guess/SD/MAD controls, and instant rolling capture into `<fia-lfa-capture>`.

### Verification
- `make test`: 100% pass (`ALS TB = 19.5` vs `Warrick TB = 19.5`, raw pixel `AUC = 432.7`, live `N = 7` rolling ESD `10.07 ms/frame`).
- `make wasm` + `node tests/wasm/test_lfa_wasm.mjs`: `272.8 KB` WASM, `16.34 ms/frame` 5-frame rolling Warrick mode (`TA = 20.2`, raw pixel `AUC = 457.3`), and `fia-plot.js` module/asinh verification passed.


---

## [2026-12-05] Entry #018 — Living Scientific Methods & Architecture Specification (`docs/METHODS_AND_ARCHITECTURE.md` + `.pdf`)

### Context / Goal
Produce a living, manuscript-grade Methods & System Architecture reference tracked alongside code in GitHub—documenting all optical, geometric, statistical, and visualization mathematics, hot-reloadable JSON parameters, `ResultPacket` v1.0 schemas, and empirical benchmarks, paired with publication-quality R `ggplot2` + SVG figures and an automated zero-dependency PDF build pipeline.

### Changes Made
- **Living Methods & Architecture Specification ([`docs/METHODS_AND_ARCHITECTURE.md`](docs/METHODS_AND_ARCHITECTURE.md)):**
  - 9 structured sections covering the 5-layer streaming architecture, Control-anchored dual-scale registration + Stage-2 15-slice parallel-wall refinement, 2-step $O(N)$ Pentadiagonal $LDL^T$ ALS, flip-invariant Gaussian Test-line prior, Warrick `window.auc` peak-shoulder & raw-pixel AUC method, 2-phase regularized rolling profile alignment + one-sided Rosner Generalized ESD (1 KB Student-t LUT), 3 modular Fast Views (`fia-overlay.js`, `<fia-lfa-plot>`, `<fia-lfa-capture>`) with `asinh` scaling math, complete `LfaConfig` & `ResultPacket` v1.0 interface tables, empirical benchmarks, and reproducibility commands.
- **Reproducible Figures (`docs/figures/`, `docs/scripts/generate_figures.R`):**
  - Vector architecture & registration schematics (`fig1_architecture.svg`, `fig2_detection_registration.svg`), copied geometric Warrick chord schematic (`fig3b_warrick_chord_schematic.png`), and 3 data-driven R `ggplot2` + `patchwork` multi-panel figures (`fig3_two_step_als_and_warrick.png`, `fig4_rolling_esd_and_scale_penalty.png`, `fig5_guided_100_benchmark.png`).
- **Zero-Dependency PDF Builder (`docs/scripts/build_pdf.mjs`) & `make docs`:**
  - Converts Markdown + LaTeX math + grouped-row tables + embedded SVGs/PNGs into clean print-styled HTML and renders [`docs/METHODS_AND_ARCHITECTURE.pdf`](docs/METHODS_AND_ARCHITECTURE.pdf) (12 pages) via headless Chrome (`make docs`).

### Verification
- Ran `make docs` (`Rscript docs/scripts/generate_figures.R` + `node docs/scripts/build_pdf.mjs`): 0 leaked LaTeX tokens, clean 12-page PDF visually verified page-by-page.


---

## [2026-12-06] Entry #019 — Finite-Support Beta Prior, 20-Strip Adaptive Warrick Window Study, `W`-Relative Scaling & Methods Doc v1.1

### Context / Goal
Eliminate Test-line drift onto distant cassette bevels/shadows, replace static Warrick window widths with an empirically grounded adaptive optimization driven by the strong Control peak, establish how 1D analysis parameters scale relative to the optimized peak width $W$, improve plot-to-spreadsheet alignment (`px_<k> (~<num> mm)`), default live camera feeds to `2×` zoom, and document the complete study and mathematical formulation in `docs/METHODS_AND_ARCHITECTURE.md` (+ `.pdf`).

### Changes Made
- **Finite-Support Skewed Beta Test-Line Prior, Strict One-Sided Guided Polarity & Continuous Chroma (`computers/lfa/include/fia/computers/lfa_computer.hpp`, `computers/lfa/src/lfa_computer.cpp`):**
  - Replaced the infinite-tail Gaussian Test-line prior with a finite-support skewed Beta prior (`test_use_beta = true`, `test_min_dist_mm = 3.5`, `test_beta_mode_t = 0.2`, `test_search_sigma_mm = 1.0`, default `test_offset_mm = -5.0` → exact `[3.5, 11.0] mm` window, `k = 9.0`, `Beta(2.8, 8.2)`, strictly zero at both boundaries).
  - Enforced strict one-sided Test-line direction in Guided mode (LEFT ONLY in Landscape, DOWN ONLY in Portrait) with automatic state reset on orientation switch, fixed Control-anchored `26.0 mm` box (`fixed_box_from_control = true`), bold guide styling (`guide_line_width = 6.0`, `guide_dot_radius = 24.0`), and result-based steadiness lock (`lock_max_ctrl_rel_dev = 0.03`, `lock_require_zero_outliers = true`).
  - Replaced any discrete chroma heuristics with a purely continuous white-balanced RGB-ratio discriminator `1 / max(0.05, r_rel^p)` (`magenta_ratio_penalty = 2.0`, zero hard clamps).
- **Control-Driven Adaptive Warrick Window Optimization (`lfa_computer.hpp`, `lfa_computer.cpp`):**
  - Added iterative marginal-AUC knee optimization on the high-SNR Control line (`adaptive_peak_window = true`, `adaptive_win_min_mult = 1.2`, `adaptive_win_max_mult = 4.6`, `adaptive_auc_gain_thresh = 0.055`, capped below `0.95 * test_min_dist_mm`), stopping when peak-normalized marginal AUC gain `(dAUC_zero / dw) / H_C <= 0.055` or immediately if chord collision shrinks span / lowers AUC.
  - Applied the Control-optimized window `w_auc` identically to Control and all Test lines, automatically expanded Step-2 local ALS half-width to `max(local_bg_win_mult * sw_px, 0.72 * w_auc)`, and emitted `quality.peak_window_px` and `quality.peak_window_mm` in `ResultPacket`.
- **JS SDK Upgrades (`wasm/js/fia-plot.js`, `wasm/js/fia-camera-source.js`, `wasm/js/fia-stream.js`, `wasm/js/fia-worker.js`):**
  - Updated `<fia-lfa-capture>` crosshair readout to pixel-first `px_<k> (~<num> mm)` matching exported spreadsheet vector columns 1:1.
  - Added hardware WebRTC `setZoom()` + lossless center-crop digital zoom fallback `setDigitalZoom()` (`2×` default in capture apps) and propagated `?v=<hash>` cache-busting query strings into `fia-worker.js` `locateFile`.
- **Living Documentation v1.1 (`docs/METHODS_AND_ARCHITECTURE.md`, `docs/METHODS_AND_ARCHITECTURE.pdf`, `docs/scripts/build_pdf.mjs`):**
  - Added Sections 4.4 (Adaptive Warrick Window algorithm & calculus identity), 4.5 (10-row `W`-relative 1D parameter scaling map), 5.4 (Result-Based Steadiness Lock), and 8.3 (20-master real-world window sweep table & chord-collapse trajectories), and updated Sections 3.3, 3.4, 4.2, 6, 7.1, 7.2, and 9.

### Experiments & Empirical Findings
- **20-Master Real-World Adaptive Window Study (`test_data/guided_100/*_v0_tight.jpg`, `17/20` detected cleanly, canonical `24 px/mm`, `w = 17..137 px`, step `6 px`):**
  - Physical Control FWHM spans nearly `2×` across real strips (`0.79 mm` / `19 px` on `05_orient_open_tray` to `1.46 mm` / `35 px` on `02_valeri_med`).
  - Normalized marginal gain `g(W) = (dAUC_0 / dW) / H_C ≈ (y(x1) + y(x2)) / (2 H_C)` provides a universal exposure-invariant stopping knee at `W_opt ≈ 2.1–2.5× FWHM` (median `2.22×`), capturing `97.4–98.8%` of plateau AUC while shrinking sharp-strip windows by `40%` (`69 → 41 px`) and rescuing broad-strip tails (`end/H` `6.5–6.7% → 3.7–4.6%`).
  - Demonstrated catastrophic chord collapse on `01_valeri_high` past `119 px` (`span` drops `113 → 100 → 56 → 32 px`, `g = -0.340` at `131 px`, `-0.845` at `137 px`), completely prevented by the `0.055` knee rule and span/AUC-drop guard.

### Verification
- `make test` (including new `[Beta Finite Window]`, `[Beta Skew]`, `[One-Sided Guided]` tests): 100% pass.
- `make wasm && node tests/wasm/test_lfa_wasm.mjs`: `288.5 KB` WASM, 100% pass.
- Rebuilt `docs/METHODS_AND_ARCHITECTURE.pdf` via `node docs/scripts/build_pdf.mjs`: 0 leaked LaTeX tokens.
