# `rfia` — Interactive C++17 Image Analysis Workflows in R

`rfia` is a zero-copy R interface to `C-Library-FastImageAnalysis` (`fia::tools` + `fia::computers`). Heavy images, binary masks, integer label maps, gradient fields, integral images, homographies, and calibration models live on the **C++17 heap**, while you build branching DAG workflows with `fia_workflow() + fia_step()`, extract parallel region features into `data.table`s, save organized outputs to disk, and inspect results interactively in RStudio.

> **Tip:** All of this guide is also available directly inside R via `?rfia`, and every C++ tool has auto-generated help populated straight from the C++ headers (e.g., `?fia_extract_channel`, `?fia_snap_blob_from_seed`, `?fia_watershed_distance_labels`).

---

## 1. Quick-Start Example (`fia_workflow() + fia_step()`)

```r
library(rfia)
library(data.table)

# Browse workflow-ready C++ tools with 5-currency input/output types (use type = "all" for everything)
fia_list_tools()                              # default: type = "workflow"
fia_list_tools(accepts = "vec:num")           # discover tools accepting 1D signal vectors
fia_tool_info(fia_extract_line_profile)       # full wiring card: inputs, defaults & $output fields

# 1. Define composable region features with +
feats <- fia_features() +
  fia_feat_shape(c("area", "perimeter", "centroid_x", "centroid_y", "circularity", "solidity")) +
  fia_feat_intensity(c("mean", "sd", "median", "mad", "q10", "q90")) +
  fia_feat_moments() +
  fia_feat_custom("iqr", function(px) diff(quantile(px, c(0.25, 0.75))))

# 2. Build a branching DAG workflow using fia_workflow() + fia_step()
#    Any step can refer to `input`, any earlier step by name, any sub-output
#    via `$`, or pure R calculations between C++ steps!
wf <- fia_workflow("object_pipeline") +
  fia_step("g",       input$g) +
  fia_step("blur",    fia_gaussian_blur_2d(g, sigma_x = 1.2)) +
  fia_step("thresh",  fia_compute_otsu_threshold(blur) * 0.90) +
  fia_step("raw_msk", fia_threshold_mask(blur, thresh)) +
  fia_step("nobord",  fia_clear_border_mask(raw_msk)) +
  fia_step("opened",  fia_morph_open_mask(nobord, radius = 2L, shape = "disk")) +
  fia_step("closed",  fia_morph_close_mask(opened, radius = 3L, shape = "disk")) +
  fia_step("mask",    fia_fill_holes_mask(closed)) +
  fia_step("labels",  fia_watershed_distance_labels(mask, min_peak_distance = 12L, min_peak_height = 5.0)) +
  fia_step("tbl",     fia_measure_regions(input, labels, features = feats)) +
  fia_step("keep_id", tbl[area >= 150 & circularity >= 0.65]$label_id) +
  fia_step("good",    fia_filter_labels(labels, keep_id, relabel = TRUE)) +
  fia_step("rois",    fia_labels_to_rois(good)) +
  fia_step("prof",    fia_extract_line_profile(g, p1 = c(20, 85), p2 = c(280, 85), band_width = 12)) +
  fia_step("als",     fia_baseline_als(prof$signal, lambda = 1e4, p = 0.002)) +
  fia_step("pks",     fia_find_peaks_window_auc(als$corrected, win_width = 21L))

# 3. Run in memory on the bundled sample image & inspect in RStudio Viewer!
sample_png <- fia_example_image("cells")   # or fia_example_image("lfa")
img <- fia_read_image(sample_png)
res <- fia_run(wf, img)
res$tbl               # data.table with shape + r_/g_/b_ intensity features!
fia_inspect(res)      # Step indexer + Min/Max sliders + Tables/JSON/ROIs/Vectors

# Static Plots-pane view with + overlays
fia_view(res$g, zlim = "auto") +
  fia_layer_labels(res$good, alpha = 0.35, show_ids = TRUE) +
  fia_layer_rois(res$rois, color = "#facc15", lwd = 2)

# 4. Tweak ONE step & re-run ONLY downstream steps (upstream steps reused from cache!)
wf2  <- wf + fia_replace("als", fia_baseline_als(prof$signal, lambda = 5e4, p = 0.005))
res2 <- fia_run(wf2, prev_run = res)

# 5. Save to an organized output directory in your project & free C++ RAM immediately
out_dir <- file.path(getwd(), "rfia_demo_out")
res_disk <- fia_run(
  wf, sample_png,
  storage   = "disk",
  out_dir   = out_dir,
  sample_id = "sample_01",
  format    = "auto",   # PNG for RGB/Mask, lossless 32-bit TIFF for F32/Labels
  preview   = TRUE      # Also writes Finder-friendly _preview.png next to .tif
)

# 6. The data.table way of batch analysis...
exp_dt <- data.table(
  sample_id = c("S1", "S2"),
  condition = c("ctrl", "drug"),
  z_depth   = c(1L, 2L),
  img_path  = c(fia_example_image("cells"), fia_example_image("cells"))
)

# (a) Unquoted keep = .(...) inside data.table (unnamed `als` auto-unpacks into als.baseline, als.corrected, ...!)
#     Columns: sample_id, condition, z_depth, g (list<fia_image>), prof.signal (list<num>),
#              als.baseline (list<num>), als.corrected (list<num>), als.smoothed, als.weights, als.iterations (int)
dt_unpacked <- exp_dt[, fia_run_dt(wf, img_path, keep = .(g, prof$signal, als)),
                      by = .(sample_id, condition, z_depth)]

# (b) Explicitly named items stay packaged as 1 column (`alsObject = als`) — works with unquoted or quoted!
#     Columns: sample_id, condition, z_depth, g (list<fia_image>), myprof (list<num>), alsObject (list<fia_result>)
dt_packaged <- exp_dt[, fia_run_dt(wf, img_path, keep = .(g = g, myprof = prof$signal, alsObject = als)),
                      by = .(sample_id, condition, z_depth)]

# (c) In-place multi-column := assignment with unquoted step names (unkept C++ RAM freed immediately!)
#     Adds cols: thresh (numeric), tbl (list<data.table>), filteredImg (list<fia_image>), rois (list<fia_roi_set>)
dt_cols <- copy(exp_dt)
dt_cols[, c("thresh", "tbl", "filteredImg", "rois") :=
          fia_run_dt(wf, img_path, keep = .(thresh, tbl, blur, rois)),
        by = .(sample_id, condition, z_depth)]
fia_inspect(dt_cols, image_col = "filteredImg", overlay_col = "rois")

# (d) Unpack one table step directly across all groups (1 row per object)
#     Columns: sample_id, condition, z_depth, label_id, area, perimeter, ..., r_mean, g_mean, ...
feat_dt <- exp_dt[, fia_run(wf, img_path, keep = "tbl")$tbl,
                  by = .(sample_id, condition, z_depth)]

# (e) Or keep disk-backed full runs + every unpacked step column for the 3-level step viewer:
dt_runs <- exp_dt[, fia_run_dt(wf, img_path, storage = "disk", out_dir = out_dir,
                               sample_id = sample_id, preview = TRUE, include_run = TRUE),
                  by = .(sample_id, condition, z_depth)]
fia_inspect(dt_runs)

# 7. Convenience wrapper: fia_run_table() (adds run + extracted step columns to exp_dt)
exp_dt <- fia_run_table(
  wf, exp_dt,
  input_col = "img_path",
  out_col   = "run",
  extract   = c("tbl", "rois"),
  id_col    = "sample_id",
  storage   = "disk",
  out_dir   = out_dir,
  preview   = TRUE
)
fia_inspect(exp_dt)

# 8. Monitor & release C++ memory
fia_mem_stats()
fia_release(img, res, res2)
```

For a complete self-contained script you can run immediately in RStudio (with synthetic multi-object images), open [examples/rstudio_quickstart.R](examples/rstudio_quickstart.R).

---

## 2. Installation & Staying Up to Date

### Prerequisites
- **R >= 4.2** with a C++17 compiler:
  - **macOS:** Xcode Command Line Tools (`xcode-select --install`)
  - **Windows:** Rtools (`Rtools43` / `Rtools44`)
  - **Linux:** `g++` or `clang++`
- **Python 3** (used automatically during package install to scan C++ headers and generate wrappers + `?help` pages)
- R packages `Rcpp`, `data.table`, `jsonlite` (installed automatically by R)

### Installing the Latest Version from GitHub (For You or Any New User)

Pass **`build = FALSE`** so `remotes` keeps the sibling `tools/` and `computers/` C++17 directories intact during `configure`:

```r
# install.packages("remotes") # once if needed

remotes::install_github(
  "SalusDiscovery/C-Library-FastImageAnalysis",
  subdir = "bindings/r",
  build  = FALSE,
  force  = TRUE   # guarantees a fresh rebuild even if DESCRIPTION Version hasn't bumped
)
```

> **Private repository?** Configure a GitHub Personal Access Token (PAT) once via `gitcreds::gitcreds_set()` (or `Sys.setenv(GITHUB_PAT = "ghp_...")`) before calling `remotes::install_github()`.

### Updating After Local C++ Changes (Zero Bookkeeping)
- **`library(rfia)`** checks file timestamps on load (< 1 ms) and notifies you if C++ has newer changes.
- Refresh with **one click or one command**:
  1. **RStudio:** Open `bindings/r/rfia.Rproj` and click **Build → Install**, **OR**
  2. **Any R console:** Run `rfia::fia_update_tools()` (automatically scans `tools/include/fia/tools/*.hpp`, regenerates wrappers and `?help` pages straight from C++ comments, compiles `rfia.so`, and restarts RStudio).

---

## 3. Core Conventions & 5 Data Currencies

### Coordinate System (Zero 90° Rotation Confusion)
Every `rfia` and `fia::tools` function uses **one physical coordinate convention**:
- **Origin `(0, 0)`** = **upper-left** pixel; **`+x`** right (`0..width-1`); **`+y`** down (`0..height-1`).
- All points, rects, contours, and overlays use explicit **`x` and `y`**.
- `as_fia_image()` and `as_ebimage()` handle `EBImage` `[x, y, c]` vs. `png`/`matrix` `[row = y, col = x]` automatically.

### The 5 Data Currencies
1. **Images (`fia_image`):** Named list of 1+ single-channel C++ handles (`"m"` for mono, `c("r","g","b")` for color PNGs split directly on read, or custom stacks via `fia_combine(dapi = ..., gfp = ...)`). Metadata lives in `fia_meta(img)` so `names(img)` contains strictly channels. 1-channel `fia_image`s pass directly into C++ tools without `$m`.
2. **Masks & Label Images (`fia_mask`, `fia_labels`):** C++-resident binary `0`/`1` masks (`MaskU8`) and integer Label Images (`LabelImageI32`, `0 = background`, `1..N = ROI IDs`).
3. **Vector ROIs (`fia_roi`, `fia_roi_set`):** Points, lines, polylines, polygons, rects, circles, ellipses (interchangeable with masks/labels via `fia_rois_to_labels()` and `fia_labels_to_rois()`).
4. **Tables & 1D Vectors (`data.table` & `numeric`):** Every multi-row output (`fia_measure_regions()`, peaks, maxima, ridges, contours) is a `data.table`.
5. **Structured Metadata / Configs (`list` ↔ JSON):** Every config struct accepts either a named R `list(...)` or a JSON string/file (`fia_to_json()` / `fia_from_json()`).

---

## 4. Viewing & Inspecting in RStudio

- **Static Plots pane (`fia_view() + fia_layer_*()`):** Exact `asp = 1`, crisp nearest-neighbor pixels, `(0, 0)` upper-left `(x, y)` axes, `zlim = "auto" | "range" | "0_255" | c(lo, hi)`, `gamma`, `palette`.
- **Interactive Non-Blocking Viewer (`fia_inspect()`):** HTML5 Canvas app in RStudio's **Viewer pane** (never blocks your R console!) with live **Min / Max sliders**, **histogram**, **Auto 1–99% / Full / 0–255** presets, **Gamma & Colormap**, **zoom/pan**, live **`(x, y, raw_value / label_id)`** HUD, and **overlay toggles** across 3 levels:
  1. Single image or composed `fia_view()`
  2. Workflow run (`fia_run_result`) with Step Indexer (`0: input` → `N`), scalar parameter chips, and Datatype Tabs (`Images`, `Tables`, `JSON / Lists`, `ROIs / Overlays`, `Vectors`)
  3. N-dimensional `data.table` (`fia_run_table()`) with auto-built dimension dropdowns + row stepper + adjacent ROI column toggles

---

## 5. Saving Images & Disk-Backed Directory Organization

- **`.png`**: lossless 8-bit PNG (RGB/RGBA for multi-channel `fia_image`, 0/255 for `fia_mask`, Glasbey-colorized transparent-background RGBA for `fia_labels` preview).
- **`.tif` / `.tiff`**: zero-dependency uncompressed baseline TIFF (5–10× faster than PNG, opens natively in ImageJ/Fiji) storing **bit-exact 32-bit IEEE floats** (`fia_image`) and **32-bit signed int ROI IDs** (`fia_labels`).

| Operating Mode | Arguments | Behavior |
| :--- | :--- | :--- |
| **All in Memory** *(Default)* | `storage = "memory", keep = "all", save = "none"` | Fast interactive development; everything stays on C++ heap. |
| **RAM-Efficient Disk Mode** | `storage = "disk", out_dir = "results/exp1", preview = TRUE` | Saves image/mask/label steps to disk, frees C++ RAM immediately, stores `fia_file_ref` handles (`fia_load()` / `fia_inspect()`). |
| **Selective Save / Named Keep** | `save = c("mask", "labels"), keep = c("tbl", "rois"), out_dir = "results/exp1"` | Writes only named steps to disk, retains only named outputs in RAM, frees all other C++ handles immediately. |
| **Results-Only Batch Mode** | `keep = "results"` | Releases all heavy C++ images/masks/labels/fields immediately while keeping all `data.table`s, ROIs, vectors, and JSON lists. |

```text
results/exp_01/
├── workflow.json                 # Recorded workflow steps, expressions & scalar params
├── S1/                           # One folder per sample_id (or row_0001, row_0002, ...)
│   ├── 00_input.png              # Input image
│   ├── 01_g.tif                  # Exact lossless 32-bit float image (format = "auto")
│   ├── 01_g_preview.png          # Contrast-stretched PNG preview (when preview = TRUE)
│   ├── 04_mask.png               # Lossless 0/255 binary mask
│   ├── 05_labels.tif             # Exact lossless 32-bit int Label Image (Fiji-compatible)
│   └── 05_labels_preview.png     # Colorized transparent-background PNG preview
└── S2/
    └── ...
```

---

## 6. Memory Management & Monitoring Primer

Because an R External Pointer (`XPtr`) looks like ~56 bytes to R's garbage collector even when owning a multi-megabyte C++ buffer, `rfia` builds in **4 safeguards**:

1. **Live C++ Byte Counter + Adaptive Auto-GC Watermark:** Tracks exact buffer bytes atomically; crossing the soft limit (default **256 MB**, tune via `fia_mem_limit(512)`) automatically triggers `gc(FALSE)` with hysteresis so naive loops stay bounded without thrashing.
2. **Real-Time Telemetry:** `fia_mem_stats()` reports `live_handles`, `live_mb`, `watermark_mb`, `auto_gc_runs`, and `by_class`.
3. **Deterministic Immediate Freeing:** `fia_release(img, res)` frees C++ memory immediately (reusing a released handle throws a clean R error), and `fia_with_scope({ ... })` releases all unreturned temporary handles on block exit.
4. **Zero-Leak Workflow & Batch Modes:** `fia_run(..., keep = "results")`, `storage = "disk"`, `fia_run_batch()`, and `fia_run_table()` deterministically release dropped intermediate C++ handles on every iteration.

**Best practices:**
- Never persist live `XPtr` handles via `saveRDS()`; save via `fia_write_image()` or `storage = "disk"` (`fia_file_ref` serializes safely via `saveRDS()`).
- For parallelism *within one image*, use `fia_measure_regions(..., threads = 4)` (C++17 `std::thread`); *across many files*, pass file paths (not live `XPtr`s) to `fia_run_batch(..., workers = 4)`.
