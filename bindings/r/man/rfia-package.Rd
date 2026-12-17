\encoding{UTF-8}
\name{rfia-package}
\alias{rfia-package}
\alias{rfia}
\docType{package}
\title{Interactive C++17 FastImageAnalysis Workflows from R}
\description{
Zero-copy R interface to \code{C-Library-FastImageAnalysis} (\code{fia::tools} and \code{fia::computers}).
Heavy images (\code{fia_image}), binary masks (\code{fia_mask}), integer label maps (\code{fia_labels}),
gradient fields, integral images, homographies, and calibration models live on the C++17 heap while
you build branching workflows with \code{fia_workflow() + fia_step()}, extract parallel region features
into \code{data.table}s, save organized outputs to disk, and inspect results interactively in RStudio.
}
\details{

\subsection{Quick-Start Example (\code{fia_workflow() + fia_step()})}{
\preformatted{
library(rfia)
library(data.table)

# Browse all 124+ auto-discovered C++ tools and arguments
fia_list_tools()

# 1. Define composable region features with +
feats <- fia_features() +
  fia_feat_shape(c("area", "perimeter", "centroid_x", "centroid_y",
                   "circularity", "solidity")) +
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
  fia_step("labels",  fia_watershed_distance_labels(mask, min_peak_distance = 12L,
                                                    min_peak_height = 5.0)) +
  fia_step("tbl",     fia_measure_regions(input, labels, features = feats)) +
  fia_step("keep_id", tbl[area >= 150 & circularity >= 0.65]$label_id) +
  fia_step("good",    fia_filter_labels(labels, keep_id, relabel = TRUE)) +
  fia_step("rois",    fia_labels_to_rois(good)) +
  fia_step("prof",    fia_extract_line_profile(g, p1 = c(20, 85),
                                               p2 = c(280, 85), band_width = 12)) +
  fia_step("als",     fia_baseline_als(prof$signal, lambda = 1e4, p = 0.002)) +
  fia_step("pks",     fia_find_peaks_window_auc(als$corrected, win_width = 21L))

# 3. Run in memory on the bundled sample image & inspect in RStudio Viewer!
sample_png <- fia_example_image("cells")   # or fia_example_image("lfa")
img <- fia_read_image(sample_png)
res <- fia_run(wf, img)
res$tbl               # data.table with shape + r_/g_/b_ intensity features
fia_inspect(res)      # Step indexer + Min/Max sliders + Tables/JSON/ROIs/Vectors

# Static Plots-pane view with + overlays
fia_view(res$g, zlim = "auto") +
  fia_layer_labels(res$good, alpha = 0.35, show_ids = TRUE) +
  fia_layer_rois(res$rois, color = "#facc15", lwd = 2)

# 4. Tweak one step & re-run ONLY downstream steps (upstream steps cached!)
wf2  <- wf + fia_replace("als", fia_baseline_als(prof$signal, lambda = 5e4, p = 0.005))
res2 <- fia_run(wf2, prev_run = res)

# 5. Save to an organized output folder in your project & free C++ RAM immediately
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

# (b) Explicitly named items stay packaged as 1 column (`alsObject = als`) -- works unquoted or quoted!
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
fia_inspect(exp_dt)   # Dimension dropdowns -> Step indexer -> Datatype tabs

# 8. Check & free C++ memory
fia_mem_stats()
fia_release(img, res, res2)
}

Every step added via \code{\link{fia_step}(id, expr)} evaluates inside the
workflow's private named environment so later steps can reference \code{input}
(or multiple named inputs like \code{img1}, \code{img2}), any earlier step by
name, any sub-output via \code{$}, or \code{.} for the immediately previous step.
Use \code{\link{fia_replace}()}, \code{\link{fia_insert_after}()}, and
\code{\link{fia_drop}()} to edit workflows immutably. See also the runnable
self-contained script in \code{bindings/r/examples/rstudio_quickstart.R}.
}

\subsection{Coordinate System & 5 Primary Data Currencies}{
All \code{rfia} and \code{fia::tools} functions use one physical coordinate system:
\strong{origin (0, 0) at the upper-left pixel}, \strong{+x right} (\code{0..width-1}),
and \strong{+y down} (\code{0..height-1}). All points, rects, contours, and overlays
use explicit \code{x} and \code{y}. \code{\link{as_fia_image}()} and
\code{\link{as_ebimage}()} handle \code{EBImage} \code{[x, y, c]} vs. standard
\code{png}/\code{matrix} \code{[row = y, col = x]} orientation automatically so
images are never rotated 90 degrees.

\enumerate{
  \item \strong{Images (\code{fia_image}):} Named list of 1+ single-channel C++
    handles (\code{"m"} for mono, \code{c("r", "g", "b")} for color PNGs split
    directly during C++ decode, or custom stacks via \code{\link{fia_combine}()}).
    Metadata (\code{width}, \code{height}, \code{dtype}, \code{file_path}) lives
    in \code{\link{fia_meta}(img)} so \code{names(img)} contains strictly channels.
    1-channel \code{fia_image}s pass directly into C++ tools without \code{$m}.
  \item \strong{Masks & Label Images (\code{fia_mask}, \code{fia_labels}):}
    C++-resident binary \code{0/1} masks (\code{MaskU8}) and integer Label Images
    (\code{LabelImageI32}, \code{0 = background}, \code{1..N = ROI IDs}).
  \item \strong{Vector ROIs (\code{fia_roi}, \code{fia_roi_set}):} Points, lines,
    polylines, polygons, rects, circles, and ellipses (convertible both ways with
    masks/labels via \code{\link{fia_rois_to_labels}()} and
    \code{\link{fia_labels_to_rois}()}).
  \item \strong{Tables & 1D Vectors (\code{data.table}, \code{numeric}):} Every
    multi-row output (\code{\link{fia_measure_regions}()}, peaks, maxima, ridges,
    contours) returns a \code{data.table} directly.
  \item \strong{Structured Metadata & Configs (\code{list} <-> JSON):} Every C++
    config struct accepts either a named R \code{list} or a JSON string/file via
    \code{\link{fia_to_json}()} / \code{\link{fia_from_json}()}.
}
}

\subsection{Viewing & Inspecting in RStudio}{
\itemize{
  \item \strong{Static Plots pane (\code{\link{fia_view}()} + \code{fia_layer_*()}):}
    Exact 1:1 pixel aspect ratio (\code{asp = 1}), nearest-neighbor pixels,
    (0, 0) upper-left \code{(x, y)} axes, plus \code{zlim = "auto"} (1-99 percentile),
    \code{"range"}, \code{"0_255"}, or numeric \code{c(lo, hi)}, \code{gamma},
    and \code{palette} (\code{"gray"}, \code{"viridis"}, \code{"magma"}, \code{"turbo"},
    \code{"red"}, \code{"green"}, \code{"blue"}). Layer overlays with \code{+}
    (\code{fia_layer_labels}, \code{fia_layer_mask}, \code{fia_layer_rois},
    \code{fia_layer_blob}, \code{fia_layer_quad}, \code{fia_layer_edge},
    \code{fia_layer_corridor}, \code{fia_layer_fiducial}, \code{fia_layer_regions}).
  \item \strong{Interactive Non-Blocking Viewer (\code{\link{fia_inspect}()}):}
    Self-contained HTML5 Canvas app in RStudio's Viewer pane (never blocks your R
    console!) with live Min/Max sliders, intensity histogram, Auto 1-99\% / Full /
    0-255 presets, Gamma, Colormap, crisp zoom/pan, live \code{(x, y, raw_value)}
    HUD, and overlay toggles. Handles 3 levels seamlessly:
    (1) single image or \code{fia_view},
    (2) \code{fia_run_result} with Step Indexer (\code{0: input} -> step N),
    scalar parameter chips, and Datatype Tabs (\code{Images}, \code{Tables},
    \code{JSON / Lists}, \code{ROIs / Overlays}, \code{Vectors}),
    and (3) n-dimensional \code{data.table} with auto-generated dimension filters
    and adjacent ROI/overlay column toggles.
}
}

\subsection{Saving Images & Disk-Backed Directory Organization}{
\code{\link{fia_write_image}()} writes directly from C++:
\itemize{
  \item \strong{.png}: lossless 8-bit PNG (RGB/RGBA for multi-channel \code{fia_image},
    0/255 for \code{fia_mask}, Glasbey-colorized transparent-background RGBA for
    \code{fia_labels} preview).
  \item \strong{.tif / .tiff}: zero-dependency uncompressed baseline TIFF
    (5-10x faster than PNG, opens natively in ImageJ/Fiji) storing bit-exact
    32-bit IEEE floats (\code{fia_image}) and 32-bit signed integers
    (\code{fia_labels}, supporting ROI IDs > 65535).
}

In \code{\link{fia_run}()}, \code{\link{fia_run_batch}()}, and \code{\link{fia_run_table}()},
choose among three operating states:
\itemize{
  \item \strong{All in memory (default):} \code{storage = "memory", keep = "all", save = "none"}.
  \item \strong{RAM-efficient disk mode:} \code{storage = "disk", out_dir = "results/exp_01", preview = TRUE}.
    Writes every image/mask/label step to disk, immediately frees C++ RAM, and stores
    a lightweight \code{fia_file_ref} that reloads via \code{\link{fia_load}()} or
    automatically inside \code{fia_view()} / \code{fia_inspect()}. Tables and JSON stay in memory.
  \item \strong{Selective save / named keep:} e.g., \code{save = c("mask", "labels")},
    \code{keep = "results"} (keep only tables/lists/ROIs/vectors) or \code{keep = c("tbl", "mask")}.
}

Saved directory structure for easy file-browser review:
\preformatted{
<out_dir>/
  workflow.json                  # Workflow steps, expressions & scalar params
  <sample_id>/                   # One folder per sample_id / row
    00_input.png                 # Input image
    01_g.tif                     # Exact lossless 32-bit float image (format="auto")
    01_g_preview.png             # Optional stretched PNG preview (preview=TRUE)
    04_mask.png                  # Lossless 0/255 binary mask
    05_labels.tif                # Exact 32-bit int LabelImage (Fiji-compatible)
    05_labels_preview.png        # Optional colorized transparent PNG preview
}
}

\subsection{Memory Management & Monitoring Safeguards}{
Because an R External Pointer (\code{XPtr}) looks like ~56 bytes to R's garbage
collector even when owning a multi-megabyte C++ pixel buffer, \code{rfia} includes
4 built-in safeguards so loops never exhaust RAM:
\enumerate{
  \item \strong{Live C++ Byte Counter + Adaptive Auto-GC Watermark:}
    Every handle tracks its exact buffer bytes atomically. Crossing the soft
    watermark (default 256 MB; tune via \code{\link{fia_mem_limit}(mb)}) automatically
    triggers \code{gc(FALSE)} with hysteresis so naive \code{for} loops stay bounded
    without thrashing.
  \item \strong{Live Monitoring:} Call \code{\link{fia_mem_stats}()} anytime to see
    \code{live_handles}, \code{live_mb}, \code{watermark_mb}, \code{auto_gc_runs},
    and per-class breakdowns (\code{by_class}).
  \item \strong{Deterministic Immediate Freeing:} Call \code{\link{fia_release}(...)}
    on any handle, list, or \code{fia_run_result} to free C++ RAM immediately
    (reusing a released handle raises a clean R error), or wrap loop bodies in
    \code{\link{fia_with_scope}({ ... })} to release all unreturned temporaries on exit.
  \item \strong{Zero-Leak Batch Modes:} \code{fia_run(..., keep = "results")},
    \code{storage = "disk"}, \code{\link{fia_run_batch}()}, and \code{\link{fia_run_table}()}
    deterministically release dropped intermediate C++ handles on every iteration.
}

\strong{Best practices:}
\itemize{
  \item Do not persist live \code{XPtr} handles with \code{saveRDS()} (they become
    null in a new session); use \code{fia_write_image()} or \code{storage = "disk"}
    (\code{fia_file_ref} objects serialize safely with \code{saveRDS()}).
  \item For parallel speed within one image, use \code{fia_measure_regions(..., threads = 4)}
    (C++17 \code{std::thread}). Across many files, pass file paths (not live \code{XPtr}s)
    to \code{fia_run_batch(..., workers = 4)}.
}
}

\subsection{Installation from GitHub & Updating Tools}{
Install or update to the latest version from GitHub (requires C++17 compiler --
Xcode CLT on macOS or Rtools on Windows -- plus Python 3). Always pass
\code{build = FALSE} so \code{remotes} keeps the parent repository's C++17
\code{tools/} and \code{computers/} sources intact during \code{configure}:
\preformatted{
remotes::install_github(
  "SalusDiscovery/C-Library-FastImageAnalysis",
  subdir = "bindings/r",
  build  = FALSE,
  force  = TRUE
)
}

After local C++ edits to \code{C-Library-FastImageAnalysis/tools/}:
\itemize{
  \item \code{library(rfia)} checks C++ timestamps in < 1 ms on attach and notifies
    you if a rebuild is needed.
  \item Click \strong{Build -> Install} in \code{bindings/r/rfia.Rproj}, or call
    \code{\link{fia_update_tools}()} from any R session to automatically re-scan
    C++ headers, regenerate wrappers and \code{?help} pages, recompile, and reload.
}
}
}
\seealso{
\code{\link{fia_list_tools}}, \code{\link{fia_workflow}}, \code{\link{fia_step}},
\code{\link{fia_run}}, \code{\link{fia_run_table}}, \code{\link{fia_measure_regions}},
\code{\link{fia_view}}, \code{\link{fia_inspect}}, \code{\link{fia_mem_stats}},
\code{\link{fia_update_tools}}
}
