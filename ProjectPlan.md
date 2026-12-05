# FastImageAnalysis (`C-Library-FastImageAnalysis`) — Living Project Plan

> **Status:** Phase 0 — Architecture & Foundation Established  
> **Last Updated:** 2026-12-04  
> **Primary Target:** C++17 → WebAssembly (WASM) + JS Streaming SDK for Web Apps (`R-Package-USBCamera` Shiny apps, Firebase/Mobile PWAs, Browser Web Apps)  
> **Core Namespace / Library:** `fia` (`libfia`)

---

## 1. Vision, Goals & Roadmap of Use Cases

### 1.1 The Problem
Interactive lab and diagnostic applications built in **R Shiny** or modern web frameworks (Firebase mobile apps, browser apps) struggle with real-time image analysis when frames must round-trip from the browser to an R or Python backend (often 500 ms–2+ seconds per frame). That latency makes live camera alignment, instant visual overlays, and real-time quantification unusable—especially when a user is holding a camera free-hand or sliding a diagnostic strip under a USB microscope.

### 1.2 The Vision
Build a **reusable, modular, zero-dependency C++17 toolbox** compiled to **WebAssembly (WASM)** that transforms any live video stream (USB camera, webcam, smartphone camera, or static image) into a real-time **stream of structured Result Packets** directly inside the browser:

```text
Video Stream (30 FPS) ─► [ Precompiled WASM Analyzer ] ─► Result Packet Stream (10–30 FPS)
                                                            ├──► Instant local visual overlays (0 ms RTT)
                                                            └──► Compact JSON metrics/profiles (~2 KB) to Shiny / Web App
```

Because the math core is clean, self-contained C++17 with a stable C ABI, we write and validate each algorithm **once** and can deploy it everywhere—starting with web apps (WASM) today, while keeping native desktop/R/Python/embedded diagnostic-instrument compilation effortlessly available whenever needed.

### 1.3 Target Applications (Now → Future)
1. **Application 1 (MVP — Current Focus): Real-Time Lateral Flow Assay (LFA) Reader**
   - Works first with the **ANMO Dino-Lite Edge 3.0** USB camera via [`R-Package-USBCamera`](../R-Package-USBCamera) (Mac/PC Shiny apps) and standalone browser/phone web apps.
   - Handles **free-hand angular misalignment** (tilted strips) and **self-adjusting zoom scale** (camera closer/farther from strip), as well as fixed-mount parity mode matching `ReferenceScripts/`.
   - Outputs live registration state (`searching` / `detected` / `locked`), Test & Control line intensities, `T/C` ratios, 1:1 sensor-pixel overlay coordinates, and optional 1D signal/baseline profile vectors.
2. **Application 2 (Future): Sample Tube Array Quantification + Barcode Scanning**
   - Port and generalize the 4×3 tube array registration and annular multi-sector masking in `ReferenceScripts/Points.py` (`TubeArrayAnalyzer`).
   - Pair with an optional `BarcodeAnalyzer` plugin (e.g., `zxing-cpp`) inside a composite `PipelineAnalyzer` to read sample IDs and quantify tube features simultaneously.
3. **Application 3 (Future): Lab Inventory Bottle Cataloger**
   - Run a lightweight client-side `LabelCaptureAnalyzer` (framing, sharpness/focus score, glare detection, temporal stability lock) to automatically capture a crisp bottle-label image and hand off only that clean frame to an AI/cloud backend for OCR, inventory entry, and automated SDS/datasheet retrieval.

### 1.4 Non-Goals (For Now)
- **No native Mac/PC binary installer or distribution packaging yet:** All user interfaces are web-based (Shiny, Firebase, browser PWAs), so production builds target **C++17 → Emscripten WASM + JS SDK**. Local native `clang++` builds are used strictly for fast sub-second developer unit testing.
- **No OpenCV/Eigen/SciPy in the core library:** Keeping the core zero-dependency keeps the WASM binary tiny (~100–150 KB vs. ~10 MB for `opencv.js`), avoids third-party license/SBOM tangles, and minimizes FDA/IEC 62304 SOUP (Software of Unknown Provenance) risk if later integrated into diagnostic equipment.

---

## 2. System Architecture

### 2.1 Five-Layer Modular Stack
Dependencies flow strictly downward. Core algorithms never know about WebRTC, browsers, Shiny, DOM elements, or file I/O.

```mermaid
flowchart TD
    subgraph L5["Layer 5: Host Applications & Camera Sources"]
        S1["R Shiny App + R-Package-USBCamera (Dino-Lite / USB)"]
        S2["Standalone Web / Firebase Phone PWA (getUserMedia)"]
        S3["Developer Test Harness & Synthetic Simulator"]
    end

    subgraph L4["Layer 4: Client Streaming SDK & Bindings"]
        JS1["FIAStream (Frame Sampler, Orientation Bake, Backpressure)"]
        JS2["Web Worker Host (libfia.wasm off main UI thread)"]
        JS3["OverlayRenderer (1:1 Sensor-Pixel SVG / Canvas)"]
        JS4["USBCamera Plugin Adapter"]
    end

    subgraph L3["Layer 3: Stable C99 ABI (include/fia/fia_c_api.h)"]
        C1["Opaque Analyzer Handles, Zero-Copy RGBA Input, JSON/Typed Results"]
    end

    subgraph L2["Layer 2: Pluggable Domain Analyzers (IAnalyzer)"]
        A1["LfaAnalyzer (Free-Hand Pose + Scale + ALS + N-Line Quant)"]
        A2["PipelineAnalyzer (Composes N Analyzers per Frame)"]
        A3["Future: TubeArrayAnalyzer (Points.py)"]
        A4["Future: BarcodeAnalyzer (Optional ZXing Plugin)"]
        A5["Future: LabelCaptureAnalyzer (Focus/Framing Gate)"]
    end

    subgraph L1["Layer 1: Zero-Dependency C++17 Core Primitives (libfia_core)"]
        P1["core: ImageView, PixelFormat, Geometry, Pose2D, OverlayPrimitive"]
        P2["ops::color: Channel Extract (R/G/B/Luma/G-over-R/R-over-G), Crop, Rectify"]
        P3["ops::filter: IntegralImage, O(1) Stripe Filter, Separable Gaussian, LocalMaxima, BFS Centroid"]
        P4["ops::pose: Strip/Window Segmentation, 2nd Moments Orientation, Scale Estimator"]
        P5["ops::signal: Bilinear LineProfile, O(N) Pentadiagonal ALS, SuppressNoise, Median, Peaks/AUC"]
    end

    S1 --> JS4
    S2 --> JS1
    JS4 --> JS1
    JS1 --> JS2
    JS1 --> JS3
    JS2 -->|"WASM"| C1
    S3 -->|"Fast Local C++ Tests"| L2
    C1 --> L2
    L2 --> L1
```

### 2.2 Minimal Universal Result Packet Contract (`schema_version: "1.0"`)
To maximize reusability across all future applications (LFA, barcodes, sample tubes, bottle inventory, microscopy), `USBCamera` and standalone web hosts assume **only 3 required top-level blocks** (`meta`, `status`, `data`) plus **2 optional host-accelerated blocks** (`overlays`, `vectors`):

* **`meta` (Required):** Frame bookkeeping (`analyzer_id`, `analyzer_version`, `frame_index`, `timestamp_ms`, `elapsed_ms`, `width`, `height`).
* **`status` (Required — Rich Object/List):** Captures nuanced live state so hosts can automate status badges, user coaching, invalid-data suppression, and auto-capture triggers:
  * `state`: `"searching" | "degraded" | "tracking" | "locked" | "error"`
  * `ok` (bool): Whether `data` is valid/quantifiable (when `false`, `data` is `null` so bad/glare/absent frames never leak as `0.0` readings!).
  * `stable` (bool): Whether target pose & readings are temporally steady (hands-free auto-capture trigger).
  * `confidence` (0..1, optional): Overall detection confidence.
  * `codes` (list of strings): Machine-readable nuance/warning/error flags (e.g., `["GLARE_SATURATED", "TOO_FAR"]`, `["CLIPPED_EDGE"]`, `["LOW_FOCUS"]`).
  * `message` (string): Human-readable live coaching or error text.
* **`data` (Required — 100% Flexible):** Analyzer-defined JSON payload passed through untouched by `USBCamera` (e.g., LFA `{ pose, control, lines, ratios }`, Barcode `{ symbology, value }`, Tubes `{ grid_angle_deg, wells }`, Bottle `{ sharpness, glare_fraction }`).
* **`overlays` (Optional):** Standardized geometric ROI primitives (`line`, `rect`, `polygon`, `circle`, `point`, `polyline`, `text`) in oriented sensor-pixel space so the browser renders 1:1 visual feedback at **0 ms RTT** without asking R to think.
* **`vectors` (Optional — Transport-Optimized):** Named large 1D numeric arrays (e.g., LFA `x_mm`, `raw`, `bg`, `sig_rel`). Transferred as **zero-copy binary `Float32Array`** between WASM ↔ Web Worker ↔ Browser JS, and serialized over Shiny WebSockets via a generic host knob (`vectors_mode = "none" | "downsampled" | "full"`). Analyzers without large arrays omit `vectors` at zero cost.

```cpp
namespace fia {

enum class PixelFormat : uint8_t { Gray8, RGB8, RGBA8, BGRA8, GrayF32 };

struct ImageView {
    const uint8_t* data = nullptr;
    int width = 0;
    int height = 0;
    int stride_bytes = 0;
    PixelFormat format = PixelFormat::RGBA8;
};

struct FrameMeta {
    uint64_t frame_index = 0;
    double timestamp_ms = 0.0;
};

enum class StatusState : uint8_t { Searching, Degraded, Tracking, Locked, Error };

struct AnalysisStatus {
    StatusState state = StatusState::Searching;
    bool ok = false;                     // True only when `data_json` is valid/quantifiable
    bool stable = false;                 // True when temporally steady across K frames
    float confidence = 0.0f;             // 0.0 .. 1.0
    std::vector<std::string> codes;      // Machine-readable flags: e.g. "TOO_FAR", "GLARE_SATURATED"
    std::string message;                 // Human-readable live hint / error message
};

struct OverlayPrimitive {
    enum class Kind : uint8_t { Line, Rect, Polygon, Circle, Point, Polyline, Text };
    Kind kind;
    std::string role;          // Semantic tag: "strip_box", "scan_band", "control_line", "test_line", "barcode"
    std::string label;         // Optional annotation text
    std::string color_hex;     // Default stroke/fill color (host UI may theme by role)
    float stroke_width = 2.0f;
    bool dashed = false;
    std::vector<float> coords; // Oriented frame pixel coordinates (top-left origin)
};

struct NamedSeries {
    std::string name;          // e.g., "x_mm", "raw", "bg", "sig_rel", "smooth"
    std::vector<float> values; // Transferred as binary Float32Array across WASM/Worker boundary
};

struct AnalysisResult {
    std::string analyzer_id;
    std::string analyzer_version;
    uint64_t frame_index = 0;
    double timestamp_ms = 0.0;
    double elapsed_ms = 0.0;
    int width = 0;
    int height = 0;

    AnalysisStatus status;
    std::string data_json;                  // Flexible analyzer-specific JSON payload (or "null" when !status.ok)
    std::vector<OverlayPrimitive> overlays; // Optional 1:1 sensor-pixel ROI primitives
    std::vector<NamedSeries> vectors;       // Optional large 1D numeric vectors
};

class IAnalyzer {
public:
    virtual ~IAnalyzer() = default;
    virtual std::string id() const = 0;
    virtual std::string version() const = 0;
    virtual bool configure(std::string_view json_config, std::string& error_out) = 0;
    virtual AnalysisResult analyze(const ImageView& frame, const FrameMeta& meta) = 0;
    virtual void reset() = 0; // Clears temporal tracking/smoothing state between samples
};

} // namespace fia
```

### 2.3 Coordinate Space Contract (Preventing Rotated/Flipped Overlay Bugs)
- All pixel coordinates use **top-left origin** `(0, 0)` with `+x` right and `+y` down, matching HTML `<canvas>` and SVG `viewBox="0 0 W H"`.
- Camera orientation calibration (`rotation` 0°/90°/180°/270°, `flipH`, `flipV`) is baked by the frame sampler **before** passing the `RGBA` buffer to WASM, producing an oriented buffer of dimensions `(orientedW, orientedH)`.
- Every `OverlayPrimitive` returned by an analyzer is strictly in `(0..orientedW, 0..orientedH)` pixel space, guaranteeing exact 1:1 visual lock regardless of camera rotation, flipping, or viewport aspect ratio.

---

## 3. Cross-Repository Integration (`R-Package-USBCamera` & Standalone Web Apps)

### 3.1 Separation of Concerns
- **`C-Library-FastImageAnalysis`** owns:
  - The C++17 core, analyzers, synthetic simulator, and WASM build (`dist/wasm/libfia.wasm` + `libfia.js`).
  - The framework-agnostic JS Streaming SDK (`bindings/js/`): Web Worker manager, `FIAStream` video-to-packet loop, `OverlayRenderer`, and `WebRTCCameraSource` (works on phones via `facingMode: "environment"` and desktop webcams/USB cameras with zero Shiny dependency).
  - Thin `USBCamera` adapter (`bindings/js/usbcamera-adapter.js`) and an optional R helper (`fia_html_dependency()`) so Shiny apps can drop in the WASM bundle via `htmltools::htmlDependency()`.
- **`R-Package-USBCamera`** remains **completely analyzer-agnostic** and gains a generic live-analysis extension API:

```mermaid
sequenceDiagram
    participant Cam as Camera (<video> @ 30fps)
    participant USBCam as USBCamera / FIAStream Loop
    participant Worker as Web Worker (libfia.wasm)
    participant Ovl as Local Overlay Layer (Canvas / SVG)
    participant App as Host App (R Shiny / Firebase UI)

    Cam->>USBCam: Video frame arrives
    alt Worker is busy
        USBCam->>USBCam: Drop frame (backpressure — never queue lag)
    else Worker is idle
        USBCam->>USBCam: Bake rot/flip onto reusable canvas -> RGBA buffer
        USBCam->>Worker: postMessage(buffer [Transferable])
        Worker->>Worker: fia_analyze_rgba() (~3–8 ms)
        Worker-->>USBCam: Result Packet (metrics + overlays + optional profile)
        USBCam->>Ovl: Draw overlays locally immediately (0 ms RTT)
        USBCam-->>App: Emit throttled Result Packet (e.g., 5–15 Hz, ~2 KB JSON)
    end
    App-->>Worker: Hot-update config JSON (sliders/presets without stopping stream)
```

### 3.2 Planned `R-Package-USBCamera` Extensions (Phase 4)
1. **Client-Side Registry & Live Overlay (`inst/www/usb_camera.js`):**
   - `window.USBCameraAnalyzers.register(name, factory)` registers any analyzer implementing `{ init(config), analyzeFrame(rgba, width, height, meta) -> Promise<ResultPacket>, updateConfig(config), reset(), destroy() }`.
   - `USBCameraInstance` adds:
     - `attachAnalyzer(name, config, options)` (`fps`, `autoOverlay`, `sendToShiny`, `shinyThrottleMs`, `vectorsMode: "none" | "downsampled" | "full"`).
     - Single-in-flight frame loop (`requestVideoFrameCallback` with `requestAnimationFrame` fallback) that drops frames if the worker is busy.
     - Built-in client-side **ROI-to-SVG/Canvas Overlay Renderer** converting `packet.overlays` directly into `customOverlayEl` (`viewBox="0 0 orientedW orientedH"`) at **0 ms RTT** (no R round-trip!).
     - Lightweight Shiny event emission to `input[[ns("analysis_result")]]`.
2. **R-Side ROI-to-SVG Helper (`R/overlay.R`):**
   - Add `cameraOverlayROIs(rois, width, height, ...)` accepting the **exact same ROI primitive schema** (`line`, `rect`, `polygon`, `circle`, `point`, `polyline`, `text`) and returning a 1:1 pixel-locked `cameraOverlaySVG(...)` tag—making it effortless to author static alignment guides, customize/filter overlays from R, or render saved Result Packet ROIs in reports and snapshot views.
3. **Unified Paired Capture (`CaptureBundle`) & Optional Multi-Frame Averaging:**
   - Note: `USBCamera`'s existing `capture()` grabs a single oriented frame from the live `<video>` buffer (for UVC USB cameras like Dino-Lite Edge 3.0, the negotiated WebRTC video stream *is* the optical feed—there is no separate higher-quality still-shutter mode in browser WebRTC).
   - **Keep and enhance `USBCamera`'s `capture()`** so apps without an analyzer work unchanged, AND when an analyzer is attached:
     - **Atomic Pairing:** Clicking **Capture** (or triggering auto-capture when `status.stable == true`) saves the **exact RGBA frame** that produced the Result Packet paired with its **full-resolution Result Packet** (`vectorsMode = "full"`, un-downsampled) as one `CaptureBundle` (`snapshot + result`), guaranteeing the archived image and numbers match 100%.
     - **Optional Pose-Registered Multi-Frame Burst Averaging (`burst_frames = 1` default, or `5–10`):** Instead of naive raw-frame averaging (which blurs under tremor), each frame in the burst is aligned via its sub-pixel pose $(c_x, c_y, \theta, \text{px/mm})$ into the **canonical physical strip grid** (`mm` coordinates) before averaging—with outlier rejection for any sudden blur/glare frame! This works on *both* mounted Dino-Lite microscopes and free-hand phones, reducing CMOS shot/read noise by $\sqrt{N}$ (>3× SNR boost for faint LoD lines) and mitigating pixel-grid aliasing with zero USB stream restarts.
     - **Anti-Aliased Coarse-to-Fine Streaming:** When running Dino-Lite Edge 3.0 at full `2560×1920`, coarse detection runs on an **area-averaged (anti-aliased)** downsampled pyramid (~4 ms), while final sub-pixel registration, 1D profile extraction, and paired captures run at full 5 MP resolution without triggering the 400 ms Cypress FX3 bus cooldown.
4. **R Server API (`R/usb_camera.R`):**
   - `cam$attach_analyzer(name, config = list(), fps = 10, auto_overlay = TRUE, shiny_throttle_ms = 200, vectors_mode = "downsampled")`
   - `cam$update_analyzer_config(config)`
   - `cam$detach_analyzer()`
   - `cam$reset_analyzer()`
   - `cam$analysis_result()` — reactive returning the latest structured Result Packet (`meta`, `status`, `data`, optional `overlays`, `vectors`).
   - `cam$capture(format = "png", quality = 0.95, include_analysis = TRUE, burst_frames = 1)` — captures paired image + full-resolution analysis result (with optional frame averaging).

---

## 4. Reference LFA Algorithm Audit & Real-Time C++ Acceleration

Audited files in `ReferenceScripts/`:
- `FlowAnalysisScripts.py` (primary Python LFA pipeline, 1 Control + 2 Test lines `T_A`, `T_B`)
- `Flow direct - LAM.ipynb` (latest parameter set & saved quantitative outputs for 14 strips)
- `jbase.py` (`baselineALS`, `rollGaussian`, `getMaxima`, `suppressNoise`, `rollingMedian`, `adjustIntensity`)
- `ROIs.py` (`LineProfile` perpendicular band profiler)
- `LFAReaderApp.R` (Shiny prototype calling R `.Rprofile` signal functions + Python registration)
- `.Rprofile` (vetted R implementations: `calculate.baseline`, `calculate.peak.AUCs`, `suppressNoise`, `suppressNoise2`, `roll.gaussian`, `roll.median`, `getWeightedBG`)
- `Points.py` (future reference for 4×3 sample tube array registration & 6-sector annular well masking)

### 4.1 Exact Pipeline & Optimization Plan

| Stage | Reference Implementation | Issues / Bottlenecks Found | C++17 Zero-Dep Real-Time Design | Target Latency |
| :--- | :--- | :--- | :--- | :--- |
| **1. Channel & Preproc** | `cv.imread`, slice (`R`,`G`,`B`,`G/R`,`R/G`), crop, 90° rotate | Multiple full-frame float copies; typo `im_r==0` in `FlowAnalysisScripts.py:175` (`G/R` branch) | Single fused pass over oriented ROI (or rectified free-hand strip patch) → contiguous `float32` channel buffer | `< 0.4 ms` |
| **2. Stripe Matched Filter** | `cv.filter2D` with dense `(ny*W, 3*W)` kernel (`+1/(2WH)` wings, `-1/(WH)` center) + `cv.GaussianBlur(W, 2H+1)` | $O(N \cdot W^2)$ dense 2D convolution (~100–300 ms for `stripeWidth=60..125`) | **Summed-Area Table (Integral Image)**: computes the exact 3-region box-wavelet in **$O(1)$/pixel (6 lookups)** regardless of `stripeWidth`, plus separable 2-pass 1D Gaussian (or 3-pass box blur) | `< 1.0 ms` |
| **3. Control Peak & Centroid** | `peak_local_max` → rank by `value / DistRank^p` → half-max threshold → `skimage.measure.label` centroid | Labels entire image for 1 region; no strip-absent guard; `FlowAnalysisScripts.py:82` uses `DistRank^1` while `Flow direct - LAM.ipynb` output used `DistRank^2` (`jbase.py:123`) | Fast local-maxima scan with configurable `dist_rank_power` (default `2.0`), **single-seed 8-connected BFS flood-fill** at `>= 0.5 * peak` for exact centroid, plus **presence/SNR gate** | `< 0.5 ms` |
| **4. 1D Line Profile** | `ROIs.LineProfile` using `scipy.interpolate.interp2d(..., kind='cubic')` in nested Python loops | Very slow; `interp2d` removed in SciPy ≥ 1.14; indentation bug at `ROIs.py:77` (`i += 1` inside `else:`) breaks angled lines | Fast column-wise `mean` or `std::nth_element` `quantile` on rectified strip patch (supports arbitrary strip angle cleanly via bilinear patch sampling) | `< 0.2 ms` |
| **5. Global ALS Baseline** | `scipy.sparse.linalg.spsolve` (`jbase.py`) / `baseline::baseline.als` (`.Rprofile`), 30 iters | General sparse LU overhead; R `baseline.als` uses `10^lambda` whereas Python uses linear `LAMBDA = stripeWidth * bg_LAMBDA` | **Exact $O(L)$ SPD Pentadiagonal Cholesky ($LDL^T$) solver** for $(W + \lambda D^T D)z = Wx$ (bandwidth = 2) with early convergence stop. Accepts explicit linear `als_lambda` (or `als_lambda_per_px` scaling with zoom) + helper for R log10 preset | `< 0.15 ms` |
| **6. Contrast Stretch & Noise Suppression** | `adjustIntensity(z, oldMin=bg, oldMax=255, 0, 255)` + `suppressNoise` + `rollingMedian` | `np.vectorize` Python loop; `LFAReaderApp.R` stretched `x.smooth` while `FlowAnalysisScripts.py` stretched raw `z` | Tight contiguous C++ loop + small-window sliding median (supports both `suppressNoise` and `suppressNoise2` from `.Rprofile`, plus configurable `stretch_smoothed`) | `< 0.1 ms` |
| **7. Generalized N-Line Local ALS & Peak Quant** | Hardcoded `C`, `T_B`, `T_A` assuming `ssA < ssB < 0`; local ALS (`2*LAMBDA`) + `rollGaussian(w=stripeWidth/4)` | Hardcoded line count and negative-offset sign assumptions (`FlowAnalysisScripts.py:287-292`) | **Generalized N-line vector** (`[{id, offset_mm_or_px}]`), symmetric Voronoi midpoints for arbitrary positive or negative offsets, local shoulder ALS, peak height (`hi - lo`), `T_i / C` ratios, and optional `.Rprofile` `calculate.peak.AUCs` trapezoidal integration | `< 0.25 ms` |

**Total Target Frame Time (WASM in single Web Worker):** **~3–10 ms/frame** (easily sustaining **15–30 FPS** live tracking).

---

## 5. Free-Hand Registration: Angular Misalignment & Self-Adjusting Zoom Scale

To support free-hand camera usage (holding a phone or positioning a strip loosely under a Dino-Lite without a rigid mechanical jig), `LfaAnalyzer` supports three registration modes via `registration_mode`:

1. **`"fixed_roi"`** — Fixed crop + 0°/90°/180°/270° rotation + pixel-space parameters (1:1 parity mode with `ReferenceScripts/`).
2. **`"auto_strip"`** — Free-hand bare strip or viewing-window pose + scale estimation (handles arbitrary tilt angle and camera distance/zoom).
3. **`"guide_assisted"`** — User places strip roughly inside an on-screen visual guide box; analyzer automatically refines strip angle ($\pm 25^\circ$) and local zoom scale (`px_per_mm`).

### 5.1 Physical-Unit Parameterization (`mm` → Dynamic `px`)
Rather than hardcoding pixel distances that break whenever the camera moves closer or farther, `LfaConfig` defines physical strip geometry in **millimeters** (or dimensionless ratios relative to strip width):
- `strip_width_mm` (e.g., `4.0` or `5.0 mm` — the scale reference feature!)
- `stripe_width_mm` (e.g., `0.8 mm`)
- `profile_width_ratio` (e.g., `0.6` of `strip_width_mm` — stays safely inside membrane edges)
- `lines`: `[{id: "T_B", offset_mm: -5.5}, {id: "T_A", offset_mm: -6.5}]` relative to Control anchor `0.0 mm`
- `als_lambda_scale`: scales automatically with the live `stripe_width_px = stripe_width_mm * px_per_mm`

*(When `registration_mode == "fixed_roi"` and `px_per_mm` is fixed, pixel parameters map 1:1 to `ReferenceScripts/`.)*

### 5.2 Fast Zero-Dependency Pose & Scale Pipeline (~2–4 ms)
1. **Coarse Strip Detection (Anti-Aliased Area-Averaged Downsample ~320×240):**
   - Downsample via **area/box averaging** (never nearest-neighbor decimation) to prevent aliasing and boost SNR.
   - Segment the bright nitrocellulose membrane strip (or high-contrast viewing window) using adaptive Otsu/local thresholding + connected components, filtering candidates by expected aspect ratio (`length / width`) and area bounds.
   - Compute 2nd central image moments $(\mu_{20}, \mu_{11}, \mu_{02})$ of the winning strip component to obtain:
     - Centroid $(c_x, c_y)$
     - Coarse principal-axis angle $\theta_0 = \frac{1}{2}\operatorname{atan2}(2\mu_{11}, \mu_{20} - \mu_{02})$
     - Oriented bounding-box dimensions $(L_{\text{px}}, W_{\text{px}})$ → live **`px_per_mm = W_px / strip_width_mm`** (sanity-gated to reject out-of-range zoom).
   - Resolve $180^\circ$ strip direction ambiguity using the expected Control-line side (e.g., `control_side: "right" | "left" | "strongest_end"`) or asymmetric cassette/pad intensity cue.
2. **Full-Resolution Rectified Strip Patch Extraction (No Full-Frame Rotation):**
   - Instead of rotating the entire 1280×960 / 2560×1920 image, bilinearly sample only the oriented rectangular strip patch $(L_{\text{px}} \times W_{\text{px}})$ directly from the **full-resolution frame** along $\theta_0$ into a compact canonical buffer.
3. **Full-Resolution Sub-Pixel Control-Line Lock & Tilt Refinement:**
   - Run the $O(1)$/px Integral-Image stripe matched filter at full native resolution to locate Control line $(x_0, y_0)$ with **sub-pixel precision** (intensity-weighted centroid + 3-point parabolic peak interpolation $\delta = \frac{1}{2}\frac{y_{-1}-y_{+1}}{y_{-1}-2y_0+y_{+1}}$, targeting ~0.05–0.1 px accuracy).
   - **Multi-Band Sub-Degree Tilt Refinement:** Split the vertical strip band around $x_0$ into 5 horizontal sub-bands, compute sub-pixel peak X-positions in each sub-band, and fit a robust line $x(y) = x_0 + m(y - y_0)$ → $\Delta\theta = \operatorname{atan}(m)$.
   - If $|\Delta\theta| > 0.3^\circ$, re-sample the compact strip patch once at $\theta_{\text{refined}} = \theta_0 + \Delta\theta$ (costs `< 0.3 ms` and yields `< 0.2°` angular accuracy and enables sub-pixel registered multi-frame burst stacking!).
4. **Canonical 1D Profile & Quantification:**
   - Run the exact 1D profile extraction, Pentadiagonal ALS baseline, noise suppression, and localized shoulder-ALS N-line quantification on the rectified patch.
5. **Inverse Overlay Transform:**
   - Transform all canonical overlay primitives (strip bounding polygon, scan corridor, Control & Test line segments, peak markers) back into oriented sensor pixel coordinates via $(x_{\text{img}}, y_{\text{img}}) = R(\theta_{\text{refined}})(x_{\text{patch}}, y_{\text{patch}}) + (c_x, c_y)$.
6. **Temporal Stability State Machine (`Searching` → `Detected` → `Locked`):**
   - Smooth pose jitter with a lightweight exponential moving average (EMA) and mark `stable = true` when pose drift (`Δx, Δy, Δθ, Δscale`) and Control SNR remain within bounds for $K$ consecutive frames—enabling hands-free auto-capture!

### 5.3 Four-Tier LFA Stress-Test Corpus & Simulated Video Trajectories
To build genuine robustness across diverse LFA formats, cameras, lighting, color spaces, resolutions, and bit depths from day one—rather than tuning to a single synthetic look—we establish a **4-Tier Stress-Test Corpus** (`tests/corpus/` + gitignored `test_data/`):

1. **Tier 1 — Public Real-World LFA/RDT Dataset Subset (`test_data/public/`, reproducible fetch script + `manifest.json`):**
   - Curated cross-section (~30–60 images) from open repositories with license/attribution metadata:
     - **LFT-Grounding** (`iamstuti/lft_grounding_foundation_models` — smartphone photos with bounding boxes/segmentations across varied angles & lighting).
     - **LFA Time-Series COVID-19 Standard Samples** (`DOI: 10.5281/zenodo.10582232` — concentration ladders & faint LoD lines).
     - **LFAnalytics** (`ceeskildsen/LFA-image-analysis-calibration`) & **`jackievaleri/lateral_flow_quantification_app`** (quantitative calibration strips).
     - **Roboflow Universe** (`rapid-test-kit/test-kit-membrane`, `demo-bnekw/antigen-test`), **Figshare**, and **Kaggle** smartphone RDT sets (varied phone cameras, resolutions, shadows, glare, JPEG compression).
2. **Tier 2 — Real-Image Stress Perturbations & Non-Compounding Simulated Video Trajectories:**
   - Generate realistic simulated **video streams** from single high-res real LFA master images by applying parameterized trajectories `(tx(t), ty(t), theta(t), scale(t), lighting_ramp(t), glare(t), blur(t))` where **every frame $t$ is warped directly from the original master image** (preventing accumulated interpolation degradation!):
     - *Slide-In & Lock:* empty background → strip enters → hand jitter settles → `searching` → `tracking` → `locked`.
     - *Zoom & Tilt Sweep:* too-far (`0.4×` → `degraded: TOO_FAR`) → valid range (`0.8×–1.5×`, `±30°`) → clipped (`2.2×` → `degraded: CLIPPED_EDGE`).
     - *Lighting & Glare Sweep:* moving directional shadow ramp & specular highlight across membrane (`degraded: GLARE_SATURATED`).
     - *Motion Blur / Focus Burst:* brief defocus mid-lock (`locked` → `degraded: LOW_FOCUS` without corrupting readings).
     - *Color & Bit-Depth Stress:* white-balance shifts, RGB/RGBA/Gray8/16-bit downscaling, and varied resolutions.
3. **Tier 3 — Ground-Truth Synthetic LFA Strip Generator (`tests/cpp/synthetic_lfa.hpp`):**
   - Exact mathematical ground truth (known sub-pixel line locations, exact peak amplitudes, exact angle $\theta$, exact `px_per_mm`, controlled uneven illumination gradients, noise, and negative/blank controls) for automated unit-test assertions (`< 0.5°` angle error, `< 1e-6` ALS baseline accuracy).
4. **Tier 4 — Lab Golden Parity Set (Dino-Lite Edge 3.0):**
   - Lab-captured Dino-Lite strips paired with exact `ReferenceScripts/FlowAnalysisScripts.py` outputs for numerical parity verification.

---

## 6. Repository Layout & WASM-First Build Strategy

```text
C-Library-FastImageAnalysis/
├── ProjectPlan.md                    # This living plan, ADRs, ruled-out approaches & changelog
├── CHANGELOG.md                      # Chronological engineering journal & troubleshooting log
├── CMakeLists.txt                    # C++17 build (native tests + Emscripten WASM targets)
├── Makefile                          # Zero-setup local clang++ build & test runner
├── .gitignore
├── tools/                            # Home-grown, zero-dep reusable C++17 base primitives ("simple OpenCV + signal lib")
│   ├── include/fia/tools/
│   │   ├── types.hpp                 #   ImageView, Image<T>, PixelFormat, Rect, Point2f, Pose2D
│   │   ├── result.hpp                #   Universal ResultPacket (meta, status, data, overlays, vectors) + JSON serializer
│   │   ├── computer.hpp              #   IComputer base interface (configure, compute, reset) + Registry
│   │   ├── color.hpp                 #   Channel extract (R/G/B/Luma/G-over-R/R-over-G), crop, area downsample, oriented bilinear patch
│   │   ├── geometry.hpp              #   2D rigid transforms, moments orientation/width, multi-band tilt fit, vector downsample
│   │   ├── filter.hpp                #   IntegralImage (SAT), O(1) box/stripe filter, separable Gaussian, local maxima, Otsu, BFS centroid
│   │   └── signal.hpp                #   LineProfile, O(N) pentadiagonal ALS, adjustIntensity, suppressNoise/2, median, rollGaussian, peaks/AUC
│   └── src/                          #   C++17 implementations mirroring tools/include/fia/tools/
├── computers/                        # Specialized domain algorithms composing `tools/` (each implements IComputer)
│   └── lfa/                          #   LfaComputer (free-hand pose + scale + N-line quantification) [+ future tube_array/, focus/, etc.]
├── wasm/                             # Emscripten bindings, JS Stream SDK & compiled per-computer .wasm bundles
│   ├── src/                          #   Thin C ABI / Emscripten entrypoints wrapping computers/
│   ├── js/                           #   Framework-agnostic JS SDK (Worker, FIAStream, OverlayRenderer, WebRTC source, USBCamera adapter)
│   └── dist/                         #   Compiled per-computer WASM bundles (e.g., lfa_computer.wasm + .js)
├── examples/
│   ├── web_demo/                     # Standalone zero-backend HTML/JS app (phone / webcam / Dino-Lite / file drop)
│   └── shiny_lfa_demo/               # Live R Shiny LFA reader using USBCamera + FastImageAnalysis WASM
├── tests/
│   ├── tools/                        # Fast local C++17 unit tests & micro-benchmarks for `tools/`
│   ├── computers/                    # End-to-end, synthetic & trajectory tests for `computers/`
│   ├── wasm/                         # Node.js WASM smoke, accuracy & latency tests
│   └── corpus/                       # 4-Tier Stress-Test Corpus manifest, fetcher & non-compounding affine video trajectories
└── ReferenceScripts/                 # Original R/Python reference scripts (read-only archive)
```

### Toolchain Requirements
- **Fast Local Unit Tests (Mac):** `clang++` (already installed) + `cmake` (install via Homebrew when starting Phase 1).
- **Primary Production Build (WASM):** Emscripten SDK (`em++` / `emcmake`, install via Homebrew `emscripten` or `emsdk` when starting Phase 3) + `node` (already installed) for automated WASM tests.

---

## 7. Phased Roadmap & Milestones

### Phase 0: Architecture & Living Documentation *(Complete)*
- [x] Audit `ReferenceScripts/` (`FlowAnalysisScripts.py`, `jbase.py`, `ROIs.py`, `LFAReaderApp.R`, `Flow direct - LAM.ipynb`, `.Rprofile`, `Points.py`).
- [x] Audit `R-Package-USBCamera` (`usb_camera.js`, `usb_camera.R`, `overlay.R`).
- [x] Finalize architectural decisions (zero-dep C++17 core, WASM-first, stream-to-packet plugin contract, free-hand angle & scale self-adjustment).
- [x] Create living `ProjectPlan.md`.

### Phase 1A: Reusable Base Primitives (`tools/`) — *Complete*
- [x] Scaffold `tools/`, `computers/`, `wasm/`, `tests/`, `.gitignore`, `Makefile`, and `CMakeLists.txt`.
- [x] Implement core base headers: `types.hpp`, `result.hpp` (`schema_version: "1.0"` + JSON serializer), `computer.hpp` (`IComputer`).
- [x] Implement `tools/` modules: `color` (channel extract, crop, area downsample, oriented bilinear patch, focus/glare), `geometry` (2D rigid transforms, overlay transform, robust multi-band tilt fit, vector resample), `filter` (IntegralImage, $O(1)$ box/stripe matched filter, separable & 3-pass fast Gaussian, 2D local maxima, Otsu, BFS & full connected-region moments), `signal` (`LineProfile`, $O(N)$ Pentadiagonal Cholesky `baselineALS`, `adjustIntensity`, `suppressNoise`/`suppressNoise2`, `rollingMedian`/`Mean`/`Min`/`Max`/`SD`/`Rank`, `rollGaussian`, `computeRanks`, `normalizeMinMax`, `medMAD`/`estimateBackgroundMAD`, `quantileMean`/`Median`, `weightedQuantile`, `getWeightedBG`, `weightedMeanSubtraction`, `derivative1D`, `aucDiff`/`rollingAUCDiff`, `findPeaks1D`/`calculatePeakAUCs`, `findFirst*Crossing`, parabolic sub-pixel peak refinement, `trapezoidAUC`).
- [x] Verify every primitive with C++17 unit tests (`make test`, `-Wall -Wextra -Wpedantic -Werror`), exact dense-matrix ALS parity, exact naive 2D conv stripe-filter parity, and micro-benchmarks (`7.17 ms` end-to-end on `1305×348` ROI).

### Phase 1B: 4-Tier LFA Stress-Test Corpus & Simulated Video Trajectories — *Complete*
- [x] Set up `tests/corpus/manifest.json` + reproducible zero-dep Python download/inspection script (`tests/corpus/fetch_corpus.py`) for public LFA/RDT datasets (gitignored `test_data/`).
- [x] Build zero-dependency C++17 ground-truth synthetic LFA master generator + non-compounding **Affine + Lighting + CMOS-Noise Video Trajectory Simulator** (`tests/corpus/synthetic_lfa.hpp/.cpp`) with 6 smooth $C^2$ physical trajectories (Slide-In & Lock, Quiet Stationary Noise, Free-Hand Jitter Hold, Zoom & Tilt Arc, Lighting & Glare Arc, Focus-Shake Burst).
- [x] Quantitatively verify smooth trajectories and prove coarse-to-fine sub-pixel pose-registered 16-frame averaging outperforms both single frames (4.8–5.3× lower RMSE) and brute unregistered averaging (3.0× lower RMSE, no peak blur) (`tests/corpus/test_simulator.cpp`, `make test`).

### Phase 2: `LfaComputer` (Parity + Free-Hand Angle, Scale & Harsh-Lighting Robustness) — *Complete*
- [x] Implement `computers/lfa/include/fia/computers/lfa_computer.hpp` and `computers/lfa/src/lfa_computer.cpp` composing `fia::tools`:
  - Illumination-flattened strip segmentation (`small - largeBoxFilter`) immune to dim exposure (`0.50×`) and steep directional shadow ramps (`±60X / ±35Y`).
  - Full-resolution sub-pixel **derivative-peak edge localization** (`findSubpixelEdgesByGradient`) + multi-band Control-line tilt refinement (`fitRobustLineXofY`).
  - Supports `"auto_strip"`, `"guide_assisted"`, and `"fixed_roi"` (`ReferenceScripts/` parity) modes + hot-reloadable JSON `configure()`.
  - Generalized $N$-line Voronoi quantification using global + local shoulder `baselineALS`, baseline-relative contrast stretching, `suppressNoise` (with optional `estimateBackgroundMAD` auto noise floor), `rollGaussian1D`, and optional `trapezoidAUC`.
  - 5-state quality/temporal state machine (`Searching → Degraded → Tracking → Locked`) with `TOO_FAR`, `TOO_CLOSE`, `CLIPPED_EDGE`, `TILT_EXCESSIVE`, `GLARE_SATURATED`, and exposure-invariant `LOW_FOCUS` gates.
  - Built-in pose-registered canonical burst accumulator (`computeRegisteredBurstAverage()`).
- [x] Stress-test across extreme lighting/exposure/shadow/tilt/zoom cases and all 6 simulated continuous video trajectories (`tests/computers/test_lfa_computer.cpp`, `make test`: 100% pass, `~2.85 ms/frame` native, `0.00°–0.04°` angle error under steep shadows, `0.0%` scale error, `4.66×` lower background MAD on 16-frame registered burst).
- [ ] Run numerical parity tests (`tests/parity/`) against `ReferenceScripts/FlowAnalysisScripts.py` once real Dino-Lite LFA images are placed in `test_data/lab_dinolite/`.

### Phase 3: WebAssembly Build & Standalone Web/Phone SDK — *Complete*
- [x] Install Emscripten 7.0.1 (`em++`), implement stable C99 ABI (`tools/include/fia/fia_c_api.h`) + WASM entrypoint (`wasm/src/lfa_wasm_api.cpp`), and compile `wasm/dist/lfa_computer.wasm` (**180.4 KB**) + `lfa_computer.js` (**10 KB**) via `make wasm`.
- [x] Implement framework-agnostic JS Stream SDK (`wasm/js/fia-worker.js`, `fia-overlay.js`, `fia-stream.js`, `fia-camera-source.js`) with zero-copy linear-memory RGBA buffer reuse, binary `Float32Array` vector side-channels, 1:1 sensor-pixel SVG/Canvas overlay rendering, and atomic paired burst capture.
- [x] Verify automated Node.js WASM suite (`tests/wasm/test_lfa_wasm.mjs`, `make test_wasm`): **`4.96 ms/frame`** on tilted/shadowed `960×640` RGBA frames (`0.02°` angle error, `0.0%` scale error, 6-frame registered burst `bg_MAD = 0.059`).
- [x] Build standalone zero-backend live web/phone demo (`examples/web_demo/index.html`) supporting live USB/phone cameras, image drop, and 1-click built-in live simulated LFA testing.

### Phase 4: `R-Package-USBCamera` Pluggable Live-Analysis Integration & Paired Capture — *Complete*
- [x] Augment `R-Package-USBCamera` (`inst/www/usb_camera.js`, `R/usb_camera.R`, `R/overlay.R`, `NAMESPACE`) with:
  - Analyzer-agnostic `window.USBCameraAnalyzers` registry + single-in-flight drop-if-busy backpressure frame loop.
  - Dual ROI-to-SVG helpers sharing one schema: instant client-side JS renderer (0 ms RTT) + exported R-side `cameraOverlayROIs(rois, width, height)`.
  - Enhanced `capture()` producing atomic paired `CaptureBundle` (`snapshot` + `snap$analysis` full-res `ResultPacket`) with optional 16-frame pose-registered burst averaging (`use_burst_average`).
  - `cam$analysis_result()` reactive API + `cam$attach_analyzer()`, `cam$update_analyzer_config()`, `cam$detach_analyzer()`, `cam$reset_analyzer()`, `cam$set_analysis_running()`, with configurable `vectors_mode` (`"none" | "downsampled" | "full"`).
- [x] Implement `wasm/js/usbcamera-adapter.js` registering `"fia_lfa"` (plus generic `FIARegisterUSBCameraAnalyzer()` helper for future computers) with auto-resolved Shiny resource paths.
- [x] Build `examples/shiny_lfa_demo/app.R` live Dino-Lite LFA Shiny app (live viewfinder with 0 ms client-side overlays, 5-state status banner, KPI cards, live 1D baseline-corrected profile plot, hot-reload parameter sliders, paired burst capture log, and CSV export) and verify all JS/R syntax + `cameraOverlayROIs()` + full C++/WASM regression suite.

### Phase 5: Reusable Toolbox Expansion (Future Analyzers)
- [ ] `PipelineAnalyzer` for running multiple analyzers in one pass (e.g., Barcode + Tube features).
- [ ] `TubeArrayAnalyzer` (porting & generalizing `ReferenceScripts/Points.py` 4×3 grid registration + 6-sector annular quantification).
- [ ] Optional `BarcodeAnalyzer` plugin (e.g., `zxing-cpp` compiled as an opt-in WASM module behind `IAnalyzer`).
- [ ] `LabelCaptureAnalyzer` (focus, framing, glare, and stability gate for inventory bottle cataloging + AI/cloud documentation retrieval).
- [ ] Optional native bindings (`rfia` R package / Python `ctypes` / embedded C firmware) when needed.

---

## 8. Architecture Decision Records (ADRs)

| ID | Date | Decision | Rationale |
| :--- | :--- | :--- | :--- |
| **ADR-001** | 2026-12-04 | **Zero-dependency C++17 core for LFA (no OpenCV/Eigen in core)** | Produces a ~100–150 KB WASM binary (vs. 8–12 MB for `opencv.js`), eliminates third-party codec/license/SBOM complexity, and minimizes FDA/IEC 62304 SOUP burden for potential diagnostic productization. Heavy specialized libraries (e.g., ZXing for barcodes) will live only in opt-in plugin modules. |
| **ADR-002** | 2026-12-04 | **WASM-first production target; defer native PC/Mac distribution** | All target UIs are web-based (R Shiny, Firebase mobile PWAs, browser apps). Focusing on Emscripten WASM + JS SDK delivers value fastest while standard C++17 + `fia_c_api.h` keeps native desktop/embedded builds available later. Local `clang++` is used for fast unit tests. |
| **ADR-003** | 2026-12-04 | **Stream-to-Packet client-side execution in a Web Worker** | Keeps heavy pixel math off the browser UI thread and eliminates Browser → R/Python → Browser image round-trips. Single-in-flight drop-if-busy backpressure guarantees smooth live video even on slower devices. |
| **ADR-004** | 2026-12-04 | **Analyzer-agnostic plugin boundary in `R-Package-USBCamera`** | `USBCamera` handles hardware quirks (Dino-Lite Cypress FX3 cooldowns, permissions, hotplug, orientation) and provides a generic hook to attach any analyzer producing standard `ResultPacket` + `OverlayPrimitive` payloads. Prevents coupling camera code to LFA. |
| **ADR-005** | 2026-12-04 | **Exact $O(N)$ Pentadiagonal Cholesky ($LDL^T$) for ALS baseline** | $W + \lambda D^T D$ is strictly SPD pentadiagonal (bandwidth = 2). A custom 40-line banded solver matches `scipy.sparse.linalg.spsolve` to `< 1e-6`, runs in ~10 µs, and requires zero linear-algebra dependencies. |
| **ADR-006** | 2026-12-04 | **Exact $O(1)$/px Integral-Image Stripe Matched Filter** | The 3-band rectangular stripe kernel in `FlowAnalysisScripts.py` decomposes into 3 box sums via a Summed-Area Table, giving >100× speedup over dense `cv.filter2D` with identical math. |
| **ADR-007** | 2026-12-04 | **Physical-unit (`mm`) geometry + rectified patch sampling for free-hand LFA** | Free-hand cameras introduce tilt and zoom variation. Estimating strip angle and `px_per_mm` dynamically and bilinearly sampling only the oriented strip patch avoids full-frame rotation overhead while making all line offsets and filter widths self-adjusting. |
| **ADR-008** | 2026-12-04 | **Minimal Universal Packet Envelope (`meta`/`status`/`data` + optional `overlays`/`vectors`)** | Maximizes future reusability across non-LFA apps. `status` is a structured object/list (`state`, `ok`, `stable`, `confidence`, `codes[]`, `message`) so hosts automate badges, user coaching, and auto-capture while `data` remains 100% analyzer-defined. Separating optional `vectors` enables zero-copy `Float32Array` WASM transfer and configurable Shiny downsampling. |
| **ADR-009** | 2026-12-04 | **Dual ROI-to-SVG Helpers (JS 0 ms Live + R `cameraOverlayROIs`) & Paired Capture** | C++ emits pure geometric ROI primitives (no SVG strings). JS renders live overlays at 0 ms RTT without R round-trips; R provides `cameraOverlayROIs()` using the same schema for authoring/reporting. Enhancing `USBCamera::capture()` to emit an atomic paired `CaptureBundle` (exact frame + full-res Result Packet, plus optional multi-frame averaging) guarantees frame/result synchronization and higher LoD SNR without USB bus renegotiation. |
| **ADR-010** | 2026-12-04 | **4-Tier Stress-Test Corpus + Non-Compounding Affine Video Trajectories** | Testing against diverse public LFA datasets, non-compounding affine/lighting video trajectories (each frame warped directly from the master image), and synthetic ground-truth phantoms builds robustness from day one instead of overfitting to one camera or lighting setup. |

---

## 9. Approaches Ruled Out / Dead-Ends Ledger

> **Purpose:** Record approaches we evaluated and deliberately rejected (or tried and abandoned), along with *why*, so we never waste time revisiting them.

| Date | Approach | Why Ruled Out / Lessons Learned | Alternative Chosen |
| :--- | :--- | :--- | :--- |
| 2026-12-04 | **Streaming frames to R Shiny / Python server for live feedback** | Base64 encoding + WebSocket transfer + R/Python processing yields 500 ms–2+ s round-trip latency and saturates bandwidth (observed in `ReferenceScripts/LFAReaderApp.R`). | Client-side WASM in Web Worker; draw overlays locally at 0 ms RTT and send only ~2 KB JSON Result Packets to Shiny. |
| 2026-12-04 | **Using `opencv.js` / OpenCV in the core library** | ~8–12 MB WASM download/compile penalty on mobile & Shiny, heavy CMake cross-compilation friction, third-party codec SBOM / SOUP regulatory overhead for diagnostic use. | Zero-dependency C++17 core (~100–150 KB WASM); isolate third-party libs strictly to optional future analyzer plugins. |
| 2026-12-04 | **Porting `ROIs.LineProfile` cubic `interp2d` loop** | `scipy.interpolate.interp2d` is deprecated/removed in SciPy ≥ 1.14, orders of magnitude too slow for live video, and `ROIs.py:77` had an indentation bug breaking non-horizontal scans. | Oriented bilinear patch sampler + direct column-wise `mean`/`quantile` (`std::nth_element`). |
| 2026-12-04 | **Dense 2D `filter2D` for stripe matched filtering** | $O(N \cdot W_k \cdot H_k)$ complexity explodes when `stripeWidth` is 60–125 px. | Summed-Area Table (Integral Image) computing exact 3-box stripe wavelet in $O(1)$/px. |
| 2026-12-04 | **General sparse LU/Cholesky library (Eigen/SuiteSparse) for ALS** | Unnecessary external dependency and matrix-assembly overhead for a 1D banded system of fixed bandwidth 2. | Dedicated $O(L)$ SPD Pentadiagonal $LDL^T$ solver with preallocated scratch buffers. |
| 2026-12-04 | **Hardcoding LFA logic inside `R-Package-USBCamera`** | Breaks reusability for non-LFA apps (sample tubes, barcodes, inventory cataloging) and ties WASM/algorithm release cycles to the camera package. | Generic `USBCameraAnalyzers` plugin registry + thin adapter from `C-Library-FastImageAnalysis`. |

---

## 10. Living Change Log

> **Full Engineering Story Arc & Troubleshooting Journal:** See [`CHANGELOG.md`](CHANGELOG.md) for detailed narrative entries, experiments, benchmarks, and troubleshooting lessons learned.

| Date | Phase | Summary of Changes | Notes / Next Step |
| :--- | :--- | :--- | :--- |
| 2026-12-04 | Phase 0 | Created `ProjectPlan.md` (5-layer architecture, `IAnalyzer` / `ResultPacket` contracts, `ReferenceScripts/` audit, free-hand angle + zoom-scale registration design, synthetic simulator spec, `R-Package-USBCamera` pluggable stream integration plan, ADRs 001–007, Dead-Ends Ledger) and initialized [`CHANGELOG.md`](CHANGELOG.md) (Entry #001). | Refined below in Entry #002. |
| 2026-12-04 | Phase 0 | Refined universal Result Packet contract to minimal `meta`/`status` (rich object)/`data` + optional `overlays`/`vectors`; added dual JS+R ROI-to-SVG helper plan, unified paired `CaptureBundle` + optional multi-frame averaging, and Phase 1A 4-Tier Stress-Test Corpus + non-compounding affine video trajectory simulator (ADRs 008–010; [`CHANGELOG.md`](CHANGELOG.md) Entry #002). | Adopted `tools/` + `computers/` + `wasm/` taxonomy. |
| 2026-12-04 | Phase 1A | Built zero-dependency C++17 `tools/` foundation (`types`, `result`, `computer`, `color`, `geometry`, `filter`, `signal`), `Makefile`, `CMakeLists.txt`, and `tests/tools/test_tools.cpp`. Verified 100% pass under `-Werror` (`7.17 ms` end-to-end on `1305×348` LFA ROI; [`CHANGELOG.md`](CHANGELOG.md) Entry #003). | Extended `signal` in Entry #004. |
| 2026-12-04 | Phase 1A | Completed full 1D vector, background estimation, rolling, peak/valley/AUC, and crossing suite in `tools/signal` (ported from `.Rprofile` & `jbase.py`: `medMAD`, `estimateBackgroundMAD`, `getWeightedBG`, `weightedMeanSubtraction`, `weightedQuantile`, `quantileMean`/`Median`, `computeRanks`, `rollingMean`/`Min`/`Max`/`SD`/`Rank`, `derivative1D`, `aucDiff`/`rollingAUCDiff`, `findPeaks1D`/`calculatePeakAUCs`, `findFirst*Crossing`; [`CHANGELOG.md`](CHANGELOG.md) Entry #004). | Proceeded to Phase 1B. |
| 2026-12-04 | Phase 1B | Built 4-Tier Stress-Test Corpus (`tests/corpus/manifest.json`, `fetch_corpus.py`) and zero-dep C++17 synthetic LFA master + non-compounding continuous camera trajectory simulator (`synthetic_lfa.hpp/.cpp`, `test_simulator.cpp`). Proved coarse-to-fine sub-pixel pose-registered 16-frame averaging cuts free-hand RMSE from `1.019` (brute avg) / `1.642` (single) down to `0.340` (`0.11°` max angle error; [`CHANGELOG.md`](CHANGELOG.md) Entry #005). | Proceeded to Phase 2. |
| 2026-12-04 | Phase 2 | Implemented `computers/lfa/` (`LfaComputer`) with illumination-flattened pose detection, gradient-peak sub-pixel edges, generalized N-line Voronoi shoulder-ALS quantification, 5-state quality/temporal gates, and built-in pose-registered burst averaging (`tests/computers/test_lfa_computer.cpp`: 100% pass across 7 harsh lighting/tilt/zoom cases & all 6 trajectories at `2.85 ms/frame`; [`CHANGELOG.md`](CHANGELOG.md) Entry #006). | Proceeded to Phase 3. |
| 2026-12-04 | Phase 3 | Installed Emscripten 7.0.1, added C99 ABI (`fia_c_api.h`) + `wasm/src/lfa_wasm_api.cpp`, compiled `wasm/dist/lfa_computer.wasm` (**180.4 KB**), built framework-agnostic JS SDK (`wasm/js/`), verified **`4.96 ms/frame`** in Node.js (`tests/wasm/test_lfa_wasm.mjs`), and built `examples/web_demo/index.html` ([`CHANGELOG.md`](CHANGELOG.md) Entry #007). | Proceeded to Phase 4. |
| 2026-12-04 | Phase 4 | Augmented `R-Package-USBCamera` with analyzer-agnostic `USBCameraAnalyzers` plugin host, 0 ms local ROI-to-SVG overlay rendering, exported R `cameraOverlayROIs()`, `cam$analysis_result()` reactive API, and atomic paired burst capture; added `wasm/js/usbcamera-adapter.js` and `examples/shiny_lfa_demo/app.R` ([`CHANGELOG.md`](CHANGELOG.md) Entry #008). | Ready for live Dino-Lite hardware validation, real-image parity tests, and Phase 5 toolbox expansion (`TubeArrayComputer`, `BarcodeComputer`, `LabelCaptureComputer`). |
