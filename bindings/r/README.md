# `rfia` — Interactive C++17 Image Analysis Workflows in R

`rfia` is a zero-copy R interface to `C-Library-FastImageAnalysis` (`fia::tools` + `fia::computers`). Heavy images, binary masks, integer label maps, gradient fields, integral images, homographies, and calibration models live on the **C++17 heap**, while you orchestrate workflows line-by-line, compose branching DAG pipelines, extract region features into `data.table`s, and inspect results interactively in RStudio.

---

## 1. Installation & Staying Up to Date

### Prerequisites
- **R >= 4.2** with a C++17 compiler:
  - **macOS:** Xcode Command Line Tools (`xcode-select --install`)
  - **Windows:** Rtools (`Rtools43` / `Rtools44`)
  - **Linux:** `g++` or `clang++`
- **Python 3** (used automatically during package install to scan C++ headers and auto-generate wrappers)
- R packages `Rcpp`, `data.table`, `jsonlite` (installed automatically by R)

### Installing the Latest Version from GitHub (For You or Any New User)

Because `rfia` compiles directly against the parent repository's `tools/` and `computers/` C++17 sources without duplicating them, pass **`build = FALSE`** when installing from GitHub so R keeps the sibling C++ directories intact during `configure`:

```r
# Install remotes once if needed:
# install.packages("remotes")

# Install (or update to) the latest main branch from GitHub:
remotes::install_github(
  "SalusDiscovery/C-Library-FastImageAnalysis",
  subdir = "bindings/r",
  build  = FALSE,
  force  = TRUE   # guarantees a fresh rebuild even if DESCRIPTION Version hasn't bumped
)
```

> **Private repository?** If `SalusDiscovery/C-Library-FastImageAnalysis` is private, make sure a GitHub Personal Access Token (PAT) is configured once via `gitcreds::gitcreds_set()` (or `Sys.setenv(GITHUB_PAT = "ghp_...")`) before calling `remotes::install_github()`.

### Updating After Local C++ Changes (Zero Bookkeeping)

Whenever you (or AI) add or edit C++ tools in `C-Library-FastImageAnalysis/tools/`:
- **`library(rfia)`** automatically checks file timestamps on load (< 1 ms) and prints a reminder if C++ is newer than your installed `rfia` build.
- Refresh with **one click or one command**—no manual C++ glue editing required:
  1. **RStudio:** Open `bindings/r/rfia.Rproj` and click **Build → Install**, **OR**
  2. **Any R console:** Run `rfia::fia_update_tools()` (automatically scans all `tools/include/fia/tools/*.hpp` headers, wraps any new enums/configs/structs/functions, compiles `rfia.so`, and restarts RStudio with the fresh build).
- Run `fia_list_tools()` anytime to see every auto-wrapped `fia_*()` tool and its arguments.

---

## 2. Core Conventions & 5 Data Currencies

### Coordinate System (Zero 90° Rotation Confusion)
Every `rfia` and `fia::tools` function uses **one physical coordinate convention**:
- **Origin `(0, 0)`** = **upper-left** pixel.
- **`+x`** moves **right** (`0 .. width - 1`); **`+y`** moves **down** (`0 .. height - 1`).
- All points, rects, contours, and overlays use explicit **`x` and `y`**.
- `as_fia_image()` and `as_ebimage()` translate `EBImage` `[x, y, c]` vs. `png`/`matrix` `[row = y, col = x]` automatically at the boundary so images are never rotated or flipped.

### The 5 Data Currencies
1. **Images (`fia_image`):** Named list of 1+ single-channel C++ handles (`"m"` for mono, `c("r","g","b")` for color PNGs split directly on read, or custom stacks via `fia_combine(dapi = ..., gfp = ...)`). Metadata (`width`, `height`, `dtype`, `file_path`) lives cleanly in `fia_meta(img)` so `names(img)` contains strictly channels. 1-channel `fia_image`s pass directly into C++ tools (`g |> fia_gaussian_blur_2d(1.5)` — no `$m` needed).
2. **Masks & Label Images (`fia_mask`, `fia_labels`):** C++-resident binary `0`/`1` masks (`MaskU8`) and integer Label Images (`LabelImageI32`, `0 = background`, `1..N = ROI IDs`).
3. **Vector ROIs (`fia_roi`, `fia_roi_set`):** Points, lines, polylines, polygons, rects, circles, ellipses (interchangeable with masks/labels via `fia_rois_to_labels()` and `fia_labels_to_rois()`).
4. **Tables & 1D Vectors (`data.table` & `numeric`):** Every multi-row output (`fia_measure_regions()`, peaks, maxima, ridges, contours) is a `data.table`.
5. **Structured Metadata / Configs (`list` ↔ JSON):** Every config struct accepts either a named R `list(...)` or a JSON string/file (`fia_to_json()` / `fia_from_json()`).

---

## 3. Basic Line-by-Line Workflows

```r
library(rfia)

# Read color PNG/JPG (auto-splits channels on C++ heap!) or mono/float32 TIFF
img <- fia_read_image("path/to/image.png")
img               # <fia_image> W x H | 3 ch [r, g, b] (f32)
g <- img$g        # 1-channel fia_image keeping metadata

# Filter -> Threshold -> Binary Morphology -> Label Image
blur   <- g |> fia_gaussian_blur_2d(sigma_x = 1.2)
thresh <- fia_compute_otsu_threshold(blur) * 0.90
mask   <- blur |>
  fia_threshold_mask(thresh) |>
  fia_morph_open_mask(radius = 2L, shape = "disk") |>
  fia_morph_close_mask(radius = 3L, shape = "disk") |>
  fia_fill_holes_mask() |>
  fia_clear_border_mask()

labels <- fia_label_connected_components(mask, min_area = 50L)
# Or split touching objects automatically via Euclidean distance transform + watershed:
# labels <- fia_watershed_distance_labels(mask, min_peak_distance = 8L, min_peak_height = 3.0)

# Composable + region features -> data.table (parallelized in C++ via std::thread!)
feats <- fia_features() +
  fia_feat_shape(c("area", "perimeter", "centroid_x", "centroid_y", "circularity", "solidity")) +
  fia_feat_intensity(c("mean", "sd", "median", "mad", "q10", "q90")) +
  fia_feat_moments() +
  fia_feat_custom("iqr", function(px) diff(quantile(px, c(0.25, 0.75))))

# Measure a single channel OR all channels of `img` (auto-prefixed r_mean, g_mean, b_mean!)
dt <- fia_measure_regions(img, labels, features = feats)

# Filter Label Image using data.table syntax & trace clean Vector ROIs
keep_ids <- dt[area >= 150 & circularity >= 0.65]$label_id
good_lbl <- fia_filter_labels(labels, keep_ids, relabel = TRUE)
rois     <- fia_labels_to_rois(good_lbl)

# 1D Line profile -> ALS baseline -> Warrick peak shoulder & AUC table
prof <- fia_extract_line_profile(g, p1 = c(50, 120), p2 = c(450, 120), band_width = 20)
als  <- fia_baseline_als(prof$signal, lambda = 1e5, p = 0.002)
pks  <- fia_find_peaks_window_auc(als$corrected, win_width = 25L)
```

---

## 4. Composable DAG Workflows (`fia_workflow() + fia_step()`)

Every `fia_step("name", expr)` runs inside the workflow's own named namespace. Any step can refer to:
- **`input`** (or multiple named inputs like `img1`, `img2`)
- **Any earlier step** by name (`blur`, `mask`, `labels`)
- **Any sub-output** with standard R `$` (`prof$signal`, `als$corrected`, `fid$corners_img`)
- **Pure R math / `data.table` filtering** between C++ steps
- **`.`** as shorthand for the immediately previous step

```r
wf <- fia_workflow("cell_pipeline") +
  fia_step("g",      input$g) +
  fia_step("blur",   fia_gaussian_blur_2d(g, sigma_x = 1.2)) +
  fia_step("thresh", fia_compute_otsu_threshold(blur) * 0.90) +
  fia_step("mask",   fia_threshold_mask(blur, thresh) |> fia_morph_close_mask(2L) |> fia_fill_holes_mask()) +
  fia_step("labels", fia_label_connected_components(mask, min_area = 50L)) +
  fia_step("tbl",    fia_measure_regions(input, labels, features = feats)) +
  fia_step("rois",   fia_labels_to_rois(labels))

res <- fia_run(wf, img)
res          # prints per-step output class and elapsed ms

# Swap ONE step and re-run ONLY downstream steps (upstream steps reused from cache!):
wf2  <- wf + fia_replace("tbl", fia_measure_regions(g, labels, features = fia_features() + fia_feat_shape("area")))
res2 <- fia_run(wf2, prev_run = res)
```

### Applying a Workflow to an N-Dimensional `data.table`
```r
exp_dt <- data.table::data.table(
  sample_id = c("S1", "S1", "S2", "S2"),
  condition = c("ctrl", "ctrl", "drug", "drug"),
  z_depth   = c(1L, 2L, 1L, 2L),
  img_path  = c("s1_z1.png", "s1_z2.png", "s2_z1.png", "s2_z2.png")
)

exp_dt <- fia_run_table(
  wf, exp_dt,
  input_col = "img_path",
  out_col   = "run",
  extract   = c("tbl", "rois"),   # promotes step outputs into adjacent columns
  id_col    = "sample_id",
  storage   = "disk",
  out_dir   = "results/exp_01",
  preview   = TRUE
)
```

---

## 5. Viewing & Inspecting in RStudio

### Static Plots Pane (`fia_view() + fia_layer_*()`)
Renders right-side up (`asp = 1`, crisp nearest-neighbor pixels, `(0, 0)` upper-left `(x, y)` axes):
```r
v <- fia_view(res$g, zlim = "auto", gamma = 1.0, palette = "gray", main = "Segmented Objects") +
  fia_layer_labels(res$labels, alpha = 0.35, show_ids = TRUE) +
  fia_layer_rois(res$rois, color = "#facc15", lwd = 2)
v
```
- `zlim = "auto"` (1%–99% robust stretch for dim/bright float images), `"range"` (min–max), `"0_255"`, or numeric `c(lo, hi)`.
- Available layers: `fia_layer_mask()`, `fia_layer_labels()`, `fia_layer_rois()`, `fia_layer_edge()`, `fia_layer_corridor()`, `fia_layer_quad()`, `fia_layer_blob()`, `fia_layer_fiducial()`, `fia_layer_regions()`, `fia_layer_line()`, `fia_layer_points()`, `fia_layer_rect()`.

### Interactive Non-Blocking RStudio Viewer (`fia_inspect()`)
Opens a self-contained HTML5 Canvas app directly in RStudio's **Viewer pane** without blocking your R console—with real-time **Min / Max sliders**, **histogram**, **Auto 1–99% / Full / 0–255** presets, **Gamma & Colormap**, **zoom/pan**, live **`(x, y, raw_value / label_id)`** cursor HUD, and **overlay toggles**:

```r
# Level 1: Single image or composed fia_view() with overlays
fia_inspect(img)   # includes BOTH RGB composite and individual r/g/b channels!
fia_inspect(v)

# Level 2: Entire workflow run (Step Indexer 0:input -> N + scalar param chips + Datatype tabs)
fia_inspect(res)

# Level 3: N-dimensional data.table (Dimension dropdowns + Row stepper + Step indexer + adjacent ROI toggles!)
fia_inspect(exp_dt)
```

---

## 6. Saving Images & Disk-Backed Directory Organization

### Direct C++ File Saving (`fia_write_image()`)
- **`.png`** (lossless, compressed, supports RGBA transparency):
  - `fia_image` (color RGB/RGBA or mono) → lossless 8-bit PNG
  - `fia_mask` → lossless 0/255 PNG
  - `fia_labels` → Glasbey-colorized RGBA PNG with transparent background (`label == 0`) for instant Finder preview
- **`.tif` / `.tiff`** (zero-dependency uncompressed baseline TIFF — 5–10× faster than PNG, ImageJ/Fiji compatible):
  - `fia_image` (`f32`) → **bit-exact 32-bit IEEE float TIFF** (preserves negatives & arbitrary dynamic range!)
  - `fia_labels` (`i32`) → **bit-exact 32-bit signed int TIFF** (preserves ROI IDs up to 2 billion!)
  - `fia_read_image()` / `fia_read_labels()` round-trip both `.png` and `.tif` transparently.

### Specifying an Output Directory & Storage Modes in Workflows

Pass `out_dir = "path/to/output"` alongside `storage`, `save`, `keep`, `format`, and `preview`:

| Operating Mode | Arguments | Behavior |
| :--- | :--- | :--- |
| **All in Memory** *(Default)* | `storage = "memory", keep = "all", save = "none"` | Fast interactive development & small sets; everything stays on C++ heap. |
| **RAM-Efficient Disk Mode** | `storage = "disk", out_dir = "results/exp1", preview = TRUE` | Saves every image/mask/label step to disk, **immediately frees C++ RAM**, and stores a lightweight `fia_file_ref` that reloads lazily via `fia_load()` or `fia_inspect()`. Tables & JSON stay in memory. |
| **Selective Save / Named Keep** | `save = c("mask", "labels"), keep = c("tbl", "rois"), out_dir = "results/exp1"` | Writes ONLY named steps to disk, retains ONLY named outputs in memory, and frees all other C++ handles immediately. |
| **Results-Only Batch Mode** | `keep = "results"` | Drops all heavy C++ images/masks/labels/fields immediately while keeping all `data.table`s, ROIs, vectors, and JSON lists in memory. |

### Resulting Directory Layout (Easy Finder / File Browser Inspection)
```text
results/exp_01/
├── workflow.json                 # Recorded workflow steps, expressions & scalar params
├── S1/                           # One folder per sample_id (or row_0001, row_0002, ...)
│   ├── 00_input.png              # Input image (PNG for color/u8/mask; .tif for float32)
│   ├── 01_g.tif                  # Exact lossless 32-bit float image (format = "auto")
│   ├── 01_g_preview.png          # Contrast-stretched PNG preview (when preview = TRUE)
│   ├── 02_blur.tif
│   ├── 02_blur_preview.png
│   ├── 04_mask.png               # Lossless 0/255 binary mask
│   ├── 05_labels.tif             # Exact lossless 32-bit int Label Image (opens in Fiji!)
│   └── 05_labels_preview.png     # Colorized transparent-background PNG preview
└── S2/
    └── ...
```

Reload any disk-backed step back into C++ RAM on demand:
```r
lbl <- fia_load(res_disk$labels)  # reloads exact int32 LabelImageI32 from .tif
fia_view(res_disk$blur)           # fia_view() & fia_inspect() auto-load fia_file_ref!
```

---

## 7. Memory Management & Monitoring Primer

### Why C++ Handles Need Special Safeguards in R
Every `fia_image`, `fia_mask`, `fia_labels`, and `fia_grad_field` is an R **External Pointer (`XPtr`)**. To R's garbage collector, an `XPtr` looks like only ~56 bytes—even if it owns a 15 MB C++ pixel buffer. Without safeguards, a naive `for` loop over 500 images could accumulate gigabytes of unreachable C++ buffers before R realizes it should run `gc()`.

### The 4 Built-In Safeguards in `rfia`

1. **Live C++ Heap Accounting + Adaptive Auto-GC Watermark (Automatic Safety Net):**
   - `rfia` atomically tracks exact byte sizes of every live C++ handle.
   - When live C++ RAM crosses the soft watermark (default **256 MB**), `rfia` automatically triggers `gc(FALSE)` before the next allocation (with hysteresis so intentionally holding >256 MB never thrashes).
   - Tune anytime: `fia_mem_limit(512)` (MB) or `fia_mem_limit()` to query current limit.
2. **Real-Time Telemetry (`fia_mem_stats()`):**
   ```r
   fia_mem_stats()
   # $live_handles, $live_bytes, $live_mb, $watermark_mb, $auto_gc_runs, $by_class
   ```
3. **Deterministic Immediate Freeing (`fia_release()` & `fia_with_scope()`):**
   - `fia_release(img, blur, res)` frees C++ memory immediately without waiting for `gc()`. Accidentally using a released handle throws a clean R error (never crashes R).
   - `fia_with_scope({ ... })` evaluates a block and deterministically releases every temporary C++ handle created inside the block that isn't returned.
4. **Zero-Leak Workflow & Batch Runners (`keep = "results"`, `storage = "disk"`, `fia_run_batch()`):**
   - `fia_run()` with `storage = "disk"` or `keep = "results"` deterministically frees dropped intermediate C++ handles before returning.

### Best Practices for Loops & Large Batches
- **Prefer `fia_run_batch()` or `fia_run_table()` with `storage = "disk"` or `keep = "results"`** for 20+ images: C++ RAM stays completely flat across thousands of images.
- **In custom `for` loops**, either wrap the loop body in `fia_with_scope({ ... })` or call `fia_release(img, res)` at the end of each iteration:
  ```r
  out <- vector("list", length(files))
  for (i in seq_along(files)) {
    out[[i]] <- fia_with_scope({
      im  <- fia_read_image(files[i])
      res <- fia_run(wf, im, keep = "results")
      res$tbl
    })
  }
  fia_mem_stats()$live_mb  # ~0 MB!
  ```
- **Avoid saving `XPtr` handles via `saveRDS()` / `save()`:** External pointers cannot survive across R sessions (they deserialize as `NULL` and cleanly error). Instead, use `fia_write_image()` or `storage = "disk"` (`fia_file_ref` objects *are* plain R lists of paths and serialize safely with `saveRDS()`!).
- **Parallelizing across CPU cores:**
  - *Within one image* (100s–10,000s of ROIs): `fia_measure_regions(..., threads = 4)` parallelizes safely in C++ via `std::thread`.
  - *Across many image files*: `fia_run_batch(wf, file_paths, keep = "results", workers = 4)` parallelizes across file paths safely (never pass live `XPtr` handles into `mclapply`/`future` workers; pass file paths instead).

---

## 8. Try the Runnable RStudio Demo Script

Open and run [examples/rstudio_quickstart.R](examples/rstudio_quickstart.R) line-by-line (or Source the whole file) in RStudio to test every workflow, viewer, disk export layout, and memory safeguard immediately!
