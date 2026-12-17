# FastImageAnalysis (`C-Library-FastImageAnalysis`)

A **zero-dependency C++17** image-analysis primitives library (`fia::tools`) and specialized analyzer suite (`fia::computers`), compiled natively for **interactive R workflows (`rfia`)**, **native C++ tests/apps**, and **WebAssembly (WASM)** for real-time browser, mobile PWA, and R Shiny applications.

---

## Architecture Overview

| Layer | Location | Description |
| :--- | :--- | :--- |
| **Core Primitives (`fia::tools`)** | [`tools/`](tools/) | Pure C++17 image & signal processing: color extraction, 2D Gaussian/box/stripe/integral filtering, dark-ridge Hessian detection, 2D gradient fields, binary morphology & watershed, Label Images, vector ROIs, `std::thread`-parallel region feature measurement, 1D profiling/ALS baseline/Warrick peak AUC/Rosner ESD, sub-pixel edge/quad/rectangle/B-spline blob snapping, and 4-corner Smart Fiducial colorimetry. |
| **R Interactive Workbench (`rfia`)** | [`bindings/r/`](bindings/r/) | Zero-copy R interface keeping images, masks, label maps, and fields on the C++17 heap while orchestrating composable DAG workflows (`fia_workflow() + fia_step()`), `data.table` region statistics, disk-backed batch runs, and a non-blocking 3-level HTML5 Canvas RStudio Viewer (`fia_inspect()`). Auto-discovers & documents C++ tools directly from headers. |
| **Specialized Analyzers (`fia::computers`)** | [`computers/`](computers/) | Stateful production analyzers implementing `fia::IComputer` (e.g., `LfaComputer` for real-time free-hand Lateral Flow Assay quantification). |
| **WASM & Browser Streaming SDK** | [`wasm/`](wasm/) | Emscripten C++17 → WASM bindings, Web Worker streaming SDK, SVG overlay renderer, and `R-Package-USBCamera` / Shiny adapter. |

---

## Using `rfia` in R (Install & Quick-Start)

### Install the Latest Version from GitHub

**Prerequisites:** R >= 4.2, a C++17 compiler (macOS: `xcode-select --install`; Windows: Rtools; Linux: `g++`/`clang++`), and Python 3.

Because `rfia` compiles directly against the repository's `tools/` and `computers/` C++17 sources (and auto-generates wrappers + `?help` pages directly from the C++ headers during install), pass **`build = FALSE`**:

```r
# install.packages("remotes") # once if needed

remotes::install_github(
  "SalusDiscovery/C-Library-FastImageAnalysis",
  subdir = "bindings/r",
  build  = FALSE,
  force  = TRUE   # guarantees a fresh rebuild of the latest main branch
)
```

*(If the repository is private, configure a GitHub PAT once via `gitcreds::gitcreds_set()` before installing.)*

### Quick-Start Example (`fia_workflow() + fia_step()`)

```r
library(rfia)
library(data.table)

# Open the illustrated PDF tutorial or built-in package guide anytime in RStudio:
fia_tutorial()   # opens the 10-page illustrated PDF tutorial in your default PDF viewer
?rfia

# Browse workflow-ready C++ tools in Console or interactive HTML5 Viewer pane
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
#    Any step can reference `input`, any earlier step by name, any sub-output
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
res$tbl               # data.table with shape + r_/g_/b_ intensity features
fia_inspect(res)      # Step indexer + Min/Max sliders + Tables/JSON/ROIs/Vectors

# Static Plots-pane view with + overlays ((0, 0) upper-left, +x right, +y down)
fia_view(res$g, zlim = "auto") +
  fia_layer_labels(res$good, alpha = 0.35, show_ids = TRUE) +
  fia_layer_rois(res$rois, color = "#facc15", lwd = 2)

# 4. Tweak ONE step & re-run ONLY downstream steps (upstream steps cached!)
wf2  <- wf + fia_replace("als", fia_baseline_als(prof$signal, lambda = 5e4, p = 0.005))
res2 <- fia_run(wf2, prev_run = res)

# 5. Save to an organized output directory in your project & free C++ RAM immediately
out_dir <- file.path(getwd(), "rfia_demo_out")
res_disk <- fia_run(
  wf, sample_png,
  storage   = "disk",
  out_dir   = out_dir,
  sample_id = "sample_01",
  format    = "auto",   # PNG for RGB/Mask, exact lossless 32-bit TIFF for F32/Labels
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

# 8. Monitor & release C++ heap memory anytime
fia_mem_stats()
fia_release(img, res, res2)
```

- **Illustrated 10-Page PDF Tutorial:** [`bindings/r/inst/doc/rfia_tutorial.pdf`](bindings/r/inst/doc/rfia_tutorial.pdf) (or run `fia_tutorial()` from R!)
- **Full R Guide & Memory Management Primer:** [`bindings/r/README.md`](bindings/r/README.md) (also available via `?rfia` in RStudio)
- **Self-Contained Runnable RStudio Test Script:** [`bindings/r/examples/rstudio_quickstart.R`](bindings/r/examples/rstudio_quickstart.R)
- **Local Developer Refresh:** Open [`bindings/r/rfia.Rproj`](bindings/r/rfia.Rproj) and click **Build → Install**, or run `rfia::fia_update_tools()` from any R console.

---

## C++17 & WebAssembly Builds

```bash
# Run native C++17 unit tests, trajectory simulator, and LFA stress tests
make test

# Compile Emscripten WebAssembly bundle (wasm/dist/lfa_computer.{js,wasm})
make wasm
make test_wasm
```

For full architectural documentation, see [`docs/METHODS_AND_ARCHITECTURE.md`](docs/METHODS_AND_ARCHITECTURE.md) and [`ProjectPlan.md`](ProjectPlan.md).
