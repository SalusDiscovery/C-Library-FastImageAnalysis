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

# Open the illustrated PDF tutorial, or browse all 140 tools in Console / HTML5 Viewer
fia_tutorial()                                # opens illustrated PDF tutorial in default PDF viewer
fia_list_tools()                              # default: type = "workflow"
fia_view_tools()                              # interactive HTML5 Viewer with search & drill-down
fia_get_params(fia_snap_blob_from_seed)       # wiring card: knobs, docs, opts<json> keys & $fields
cfg <- fia_opts(fia_snap_blob_from_seed)      # pre-filled options list (Tab-complete with cfg$)

# 1. Define composable region features with +
feats <- fia_features() +
  fia_feat_shape(c("area", "perimeter", "centroid_x", "centroid_y",
                   "circularity", "solidity")) +
  fia_feat_intensity(c("mean", "sd", "median", "mad", "q10", "q90")) +
  fia_feat_moments() +
  fia_feat_custom("iqr", function(px) diff(quantile(px, c(0.25, 0.75))))

# 2. Build a branching DAG workflow using fia_workflow() + fia_step()
#    Tip: Executing wf <- ... (Cmd+Enter) takes ~1 ms and enables live RStudio
#    Tab-completion: wf$ (steps), wf$prof$ ($fields), wf$.vec$ (by currency),
#    wf$.for$fia_signal_baseline_als$x$ (by tool param), and wf$.next$ (next tools)!
wf <- fia_workflow("object_pipeline") +
  fia_step("g",       input$g) +
  fia_step("blur",    fia_filter_gaussian(g, sigma_x = 1.2)) +
  fia_step("thresh",  fia_thresh_otsu_value(blur) * 0.90) +
  fia_step("raw_msk", fia_thresh_fixed(blur, thresh)) +
  fia_step("nobord",  fia_mask_clear_border(raw_msk)) +
  fia_step("opened",  fia_mask_open(nobord, radius = 2L, shape = "disk")) +
  fia_step("closed",  fia_mask_close(opened, radius = 3L, shape = "disk")) +
  fia_step("mask",    fia_mask_fill_holes(closed)) +
  fia_step("labels",  fia_mask_watershed_distance(mask, min_peak_distance = 12L,
                                                    min_peak_height = 5.0)) +
  fia_step("tbl",     fia_measure_regions(input, labels, features = feats)) +
  fia_step("keep_id", tbl[area >= 150 & circularity >= 0.65]$label_id) +
  fia_step("good",    fia_mask_filter(labels, keep_id, relabel = TRUE)) +
  fia_step("rois",    fia_mask_to_rois(good)) +
  fia_step("prof",    fia_signal_profile(g, p1 = c(20, 85),
                                               p2 = c(280, 85), band_width = 12)) +
  fia_step("als",     fia_signal_baseline_als(prof$signal, lambda = 1e4, p = 0.002)) +
  fia_step("pks",     fia_signal_peaks_auc(als$corrected, win_width = 21L))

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
wf2  <- wf + fia_replace("als", fia_signal_baseline_als(prof$signal, lambda = 5e4, p = 0.005))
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

# (a) Unquoted keep = .(...) inside data.table (data.table steps like `als` stay 1 list<data.table> col; JSON maps auto-unpack!)
#     Columns: sample_id, condition, z_depth, g (list<fia_image>), prof.signal (list<num>), als (list<data.table>)
dt_unpacked <- exp_dt[, fia_run_dt(wf, img_path, keep = .(g, prof$signal, als)),
                      by = .(sample_id, condition, z_depth)]

# (b) Explicitly named items rename columns (or keep JSON maps packaged as 1 column) -- works unquoted or quoted!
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

\subsection{Interactive Tool Discovery, Autocompletion & Wiring}{
Because building a workflow with \code{fia_workflow() + fia_step()} runs zero
image processing (~1-2 ms), pressing \strong{Cmd+Enter} (or \strong{Ctrl+Enter})
in RStudio after adding a step immediately puts the entire workflow's step and
\code{$field} type graph into memory to power native RStudio Tab-completion:

\itemize{
  \item \strong{Browsing Tools (Console vs. HTML5 Viewer):}
    \itemize{
      \item \code{\link{fia_list_tools}()} -- compact \code{data.table} in the R console (defaults to \code{type = "workflow"}; filter by \code{header}, \code{accepts}, \code{returns}, or \code{all = TRUE}).
      \item \code{\link{fia_view_tools}()} -- non-blocking HTML5 interactive browser in RStudio's \strong{Viewer pane} with live search, category/header/currency filters, drill-down wiring cards, expandable \code{opts<json>} default tables, clickable \code{-> Next tools} chaining buttons, and 1-click Copy buttons. Pass \code{fia_view_tools(wf = wf)} to see clickable compatible outputs from \code{wf} next to every parameter of every tool!
      \item \code{\link{fia_get_params}(fia_snap_blob_from_seed)} -- console wiring card & parameter docs for a single tool.
      \item \code{\link{fia_tutorial}()} -- opens the bundled 12-page illustrated PDF tutorial (with clickable Table of Contents and screenshots) in your system default PDF viewer.
    }
  \item \strong{Referencing Previous Step Outputs via \code{wf$<Tab>}:}
    \itemize{
      \item \code{wf$<Tab>} -- completes \code{input} and every step name defined so far (clean, zero clutter).
      \item \code{wf$input$<Tab>} -- completes input channels (\code{r}, \code{g}, \code{b}, \code{m}).
      \item \code{wf$prof$<Tab>} / \code{wf$als$<Tab>} / \code{wf$corr$left$<Tab>} -- statically completes every C++ return \code{$field} (including nested structs!) \emph{before} running \code{fia_run()}.
      \item \strong{Works directly inside \code{fia_step()} and \code{fia_run_dt(keep = .(...))}:} \code{fia_run()} automatically strips the leading \code{wf$}, so \code{wf$prof$signal} and \code{prof$signal} (or \code{wf$input$g} and \code{input$g}) execute identically.
    }
  \item \strong{Suggesting Compatible Pre-Existing Outputs for a Parameter (\code{wf$.<Tab>} & \code{fia_get_params()}):}
    \itemize{
      \item \strong{By currency right on \code{wf}:} Type \code{wf$.<Tab>} to reveal active currency buckets (\code{.img}, \code{.mask}, \code{.labels}, \code{.roi}, \code{.vec}, \code{.dt}, \code{.mat}, \code{.pt}, \code{.json}, \code{.num}). For example, \code{wf$.vec$<Tab>} lists ONLY steps containing a \code{vec<num>}, and \code{wf$.vec$prof$<Tab>} lists ONLY \code{signal}, \code{x}, \code{y} (hiding \code{band_samples<int>}).
      \item \strong{By exact tool & parameter right on \code{wf}:} Type \code{wf$.for$fia_signal_baseline_als$x$<Tab>} (then \code{$prof$<Tab>}) to autocomplete ONLY pre-existing outputs in \code{wf} whose currency matches parameter \code{x}.
      \item \strong{Auto-stripped at runtime:} \code{wf$.vec$prof$signal}, \code{wf$.img$blur}, and \code{wf$.for$fia_signal_baseline_als$x$prof$signal} are all cleanly stripped to \code{prof$signal} / \code{blur} inside \code{fia_step()} and \code{fia_run_dt()}.
      \item \strong{Console wiring card:} Call \code{\link{fia_get_params}(fia_signal_baseline_als, wf)} to print every parameter alongside its C++ doc, current \code{wf} values, compatible \code{wf} outputs, and a copyable \code{fia_step(...)} line. Bind to a variable (\code{p <- fia_get_params(fia_signal_baseline_als, wf)}) to also Tab-complete \code{p$<Tab>} and \code{p$x$<Tab>} in RStudio (note: R/RStudio intentionally does not execute arbitrary \code{fn()$} calls on Tab, so bind \code{p} or use \code{wf$.for$} directly).
    }
  \item \strong{Discovering Compatible Downstream Tools (\code{fia_get_next()} & \code{wf$.next$}):}
    \itemize{
      \item \code{\link{fia_get_next}(fia_signal_profile)} -- tools accepting its output or structural \code{$fields} (\code{$signal <vec<num>>}).
      \item \code{fia_get_next(wf$prof$signal)} or \code{fia_get_next(wf)} (last step of \code{wf}) or \code{fia_get_next(wf, view = TRUE)} (opens HTML5 Viewer pre-filtered!).
      \item \code{wf$.next$<Tab>} (or \code{wf$prof$signal$.next$<Tab>}) -- Tab-completes compatible downstream tool names directly on \code{wf}.
    }
  \item \strong{JSON Options Tab-Completion (\code{fia_opts()}):}
    \code{cfg <- \link{fia_opts}(fia_snap_blob_from_seed)} pre-fills all C++ defaults into a validated named list so \code{cfg$<Tab>} completes every valid option key with immediate typo checking.
}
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
    \code{\link{fia_mask_to_rois}()}).
  \item \strong{Tables, Small Matrices & 1D Vectors (\code{data.table}, \code{matrix(3x3)<num>}, \code{vec<num>}):} Every
    multi-row output (\code{\link{fia_measure_regions}()}, line profiles, ALS baselines,
    peaks, maxima, ridges, contours) returns a typed \code{data.table} (\code{dt(x<num>, y<num>, signal<num>)};
    C++ columnar structs inherit \code{fia::ColumnarTable} with table metadata in \code{\link{fia_meta}()});
    homographies are plain 3x3 numeric matrices (\code{\link{fia_homography_from_quad}()},
    \code{\link{fia_apply_homography}()}, base R \code{solve(H)}).
  \item \strong{JSON Maps & General Lists (\code{json} vs. \code{list}):} Pure
    key-value maps of atomic/vector pairs show as \code{json} (accepting named R
    \code{list}, JSON strings via \code{\link{fia_to_json}()}/\code{\link{fia_from_json}()},
    or \code{\link{fia_opts}()}); heterogeneous multi-object returns holding images
    or tables show as \code{list(...)}.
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
  \item \strong{Interactive Non-Blocking Viewer & Live Parameter Tuner (\code{\link{fia_inspect}()}):}
    Opens by default in RStudio's own roomy, non-blocking internal pop-up window
    (\code{viewer = "window"}, never launches Chrome/Firefox; pass \code{viewer = "pane"}
    or \code{options(rfia.viewer = "pane")} for the docked Viewer pane, or \code{"dialog"}).
    Provides live Min/Max sliders, intensity histogram, Auto 1-99\% / Full /
    0-255 presets, Gamma, Colormap, crisp zoom/pan, live \code{(x, y, raw_value)}
    HUD, and overlay toggles across 4 levels:
    (1) single image or \code{fia_view},
    (2) \strong{live workflow tuning (\code{fia_inspect(wf, img)} or \code{fia_inspect(res)})}
    with Step Indexer (\code{0: input} -> step N), Datatype Tabs (\code{Images},
    \code{Tables}, \code{JSON / Lists}, \code{ROIs / Overlays}, \code{Vectors}),
    \strong{stacked cross-step overlays} (overlay any workflow ROIs, binary masks,
    and auto-colored Glasbey label images onto \code{0: input} or any step via
    cascading dropdowns with compact \code{...} color/opacity/label-ID settings
    that update live on \strong{Shift+Enter}!),
    AND interactive widgets for every user-supplied atomic parameter (\code{num},
    \code{int}, \code{lgl}, \code{enum}/\code{chr}, plus arithmetic/filter constants)
    with a \code{This Step | All Steps} toggle and highlighted \strong{Run (Shift+Enter)}
    button that re-runs ONLY affected downstream steps while keeping your R console free!
    Retrieve tuned objects back in R via \code{\link{fia_inspect_workflow}()} /
    \code{\link{fia_inspect_result}()} (or click \strong{Copy Workflow}), and stop
    background servers anytime with \code{\link{fia_inspect_stop}()},
    and (3) n-dimensional \code{data.table} with auto-generated dimension filters
    and adjacent ROI/overlay column toggles.
  \item \strong{Interactive Workflow ROI Creation & Live C++ Snap Tuning (\code{\link{fia_get_user_roi}()}):}
    Define, edit, or \strong{live-snap} vector ROIs directly inside RStudio's internal
    window (reusing the same histogram/Min-Max/Gamma/Colormap controls as \code{fia_inspect()}).
    Supports manual types (\code{"polygon"}, \code{"point"}, \code{"line"},
    \code{"polyline"}, \code{"quad"}, \code{"rect"}, \code{"circle"}, \code{"ellipse"},
    \code{"any"}) AND live C++17 snap modes (\code{"snap"} for all 11 snap tools, or
    guided single modes like \code{"snap.circle"}, \code{"snap.blob"},
    \code{"snap.corridor"}, \code{"snap.edge"}, \code{"snap.quad"}, \code{"snap.rect"},
    \code{"snap.parallelogram"}) with pre-seeded defaults via \code{...}
    (e.g., \code{polarity = "start_light"}, \code{max_radius = 80}, \code{snap_channel = "g"}).
    In snap mode, clicking a guess snaps live in C++, dragging guess handles or tweaking
    any parameter / \code{opts<json>} updates the snapped ROI in real time, and
    \strong{Copy R Call} copies the exact \code{fia_snap_*()} call for automated workflows!
    Compose multi-slot ROI templates with \code{+} and \code{n *}
    (\code{spec <- fia_get_user_roi("well", type = "snap.circle", outward = FALSE, polarity = "start_dark") + 6 * fia_get_user_roi("spot", type = "snap.blob", outward = TRUE, polarity = "start_dark"); rois <- fia_get_user_roi(img, spec)})
    to annotate all slots in one window with a top slot indexer, muted cross-slot context
    overlays, and a named \code{fia_roi_set} return (\code{rois$well}, \code{rois$spot_1}, ...).
    Prompts \strong{only} when no ROI exists yet for \code{(sample_id, name)} or when
    \code{force = TRUE} (or \code{force = c("spot_2")}), caching per sample to
    \code{<roi_dir>/<sample_id>/<name>.roi.json} across \code{data.table}
    \code{\link{fia_run_dt}()} groups (\code{\link{fia_read_roi}()} /
    \code{\link{fia_write_roi}()}, \code{\link{fia_roi_spec}()}).
  \item \strong{Image Folder Organization & Interactive File Picker (\code{\link{fia_image_table}()} & \code{\link{fia_get_user_files}()}):}
    Turn any folder of images into a filtered, grouped, and sorted \code{data.table}
    (\code{folder}, \code{filename}, \code{<grp cols>}, \code{sample_id}, \code{path})
    using concise shorthand like \code{grp = list(method = "hand|auto|pump",
    type = "standard|!standard:lowercase", conc = "(\\\\d+)ng:num")},
    \code{replace = list(" " = "", Jaz = "Jazz")}, \code{delete = "*&^\%"}, and
    \code{filters = c("png", "tif")}. Rows sort in exact \code{grp} list order
    (preserving \code{|} keyword order + natural numeric sorting). Wrap with
    \code{\link{fia_get_user_files}("exp1_files", ...)} at the top of a script to
    interactively browse folders and refine rules with a live table preview --
    skipping the UI automatically on re-runs unless \code{force = TRUE}!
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
