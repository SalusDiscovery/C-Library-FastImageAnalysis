# `rfia` — Interactive C++17 Image Analysis Workflows in R

`rfia` is a zero-copy R interface to `C-Library-FastImageAnalysis` (`fia::tools` + `fia::computers`). Heavy images, binary masks, integer label maps, gradient fields, integral images, homographies, and calibration models live on the **C++17 heap**, while you build branching DAG workflows with `fia_workflow() + fia_step()`, extract parallel region features into `data.table`s, save organized outputs to disk, and inspect results interactively in RStudio.

> **Tip:** Open the **12-page illustrated PDF tutorial** anytime from R via `fia_tutorial()` (or view [`inst/doc/rfia_tutorial.pdf`](inst/doc/rfia_tutorial.pdf) directly on GitHub). All of this guide is also available via `?rfia`, and every C++ tool has auto-generated help straight from the C++ headers (e.g., `?fia_extract_channel`, `?fia_snap_blob_from_seed`, `?fia_watershed_distance_labels`).

---

## 1. Quick-Start Example (`fia_workflow() + fia_step()`)

```r
library(rfia)
library(data.table)

# Open the illustrated PDF tutorial, or browse workflow-ready C++ tools in Console / HTML5 Viewer
fia_tutorial()                                # opens illustrated 12-page PDF tutorial in default PDF viewer
fia_list_tools()                              # default: type = "workflow"
fia_view_tools()                              # interactive HTML5 Viewer with search, drill-down & opts<json>
fia_get_next(fia_extract_line_profile)        # discover downstream tools accepting its outputs / $fields
fia_tool_info(fia_snap_blob_from_seed)        # full wiring card: top-level knobs, opts<json> keys & outputs
cfg <- fia_opts(fia_snap_blob_from_seed)      # pre-filled, validated options list (Tab-complete with cfg$!)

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

# (a) Unquoted keep = .(...) inside data.table (data.table steps like `als` stay 1 list<data.table> col; JSON maps auto-unpack!)
#     Columns: sample_id, condition, z_depth, g (list<fia_image>), prof.signal (list<num>), als (list<data.table>)
dt_unpacked <- exp_dt[, fia_run_dt(wf, img_path, keep = .(g, prof$signal, als)),
                      by = .(sample_id, condition, z_depth)]

# (b) Explicitly named items rename columns (or keep JSON maps packaged as 1 column) — works with unquoted or quoted!
#     Columns: sample_id, condition, z_depth, g (list<fia_image>), myprof (list<num>), alsTable (list<data.table>)
dt_packaged <- exp_dt[, fia_run_dt(wf, img_path, keep = .(g = g, myprof = prof$signal, alsTable = als)),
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
4. **Tables, Small Matrices & 1D Vectors (`data.table`, `matrix(3x3)<num>`, `vec<num>`):** Every multi-row output (`fia_measure_regions()`, line profiles, ALS baselines, peaks, maxima, ridges, contours) is a typed `data.table` (C++ columnar structs inherit `fia::ColumnarTable`, with table metadata like `band_samples` / `iterations` in `fia_meta(dt)`). Homographies are plain `3×3` matrices.
5. **Structured Metadata / Configs (`list` ↔ JSON):** Every config struct accepts either a named R `list(...)` or a JSON string/file (`fia_to_json()` / `fia_from_json()`).

---

## 4. Interactive Tool Discovery, Autocompletion & Wiring

Because building a workflow with `fia_workflow() + fia_step()` runs **zero image processing** (~1–2 ms), pressing **Cmd+Enter** (or **Ctrl+Enter**) after adding a step immediately puts the entire workflow's step and `$field` type graph into memory to power native RStudio Tab-completion:

- **Browse Tools in Console or HTML5 Viewer:**
  - `fia_list_tools()` — programmable `data.table` in Console (`type = "workflow"` by default; filter by `header`, `accepts`, `returns`, or `all = TRUE`).
  - `fia_view_tools()` — non-blocking HTML5 interactive browser in RStudio's **Viewer pane** with live search, category/header/currency filters, drill-down wiring cards, expandable `opts<json>` default tables, clickable **`→ Next tools`** chaining buttons, and 1-click Copy buttons. Pass **`fia_view_tools(wf = wf)`** to display clickable compatible outputs from `wf` next to every parameter of every tool!
- **Reference Previous Outputs (`wf$<Tab>`):**
  - `wf$<Tab>` completes `input` and every step defined so far (`input`, `g`, `blur`, `prof`, `als`, ...).
  - `wf$input$<Tab>` completes channels (`r`, `g`, `b`, `m`).
  - `wf$prof$<Tab>` / `wf$als$<Tab>` / `wf$corr$left$<Tab>` statically completes every C++ return `$field` (including nested structs!) *before* running `fia_run()`.
  - Works directly inside `fia_step()` and `fia_run_dt(keep = .(...))` — the leading `wf$` is auto-stripped (`wf$prof$signal` and `prof$signal` execute identically).
- **Autocomplete Compatible Pre-Existing Outputs for a Parameter (`wf$.<Tab>` & `fia_get_params()`):**
  - **By currency right on `wf`:** Type `wf$.<Tab>` to see active currency buckets (`.img`, `.mask`, `.labels`, `.roi`, `.vec`, `.dt`, `.mat`, `.pt`, `.json`, `.num`). For example, `wf$.vec$<Tab>` shows ONLY steps containing `vec<num>`, and `wf$.vec$prof$<Tab>` shows ONLY `signal`, `x`, `y` (excluding `band_samples<int>`).
  - **By exact tool & parameter right on `wf`:** Type `wf$.for$fia_baseline_als$x$<Tab>` (then `$prof$<Tab>`) to autocomplete ONLY pre-existing outputs matching parameter `x`.
  - **Auto-stripped at runtime:** `wf$.vec$prof$signal`, `wf$.img$blur`, and `wf$.for$fia_baseline_als$x$prof$signal` all strip cleanly to `prof$signal` / `blur` inside `fia_step()` and `fia_run_dt()`.
  - **Console wiring card:** Call `fia_get_params(wf, fia_baseline_als)` to print compatible `wf` outputs for every parameter plus a copyable `fia_step(...)` line (or bind `p <- fia_get_params(wf, fia_baseline_als)` for `p$<Tab>` and `p$x$<Tab>` — note that RStudio does not execute arbitrary `fn()$` calls on Tab, so bind `p` or use `wf$.for$` directly).
- **Discover Compatible Downstream Tools (`fia_get_next()` & `wf$.next$`):**
  - `fia_get_next(fia_extract_line_profile)` (from a tool — inspects structural `$fields` like `$signal`), `fia_get_next(wf$prof$signal)` (from a step/field), `fia_get_next(wf)` (from the last step), or `fia_get_next(wf, view = TRUE)` (opens HTML5 Viewer pre-filtered!).
  - `wf$.next$<Tab>` (or `wf$prof$signal$.next$<Tab>`) Tab-completes compatible downstream tool names directly on `wf`.
- **JSON Options Tab-Completion (`fia_opts()`):**
  - `cfg <- fia_opts(fia_snap_blob_from_seed)` pre-fills all C++ defaults into a validated named list so `cfg$<Tab>` completes every valid key with instant typo checking.

---

## 5. Viewing & Inspecting in RStudio

- **Static Plots pane (`fia_view() + fia_layer_*()`):** Exact `asp = 1`, crisp nearest-neighbor pixels, `(0, 0)` upper-left `(x, y)` axes, `zlim = "auto" | "range" | "0_255" | c(lo, hi)`, `gamma`, `palette`.
- **Interactive Non-Blocking Viewer & Live Parameter Tuner (`fia_inspect()`):** Opens by default in RStudio's own roomy, non-blocking internal pop-up window (`viewer = "window"` — never opens Chrome/Firefox; use `viewer = "pane"` or `options(rfia.viewer = "pane")` for the docked Viewer pane, or `"dialog"`) with live **Min / Max sliders**, **histogram**, **Auto 1–99% / Full / 0–255** presets, **Gamma & Colormap**, **zoom/pan**, live **`(x, y, raw_value / label_id)`** HUD, and **overlay toggles**:
  1. Single image or composed `fia_view()`
  2. **Live workflow tuning (`fia_inspect(wf, img)` or `fia_inspect(res)`):** Step Indexer (`0: input` → `N`), Datatype Tabs (`Images`, `Tables`, `JSON / Lists`, `ROIs / Overlays`, `Vectors`), **stacked cross-step overlays** (overlay any workflow ROIs, binary masks, and auto-colored Glasbey label images onto `0: input` or any step via compact cascading dropdowns with expandable `...` Color / Opacity / Label-IDs controls that update live on `Shift+Enter`!), and interactive widgets for every user-supplied atomic parameter (`num`, `int`, `lgl`, `enum`/`chr`, plus arithmetic/filter constants) with a **`This Step | All Steps`** toggle and a highlighted **`Run (Shift+Enter)`** button that re-runs ONLY affected downstream steps without blocking your R console! Retrieve tuned objects in R anytime via `fia_inspect_workflow()` / `fia_inspect_result()` (or click **Copy Workflow**).
  3. N-dimensional `data.table` (`fia_run_table()`) with auto-built dimension dropdowns + row stepper + adjacent ROI column toggles
- **Interactive Multi-Slot ROI & Live C++ Snap Editor (`fia_get_user_roi()` / `fia_roi_spec()`):** Compose multi-ROI templates with `+` and `n *` to preset toolbar pills and snap parameters across slots in one RStudio window (with top slot indexer, muted lavender cross-slot overlays, per-slot `<roi_dir>/<sample_id>/<slot>.roi.json` caching, and a named `fia_roi_set` output):
  ```r
  spec <- fia_get_user_roi("well", type = "snap.circle", outward = FALSE, polarity = "start_dark") +
    6 * fia_get_user_roi("spot", type = "snap.blob", outward = TRUE, polarity = "start_dark")
  rois <- fia_get_user_roi(img, spec)   # returns named fia_roi_set: rois$well, rois$spot_1..spot_6
  ```
- **Image Folder Organizer & Interactive File Picker (`fia_image_table()` / `fia_get_user_files()`):** Turn any folder of experimental images into a filtered, grouped, and `grp`-ordered `data.table` ready for `fia_run_dt()` and `fia_inspect()`:
  ```r
  files_dt <- fia_get_user_files(
    name    = "exp1_files",
    dir     = "data/exp1",
    grp     = list(method = "hand|auto|pump", type = "standard|!standard:lowercase"),
    replace = list(" " = "", Jaz = "Jazz"),
    delete  = "*&^%",
    filters = c("png", "tif")
  )
  ```
  `fia_get_user_files()` opens an RStudio folder browser + live table preview **only** when `exp1_files` isn't already in your workspace or cached in `rfia_files/` (or when `force = TRUE`), and lets you tweak rules, reorder `grp` sort priority, uncheck bad files, peek thumbnails, and **Copy R Call**!
- **Interactive Workflow ROI Creator & Live C++ Snap Tuner (`fia_get_user_roi()`):** Drop `fia_step("roi", fia_get_user_roi(input, "well", type = "snap.circle", polarity = "start_light"))` directly into any workflow or `data.table` `fia_run_dt()` batch! Opens an HTML5 Canvas ROI Editor inside RStudio (sharing `fia_inspect()`'s histogram & display window controls) supporting manual shapes (`polygon`, `point`, `line`, `polyline`, `quad`, `rect`, `circle`, `ellipse`, `any`) AND all 11 live C++17 Snap tools (`type = "snap"` or guided `"snap.blob"`, `"snap.circle"`, `"snap.edge"`, `"snap.corridor"`, `"snap.quad"`, `"snap.rect"`, `"snap.parallelogram"`). Clicking a guess snaps live in C++ (~2–4 ms); dragging guess handles, clicking **Redefine Guess**, or tweaking any parameter / `opts<json>` updates the snapped ROI in real time, and **Copy R Call** copies the exact `fia_snap_*()` call for zero-UI automated workflows! Prompts **only** if no ROI is cached yet for `(sample_id, name)` or when `force = TRUE`, persisting per-sample JSON (plus snap provenance) to `<roi_dir>/<sample_id>/<name>.roi.json` (`fia_write_roi()` / `fia_read_roi()`).

---

## 6. Saving Images & Disk-Backed Directory Organization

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

## 7. Memory Management & Monitoring Primer

Because an R External Pointer (`XPtr`) looks like ~56 bytes to R's garbage collector even when owning a multi-megabyte C++ buffer, `rfia` builds in **4 safeguards**:

1. **Live C++ Byte Counter + Adaptive Auto-GC Watermark:** Tracks exact buffer bytes atomically; crossing the soft limit (default **256 MB**, tune via `fia_mem_limit(512)`) automatically triggers `gc(FALSE)` with hysteresis so naive loops stay bounded without thrashing.
2. **Real-Time Telemetry:** `fia_mem_stats()` reports `live_handles`, `live_mb`, `watermark_mb`, `auto_gc_runs`, and `by_class`.
3. **Deterministic Immediate Freeing:** `fia_release(img, res)` frees C++ memory immediately (reusing a released handle throws a clean R error), and `fia_with_scope({ ... })` releases all unreturned temporary handles on block exit.
4. **Zero-Leak Workflow & Batch Modes:** `fia_run(..., keep = "results")`, `storage = "disk"`, `fia_run_batch()`, and `fia_run_table()` deterministically release dropped intermediate C++ handles on every iteration.

**Best practices:**
- Never persist live `XPtr` handles via `saveRDS()`; save via `fia_write_image()` or `storage = "disk"` (`fia_file_ref` serializes safely via `saveRDS()`).
- For parallelism *within one image*, use `fia_measure_regions(..., threads = 4)` (C++17 `std::thread`); *across many files*, pass file paths (not live `XPtr`s) to `fia_run_batch(..., workers = 4)`.
