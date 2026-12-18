#!/usr/bin/env Rscript
# Reproducible Tutorial Builder for `rfia`
# Generates real figures from `rfia`, captures real headless-Chrome screenshots of
# `fia_inspect()` and `fia_view_tools(wf = wf)`, composes a styled HTML5 tutorial
# with clickable Table of Contents and crisp vector diagrams, and renders
# `bindings/r/inst/doc/rfia_tutorial.pdf` via Google Chrome headless.

suppressPackageStartupMessages({
  library(rfia)
  library(data.table)
  library(jsonlite)
})

# Resolve bindings/r directory whether invoked from repo root or bindings/r
args <- commandArgs(trailingOnly = FALSE)
file_arg <- sub("^--file=", "", args[grep("^--file=", args)])
script_dir <- if (length(file_arg) == 1L && nzchar(file_arg)) dirname(normalizePath(file_arg)) else file.path(getwd(), "bindings/r/tools")
pkg_dir <- normalizePath(file.path(script_dir, ".."))
out_dir <- file.path(pkg_dir, "inst", "doc")
dir.create(out_dir, recursive = TRUE, showWarnings = FALSE)
out_pdf <- file.path(out_dir, "rfia_tutorial.pdf")

chrome_bin <- Sys.getenv("FIA_CHROME", unset = "/Applications/Google Chrome.app/Contents/MacOS/Google Chrome")
if (!file.exists(chrome_bin)) {
  stop("Google Chrome not found at: ", chrome_bin, ". Set FIA_CHROME env var to Chrome/Chromium binary.")
}

work_dir <- tempfile("rfia_tut_assets_")
dir.create(work_dir, recursive = TRUE, showWarnings = FALSE)
on.exit(unlink(work_dir, recursive = TRUE, force = TRUE), add = TRUE)

b64_img <- function(path) {
  raw <- readBin(path, what = "raw", n = file.info(path)$size)
  paste0("data:image/png;base64,", gsub("[\r\n]", "", jsonlite::base64_enc(raw)))
}

run_chrome <- function(flags) {
  status <- system2(chrome_bin, flags, stdout = FALSE, stderr = FALSE)
  if (status != 0L) stop("Chrome failed with exit status ", status)
}

message("[rfia tutorial] 1/4 Running real rfia workflows & generating high-DPI figures...")

# ---------------------------------------------------------------------------
# Figure 1: Full segmentation + overlay + 1D line profile / ALS / Peak AUC
# ---------------------------------------------------------------------------
feats <- fia_features() +
  fia_feat_shape(c("area", "perimeter", "centroid_x", "centroid_y", "circularity", "solidity")) +
  fia_feat_intensity(c("mean", "sd", "median", "mad", "q10", "q90")) +
  fia_feat_moments()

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

sample_png <- fia_example_image("cells")
img <- fia_read_image(sample_png)
res <- fia_run(wf, img)

# Fig 1a: Segmentation & pixel-center ROI overlays
fig_seg <- file.path(work_dir, "fig_seg.png")
grDevices::png(fig_seg, width = 1200, height = 740, res = 165, bg = "#ffffff")
plot(
  fia_view(res$g, zlim = "auto", main = "fia_view(res$g) + labels + ROIs + profile") +
    fia_layer_labels(res$good, alpha = 0.38, show_ids = TRUE) +
    fia_layer_rois(res$rois, color = "#facc15", lwd = 2.0) +
    fia_layer_line(c(20, 85), c(280, 85), color = "#38bdf8", lwd = 2.2)
)
grDevices::dev.off()

# Fig 1b: 1D Line Profile, ALS Baseline & Corrected Signal with Detected Peaks
fig_sig <- file.path(work_dir, "fig_sig.png")
grDevices::png(fig_sig, width = 1200, height = 740, res = 165, bg = "#ffffff")
par(mfrow = c(2, 1), mar = c(3.2, 3.6, 2.0, 0.8), mgp = c(2.0, 0.55, 0), family = "sans")
px <- res$prof$x
plot(px, res$prof$signal, type = "l", col = "#1e293b", lwd = 2,
     xlab = "", ylab = "Intensity", main = "1D Profile (prof$signal) & ALS Baseline")
lines(px, res$als$baseline, col = "#ef4444", lwd = 2, lty = 2)
legend("topright", legend = c("prof$signal", "als$baseline"), col = c("#1e293b", "#ef4444"),
       lwd = 2, lty = c(1, 2), bty = "n", cex = 0.82)
grid(col = "#e2e8f0")

y_cor <- res$als$corrected
y_rng <- range(y_cor, na.rm = TRUE)
plot(px, y_cor, type = "l", col = "#0284c7", lwd = 2,
     ylim = c(y_rng[1] - 0.05 * diff(y_rng), y_rng[2] + 0.28 * diff(y_rng)),
     xlab = "x (px)", ylab = "Corrected", main = "Corrected Signal (als$corrected) & Window AUC Peaks")
abline(h = 0, col = "#94a3b8", lty = 3)
if (nrow(res$pks) > 0L) {
  # Pick well-separated top peaks so AUC labels never overlap
  chosen <- integer(0)
  for (i in seq_len(nrow(res$pks))) {
    pi <- res$pks$peak_index[i]
    if (length(chosen) == 0L || all(abs(pi - res$pks$peak_index[chosen]) >= 35L)) {
      chosen <- c(chosen, i)
    }
    if (length(chosen) >= 3L) break
  }
  top_pks <- res$pks[chosen]
  pidx <- pmin(pmax(as.integer(round(top_pks$peak_index)) + 1L, 1L), length(px))
  points(px[pidx], y_cor[pidx], pch = 19, col = "#f59e0b", cex = 1.25)
  text(px[pidx], y_cor[pidx], labels = sprintf("AUC=%.0f", top_pks$auc),
       pos = 3, cex = 0.78, col = "#b45309", font = 2)
}
grid(col = "#e2e8f0")
grDevices::dev.off()

# ---------------------------------------------------------------------------
# Figure 2: Composable Homography (3x3 matrix) -> Warp -> Dumb Circle Snap -> Map Back
# ---------------------------------------------------------------------------
quad <- data.table(x = c(42, 232, 26, 248), y = c(32, 46, 174, 162))
H <- fia_homography_from_quad(quad, out_w = 140L, out_h = 140L)

# Synthesize a crisp tilted perspective target with a bright circular pad inside the quad
H_inv <- solve(H)
raw_mat <- matrix(30, nrow = 200, ncol = 270)
for (yy in 0:199) {
  for (xx in 0:269) {
    denom <- H_inv[3, 1] * xx + H_inv[3, 2] * yy + H_inv[3, 3]
    u <- (H_inv[1, 1] * xx + H_inv[1, 2] * yy + H_inv[1, 3]) / denom
    v <- (H_inv[2, 1] * xx + H_inv[2, 2] * yy + H_inv[2, 3]) / denom
    if (u >= 0 && u <= 139 && v >= 0 && v <= 139) {
      val <- 78
      if (u < 6 || u > 133 || v < 6 || v > 133) val <- 115
      r2 <- (u - 70)^2 + (v - 70)^2
      if (r2 <= 38^2) val <- 228
      raw_mat[yy + 1L, xx + 1L] <- val
    }
  }
}
raw_persp <- as_fia_image(raw_mat)
warped <- fia_apply_homography(raw_persp, H)
snapped <- fia_snap_circle(warped, center = c(72, 68), radius = 15, outward = TRUE, polarity = "start_light")
contour_raw <- fia_apply_homography(snapped$contour_img, H)

fig_homog <- file.path(work_dir, "fig_homog.png")
grDevices::png(fig_homog, width = 1450, height = 560, res = 170, bg = "#ffffff")
par(mfrow = c(1, 3), mar = c(2.6, 2.6, 2.2, 0.7), mgp = c(1.8, 0.55, 0), family = "sans")
plot(fia_view(raw_persp, zlim = c(0, 255), main = "1. Raw Image + Quad") +
       fia_layer_quad(quad, color = "#38bdf8", lwd = 2.2))
plot(fia_view(warped, zlim = c(0, 255), main = "2. Rectified + Dumb Snap") +
       fia_layer_blob(snapped, color = "#22c55e", lwd = 2.2))
plot(fia_view(raw_persp, zlim = c(0, 255), main = "3. Mapped Back via H") +
       fia_layer_quad(quad, color = "#38bdf8", lwd = 1.6))
polygon(contour_raw$x, contour_raw$y, border = "#facc15", lwd = 2.4)
grDevices::dev.off()

# ---------------------------------------------------------------------------
# Figure 3, 4, 5 & 6: Real headless-Chrome screenshots of fia_view_tools(wf),
# fia_inspect(res), fia_get_user_roi(type = "snap"), and fia_get_user_files()
# ---------------------------------------------------------------------------
message("[rfia tutorial] 2/4 Capturing real screenshots of HTML5 viewers & interactive UIs...")

vt_html <- fia_view_tools(header = "signal", wf = wf, open = FALSE)
# Pre-select fia_baseline_als in the screenshot copy so the drill-down card is rich & relevant
vt_txt <- paste(readLines(vt_html, warn = FALSE), collapse = "\n")
vt_txt <- sub("selectedTool: null,", 'selectedTool: "fia_baseline_als",', vt_txt, fixed = TRUE)
vt_html2 <- file.path(work_dir, "view_tools_shot.html")
writeLines(vt_txt, vt_html2, useBytes = TRUE)

fig_view_tools <- file.path(work_dir, "shot_view_tools.png")
run_chrome(c(
  "--headless=new", "--disable-gpu", "--no-sandbox",
  "--window-size=1220,760", "--force-device-scale-factor=2",
  "--virtual-time-budget=2000",
  paste0("--screenshot=", fig_view_tools),
  paste0("file://", vt_html2)
))

ins_html <- fia_inspect(res, open = FALSE)
ins_txt <- paste(readLines(ins_html, warn = FALSE), collapse = "\n")
ins_html2 <- file.path(work_dir, "inspect_shot.html")
writeLines(ins_txt, ins_html2, useBytes = TRUE)

fig_inspect <- file.path(work_dir, "shot_inspect.png")
run_chrome(c(
  "--headless=new", "--disable-gpu", "--no-sandbox",
  "--window-size=1220,740", "--force-device-scale-factor=2",
  "--virtual-time-budget=2500",
  paste0("--screenshot=", fig_inspect),
  paste0("file://", ins_html2)
))

# Figure 5: Real screenshot of fia_get_user_roi() in Live C++ Snap Mode!
sc_snap <- rfia:::.fia_exec_snap_request(img, list(
  mode = "circle", channel = "g",
  guess = list(kind = "circle", x = 127, y = 163, rx = 0),
  params = list(polarity = "start_light", outward = TRUE, max_radius = 65, grad_sigma = 1.2)
))
sc_snap$snap$r_call <- gsub("([(=,])\\s+", "\\1 ", gsub("\\(\\s+", "(", sc_snap$snap$r_call, perl = TRUE), perl = TRUE)
sc_snap$snap$r_call <- gsub("=\\s+", "= ", sc_snap$snap$r_call, perl = TRUE)
snap_item <- c(sc_snap$roi, list(id = 1L, label = "well_roi", color = "#22c55e", snap = sc_snap$snap))
roi_ed_data <- list(
  token = "demo",
  name = "well_roi",
  sample_id = "S1",
  types = as.list(c("snap.blob", "snap.circle", "snap.edge", "snap.corridor", "snap.quad", "polygon")),
  multi = FALSE,
  allow_empty = FALSE,
  prompt = "Click inside a cell to snap live -> tweak knobs or Copy R Call",
  images = rfia:::.serialize_image_entry("image", img, max_dim = 1024L),
  channels = as.list(rfia:::.fia_snap_channel_list(img)),
  snap_defaults = rfia:::.parse_snap_defaults(list(polarity = "start_light", max_radius = 65, grad_sigma = 1.2), "g"),
  snap_opts_schemas = rfia:::.fia_get_snap_opts_schemas(),
  overlays = list(),
  initial_items = list(snap_item)
)
roi_html_str <- rfia:::.render_user_roi_html(roi_ed_data, title = "rfia ROI: well_roi (S1)")
roi_html_path <- file.path(work_dir, "user_roi_snap_shot.html")
writeLines(roi_html_str, roi_html_path, useBytes = TRUE)

fig_user_roi <- file.path(work_dir, "shot_user_roi_snap.png")
run_chrome(c(
  "--headless=new", "--disable-gpu", "--no-sandbox",
  "--window-size=1220,760", "--force-device-scale-factor=2",
  "--virtual-time-budget=2500",
  paste0("--screenshot=", fig_user_roi),
  paste0("file://", roi_html_path)
))

# Figure 6: Real screenshot of fia_get_user_files() Interactive File Organizer!
demo_files_dir <- file.path(work_dir, "exp1_images")
dir.create(file.path(demo_files_dir, "day1"), recursive = TRUE)
dir.create(file.path(demo_files_dir, "day2"), recursive = TRUE)
demo_rel_files <- c(
  "day1/Jaz *pump* Standard_10ng_img2.png",
  "day1/Jaz *pump* Standard_10ng_img10.png",
  "day1/Auto &standard& 5ng_img1.tif",
  "day1/Auto &standard& 25ng_img2.tif",
  "day2/hand ^sample^ 100ng_img3.png",
  "day2/hand_Standard_50ng_img1.png",
  "day2/unknown_misc_img1.png"
)
for (rf in demo_rel_files) file.copy(sample_png, file.path(demo_files_dir, rf))

uf_payload <- list(
  dir = demo_files_dir,
  grp = list(
    list(name = "method", rule = "hand|auto|pump:lowercase"),
    list(name = "type",   rule = "standard|!standard:lowercase"),
    list(name = "conc",   rule = "(\\d+)ng:num"),
    list(name = "day",    rule = ":folder")
  ),
  filters = "png, tif",
  include = "",
  exclude = "_preview:lowercase",
  replace = list(list(from = " ", to = ""), list(from = "Jaz", to = "Jazz")),
  delete = "*&^%",
  recursive = TRUE,
  match_on = "filename",
  drop_unmatched = FALSE,
  natural_sort = TRUE,
  sort = TRUE,
  sample_id = TRUE
)
uf_prev <- rfia:::.fia_preview_user_files(uf_payload)
# Clean display paths in the screenshot preview so it looks tidy instead of /private/var/folders/...
demo_norm <- normalizePath(demo_files_dir, winslash = "/", mustWork = FALSE)
uf_prev$dir <- "~/Experiments/exp1_images"
uf_prev$parent_dir <- "~/Experiments"
uf_prev$r_call <- sub(demo_norm, "data/exp1_images", sub(demo_files_dir, "data/exp1_images", uf_prev$r_call, fixed = TRUE), fixed = TRUE)
for (ri in seq_along(uf_prev$rows)) {
  nc <- length(uf_prev$rows[[ri]]$cells)
  p_txt <- sub(demo_norm, "data/exp1_images", uf_prev$rows[[ri]]$cells[[nc]], fixed = TRUE)
  uf_prev$rows[[ri]]$cells[[nc]] <- sub(demo_files_dir, "data/exp1_images", p_txt, fixed = TRUE)
}
uf_init <- c(list(token = "demo", name = "exp1_files", excluded_paths = list()), uf_payload)
uf_init$dir <- "~/Experiments/exp1_images"
uf_html_str <- rfia:::.render_user_files_html(uf_init, title = "rfia Files: exp1_files")
# Inject static preview response shim for headless file:// screenshot rendering
prev_json <- gsub("</", "<\\/", as.character(jsonlite::toJSON(uf_prev, auto_unbox = TRUE, null = "null")), fixed = TRUE)
fetch_shim <- paste0(
  "<script>\nconst __MOCK_PREV = ", prev_json, ";\n",
  "window.fetch = async (url) => ({ json: async () => __MOCK_PREV });\n</script>\n<script>"
)
uf_html_str <- sub("<script>", fetch_shim, uf_html_str, fixed = TRUE)
uf_html_path <- file.path(work_dir, "user_files_shot.html")
writeLines(uf_html_str, uf_html_path, useBytes = TRUE)

fig_user_files <- file.path(work_dir, "shot_user_files.png")
run_chrome(c(
  "--headless=new", "--disable-gpu", "--no-sandbox",
  "--window-size=1220,720", "--force-device-scale-factor=2",
  "--virtual-time-budget=2000",
  paste0("--screenshot=", fig_user_files),
  paste0("file://", uf_html_path)
))

fia_release(img, res, raw_persp, warped)
unlink(c(vt_html, ins_html))

# ---------------------------------------------------------------------------
# Compose Publication-Grade HTML5 -> PDF Document
# ---------------------------------------------------------------------------
message("[rfia tutorial] 3/4 Composing HTML5 tutorial document...")

img_seg_uri   <- b64_img(fig_seg)
img_sig_uri   <- b64_img(fig_sig)
img_homog_uri <- b64_img(fig_homog)
img_vt_uri    <- b64_img(fig_view_tools)
img_ins_uri   <- b64_img(fig_inspect)
img_roi_uri   <- b64_img(fig_user_roi)
img_files_uri <- b64_img(fig_user_files)

build_date <- format(Sys.Date(), "%B %Y")

html_doc <- paste0(
'<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="utf-8" />
<title>rfia User Guide &amp; Interactive Workflow Tutorial</title>
<style>
  @page {
    size: letter;
    margin: 0.62in 0.62in 0.68in 0.62in;
    @bottom-left {
      content: "rfia — FastImageAnalysis for R";
      font-family: -apple-system, BlinkMacSystemFont, "Segoe UI", Roboto, sans-serif;
      font-size: 8.5pt;
      color: #64748b;
    }
    @bottom-right {
      content: "Page " counter(page) " of " counter(pages);
      font-family: -apple-system, BlinkMacSystemFont, "Segoe UI", Roboto, sans-serif;
      font-size: 8.5pt;
      color: #64748b;
    }
  }
  @page :first {
    margin: 0.42in 0.58in 0.46in 0.58in;
    @bottom-left { content: none; }
    @bottom-right { content: none; }
  }

  * { box-sizing: border-box; }
  body {
    font-family: -apple-system, BlinkMacSystemFont, "Segoe UI", Roboto, Helvetica, Arial, sans-serif;
    font-size: 9.8pt;
    line-height: 1.48;
    color: #1e293b;
    margin: 0;
    padding: 0;
  }

  /* Cover Banner */
  .cover {
    background: linear-gradient(135deg, #0f172a 0%, #1e293b 62%, #0c4a6e 100%);
    color: #f8fafc;
    border-radius: 10px;
    padding: 14px 20px 12px 20px;
    margin-bottom: 9px;
  }
  .cover-eyebrow {
    font-size: 7.8pt; font-weight: 700; letter-spacing: 1.1px; text-transform: uppercase;
    color: #38bdf8; margin-bottom: 3px;
  }
  .cover h1 {
    margin: 0 0 4px 0; font-size: 19pt; line-height: 1.12; letter-spacing: -0.3px; color: #ffffff;
  }
  .cover p.subtitle {
    margin: 0 0 8px 0; font-size: 9.2pt; color: #cbd5e1; max-width: 96%;
  }
  .cover-pills { display: flex; flex-wrap: wrap; gap: 5px; }
  .cover-pill {
    font-size: 7.8pt; font-weight: 600; padding: 2px 8px; border-radius: 99px;
    background: rgba(56, 189, 248, 0.16); border: 1px solid rgba(56, 189, 248, 0.35); color: #e0f2fe;
  }

  /* Table of Contents */
  .toc {
    background: #f8fafc; border: 1px solid #cbd5e1; border-radius: 9px;
    padding: 8px 13px; margin-bottom: 8px;
  }
  .toc h2 {
    margin: 0 0 5px 0; font-size: 10pt; color: #0f172a; border: none; padding: 0;
    text-transform: uppercase; letter-spacing: 0.6px;
  }
  .toc-grid {
    display: grid; grid-template-columns: 1fr 1fr; gap: 2px 16px;
  }
  .toc a {
    display: flex; align-items: baseline; gap: 7px; text-decoration: none;
    color: #0f172a; padding: 1.8px 5px; border-radius: 5px; font-size: 8.6pt;
    border-bottom: 1px dotted #e2e8f0;
  }
  .toc a .tnum {
    font-weight: 800; color: #0284c7; font-family: ui-monospace, Menlo, monospace; font-size: 8.4pt; min-width: 17px;
  }
  .toc a .tdesc { color: #64748b; font-size: 7.8pt; display: block; margin-top: 0.5px; }

  /* Headings & Sections */
  h2 {
    font-size: 13.2pt; color: #0f172a; margin: 12px 0 6px 0; padding-bottom: 3px;
    border-bottom: 2px solid #0284c7; page-break-after: avoid; break-after: avoid;
  }
  h2 .sec-num {
    color: #0284c7; font-family: ui-monospace, Menlo, monospace; margin-right: 6px;
  }
  h3 {
    font-size: 10.4pt; color: #0f172a; margin: 10px 0 4px 0;
    page-break-after: avoid; break-after: avoid;
  }
  p { margin: 0 0 6px 0; }
  ul, ol { margin: 3px 0 8px 0; padding-left: 18px; }
  li { margin-bottom: 2.5px; }
  .page-break { page-break-before: always; break-before: page; }

  /* Code & Inline */
  code {
    font-family: ui-monospace, SFMono-Regular, Menlo, Monaco, Consolas, monospace;
    font-size: 8.4pt; background: #f1f5f9; color: #0f172a;
    padding: 0.5px 3.5px; border-radius: 3.5px; border: 1px solid #e2e8f0;
  }
  pre {
    background: #0f172a; color: #e2e8f0; border-radius: 7px;
    padding: 7px 10px; margin: 5px 0 8px 0; overflow-x: hidden;
    white-space: pre-wrap; word-break: break-word;
    font-family: ui-monospace, SFMono-Regular, Menlo, Monaco, Consolas, monospace;
    font-size: 7.7pt; line-height: 1.35; border: 1px solid #1e293b;
    page-break-inside: avoid; break-inside: avoid;
  }
  pre code { background: none; border: none; color: inherit; padding: 0; font-size: inherit; }
  .cm { color: #64748b; }
  .kw { color: #38bdf8; font-weight: 600; }
  .st { color: #86efac; }
  .fn { color: #fde68a; }

  /* Callouts */
  .callout {
    border-radius: 7px; padding: 7px 11px; margin: 6px 0 8px 0; font-size: 8.8pt;
    page-break-inside: avoid; break-inside: avoid;
  }
  .callout.tip  { background: #f0f9ff; border-left: 4px solid #0284c7; color: #0c4a6e; }
  .callout.note { background: #f0fdf4; border-left: 4px solid #16a34a; color: #14532d; }
  .callout.warn { background: #fffbeb; border-left: 4px solid #d97706; color: #78350f; }
  .callout strong.ctitle { display: block; margin-bottom: 2px; font-size: 9.3pt; }

  /* Tables */
  table.data {
    width: 100%; border-collapse: collapse; margin: 6px 0 11px 0; font-size: 8.7pt;
    page-break-inside: avoid; break-inside: avoid;
  }
  table.data th {
    background: #f1f5f9; color: #0f172a; text-align: left; font-weight: 700;
    padding: 4.5px 7px; border-bottom: 2px solid #cbd5e1; font-size: 8.2pt;
  }
  table.data td {
    padding: 4px 7px; border-bottom: 1px solid #e2e8f0; vertical-align: top;
  }
  table.data tr:nth-child(even) td { background: #fafafa; }

  /* Figures & Two-Column Layouts */
  .fig-grid {
    display: grid; grid-template-columns: 1fr 1fr; gap: 10px; margin: 8px 0 10px 0;
    page-break-inside: avoid; break-inside: avoid;
  }
  .fig-box {
    border: 1px solid #cbd5e1; border-radius: 8px; padding: 6px; background: #ffffff;
    text-align: center; page-break-inside: avoid; break-inside: avoid; margin: 6px 0 10px 0;
  }
  .fig-box.dark { background: #0b1120; border-color: #1e293b; padding: 6px; }
  .fig-box img { width: 100%; height: auto; border-radius: 5px; display: block; }
  .fig-box.compact { margin: 5px 0 4px 0; padding: 5px; }
  .fig-box.compact img { max-height: 4.10in; width: auto; max-width: 100%; margin: 0 auto; }
  table.data.cheat td { padding: 3px 6px; font-size: 8.2pt; line-height: 1.32; }
  table.data.cheat th { padding: 3.5px 6px; font-size: 8.0pt; }
  .fig-cap {
    font-size: 8.2pt; color: #475569; margin-top: 5px; text-align: left; padding: 0 3px;
  }
  .fig-box.dark .fig-cap { color: #cbd5e1; }

  /* Illustrated RStudio Autocomplete Mockup Panels */
  .ide-grid {
    display: grid; grid-template-columns: 1fr 1fr; gap: 10px; margin: 8px 0 10px 0;
    page-break-inside: avoid; break-inside: avoid;
  }
  .ide-card {
    background: #0f172a; border: 1px solid #334155; border-radius: 8px;
    overflow: hidden; font-family: ui-monospace, Menlo, monospace; font-size: 8.1pt;
    color: #e2e8f0;
  }
  .ide-bar {
    background: #1e293b; padding: 4px 9px; font-size: 7.7pt; color: #94a3b8;
    border-bottom: 1px solid #334155; display: flex; justify-content: space-between;
    font-family: -apple-system, BlinkMacSystemFont, sans-serif; font-weight: 600;
  }
  .ide-body { padding: 8px 10px; position: relative; min-height: 122px; }
  .ide-line { white-space: pre-wrap; line-height: 1.5; }
  .ide-cursor { display: inline-block; width: 1.5px; height: 11px; background: #38bdf8; vertical-align: middle; }
  .popup {
    margin-top: 5px; background: #1e293b; border: 1px solid #38bdf8; border-radius: 5px;
    box-shadow: 0 6px 16px rgba(0,0,0,0.45); overflow: hidden; max-width: 96%;
  }
  .pop-row {
    padding: 2.5px 7px; display: flex; justify-content: space-between; gap: 8px; font-size: 7.8pt;
  }
  .pop-row.sel { background: #0284c7; color: #ffffff; font-weight: 700; }
  .pop-type { color: #94a3b8; font-size: 7.2pt; }
  .pop-row.sel .pop-type { color: #e0f2fe; }
  .kbd {
    display: inline-block; padding: 1px 5px; font-size: 7.8pt; font-weight: 700;
    background: #e2e8f0; color: #0f172a; border: 1px solid #94a3b8; border-radius: 4px;
    font-family: -apple-system, BlinkMacSystemFont, sans-serif;
  }
</style>
</head>
<body>

<!-- ==================== COVER & TOC ==================== -->
<div class="cover">
  <div class="cover-eyebrow">SalusDiscovery &bull; C-Library-FastImageAnalysis &bull; ', build_date, '</div>
  <h1><code>rfia</code> Tutorial &amp; Workflow Guide</h1>
  <p class="subtitle">Zero-copy C++17 image analysis from R: composable DAG workflows, live RStudio type-aware autocompletion, interactive HTML5 viewers, <code>data.table</code> batch pipelines, and bounded C++ memory management.</p>
  <div class="cover-pills">
    <span class="cover-pill">145 Auto-Wrapped &amp; Custom Tools</span>
    <span class="cover-pill">(0, 0) Upper-Left +x / +y</span>
    <span class="cover-pill">Live wf$ &amp; wf$. Autocompletion</span>
    <span class="cover-pill">Live Snap ROI &amp; File Picker UIs</span>
    <span class="cover-pill">4-Layer Memory Safety</span>
  </div>
</div>

<div class="toc">
  <h2>Table of Contents</h2>
  <div class="toc-grid">
    <a href="#sec1"><span class="tnum">01</span><span><strong>Installation &amp; Updating Tools</strong><span class="tdesc">GitHub install, build = FALSE, fia_update_tools()</span></span></a>
    <a href="#sec2"><span class="tnum">02</span><span><strong>Coordinates &amp; 5 Data Currencies</strong><span class="tdesc">(0,0) upper-left, ColumnarTable &amp; name&lt;type&gt;</span></span></a>
    <a href="#sec3"><span class="tnum">03</span><span><strong>Branching DAG Workflows</strong><span class="tdesc">fia_workflow() + fia_step(), caching &amp; live plots</span></span></a>
    <a href="#sec4"><span class="tnum">04</span><span><strong>Cmd+Enter Live Autocompletion &amp; Wiring</strong><span class="tdesc">wf$, wf$., wf$.vec$, wf$.for$, fia_view_tools()</span></span></a>
    <a href="#sec5"><span class="tnum">05</span><span><strong>Viewing, Live Tuning &amp; Stacked Overlays</strong><span class="tdesc">fia_view(), fia_inspect() live Shift+Enter &amp; overlays</span></span></a>
    <a href="#sec6"><span class="tnum">06</span><span><strong>Region Features &amp; Homography Pipelines</strong><span class="tdesc">fia_features(), 3&times;3 matrices &amp; dumb snap tools</span></span></a>
    <a href="#sec7"><span class="tnum">07</span><span><strong>Interactive ROI &amp; Live C++ Snap Tuner</strong><span class="tdesc">fia_get_user_roi(), type = &quot;snap&quot;, Copy R Call &amp; cache</span></span></a>
    <a href="#sec8"><span class="tnum">08</span><span><strong>Folder Organizer &amp; Interactive File Picker</strong><span class="tdesc">fia_image_table(), grp shorthand &amp; fia_get_user_files()</span></span></a>
    <a href="#sec9"><span class="tnum">09</span><span><strong>data.table Batch Analysis</strong><span class="tdesc">fia_run_dt(), unquoted keep = .(...), := &amp; tables</span></span></a>
    <a href="#sec10"><span class="tnum">10</span><span><strong>Disk Storage &amp; Memory Management</strong><span class="tdesc">Auto PNG/32-bit TIFF, folder tree &amp; 4 safeguards</span></span></a>
    <a href="#sec11"><span class="tnum">11</span><span><strong>Quick-Reference Cheat Sheet</strong><span class="tdesc">1-page lookup table of essential rfia functions</span></span></a>
  </div>
</div>

<div class="callout tip">
  <strong class="ctitle">Open This Tutorial or Full Help Anytime in RStudio</strong>
  Run <code>fia_tutorial()</code> to reopen this PDF in your default PDF viewer, <code>?rfia</code> for the built-in package overview, <code>fia_view_tools()</code> for the interactive HTML5 tool browser, or <code>?fia_&lt;tool&gt;</code> for auto-generated C++ help on any of the 145 tools.
</div>

<!-- ==================== SECTION 1 ==================== -->
<h2 id="sec1"><span class="sec-num">01</span>Installation, Prerequisites &amp; Staying Up to Date</h2>
<p><code>rfia</code> compiles directly against the sibling C++17 <code>tools/</code> and <code>computers/</code> directories in <code>C-Library-FastImageAnalysis</code>. During installation, its <code>configure</code> script automatically scans all C++ headers, generates Rcpp wrappers, builds <code>tools_catalog.json</code>, and populates every <code>?fia_*</code> help page straight from C++ comments&mdash;requiring zero manual C++ bookkeeping.</p>

<ul>
  <li><strong>Prerequisites:</strong> R &ge; 4.2, a C++17 compiler (<strong>macOS:</strong> <code>xcode-select --install</code>; <strong>Windows:</strong> Rtools43/44; <strong>Linux:</strong> <code>g++</code>/<code>clang++</code>), and <strong>Python 3</strong>. R packages <code>Rcpp</code>, <code>data.table</code>, and <code>jsonlite</code> install automatically.</li>
</ul>

<pre><code><span class="cm"># Install or update to the latest main branch from GitHub (ALWAYS pass build = FALSE):</span>
remotes::install_github(
  <span class="st">"SalusDiscovery/C-Library-FastImageAnalysis"</span>,
  subdir = <span class="st">"bindings/r"</span>,
  build  = FALSE,   <span class="cm"># keeps sibling C++ tools/ and computers/ sources intact</span>
  force  = TRUE     <span class="cm"># guarantees a fresh rebuild even if DESCRIPTION Version is unchanged</span>
)</code></pre>

<div class="callout note">
  <strong class="ctitle">Zero-Bookkeeping Refresh After C++ Updates</strong>
  <code>library(rfia)</code> checks C++ header timestamps in &lt; 1 ms on load and notifies you if newer C++ changes exist. Refresh with one command from any R session: <code>rfia::fia_update_tools()</code> (or click <strong>Build &rarr; Install</strong> inside <code>bindings/r/rfia.Rproj</code>). It auto-detects local checkouts or pulls from GitHub, regenerates wrappers + help pages, compiles, and cleanly restarts RStudio.
</div>

<!-- ==================== SECTION 2 ==================== -->
<h2 id="sec2" class="page-break"><span class="sec-num">02</span>Coordinate System &amp; The 5 Data Currencies</h2>

<h3>One Physical Coordinate System (Zero 90&deg; Rotation Confusion)</h3>
<p>Every C++ primitive, R wrapper, ROI, contour, and viewer in <code>rfia</code> uses a single explicit coordinate convention so you never have to translate between <code>row/col</code> and transposed <code>EBImage</code> arrays:</p>

<div class="fig-box" style="padding:10px 12px;">
  <svg viewBox="0 0 680 155" width="100%" style="max-height:145px;">
    <rect x="0" y="0" width="680" height="155" rx="6" fill="#f8fafc"/>
    <!-- Left pixel grid diagram -->
    <g transform="translate(26, 22)">
      <rect x="0" y="0" width="150" height="105" fill="#0f172a" rx="4"/>
      <!-- grid lines -->
      <g stroke="#334155" stroke-width="0.8">
        <line x1="30" y1="0" x2="30" y2="105"/><line x1="60" y1="0" x2="60" y2="105"/>
        <line x1="90" y1="0" x2="90" y2="105"/><line x1="120" y1="0" x2="120" y2="105"/>
        <line x1="0" y1="35" x2="150" y2="35"/><line x1="0" y1="70" x2="150" y2="70"/>
      </g>
      <!-- pixel center dot at (0,0) -->
      <circle cx="15" cy="17.5" r="4" fill="#38bdf8"/>
      <text x="23" y="21" fill="#e0f2fe" font-size="9.5" font-family="ui-monospace, Menlo, monospace" font-weight="700">(0, 0)</text>
      <!-- ROI vertex at (3, 1) pixel center -->
      <circle cx="105" cy="52.5" r="4.5" fill="#facc15"/>
      <text x="64" y="67" fill="#fef08a" font-size="8.8" font-family="ui-monospace, Menlo, monospace">pixel center (x, y)</text>
      <!-- +x arrow -->
      <line x1="0" y1="-8" x2="142" y2="-8" stroke="#0284c7" stroke-width="2"/>
      <polygon points="142,-12 150,-8 142,-4" fill="#0284c7"/>
      <text x="55" y="-12" fill="#0284c7" font-size="9.5" font-weight="700">+x (0 .. width - 1)</text>
      <!-- +y arrow -->
      <line x1="-10" y1="0" x2="-10" y2="97" stroke="#16a34a" stroke-width="2"/>
      <polygon points="-14,97 -10,105 -6,97" fill="#16a34a"/>
      <text x="-15" y="60" fill="#16a34a" font-size="9.5" font-weight="700" transform="rotate(-90 -15 60)">+y (down)</text>
    </g>
    <!-- Right explanatory bullets -->
    <g transform="translate(215, 22)" font-family="-apple-system, BlinkMacSystemFont, sans-serif" fill="#1e293b">
      <text x="0" y="14" font-size="11" font-weight="700" fill="#0f172a">Consistent Everywhere in rfia:</text>
      <text x="0" y="34" font-size="9.5">&bull; Origin <tspan font-family="ui-monospace, Menlo, monospace" font-weight="700" fill="#0284c7">(0, 0)</tspan> is the upper-left pixel; <tspan font-weight="700">+x</tspan> moves right, <tspan font-weight="700">+y</tspan> moves down.</text>
      <text x="0" y="53" font-size="9.5">&bull; All points, rects, contours, and ROIs use explicit <tspan font-family="ui-monospace, Menlo, monospace">x</tspan> and <tspan font-family="ui-monospace, Menlo, monospace">y</tspan> coordinates.</text>
      <text x="0" y="72" font-size="9.5">&bull; ROI vertices render at <tspan font-weight="700">pixel centers (+0.5, +0.5)</tspan> in both <tspan font-family="ui-monospace, Menlo, monospace">fia_view()</tspan> and <tspan font-family="ui-monospace, Menlo, monospace">fia_inspect()</tspan>.</text>
      <text x="0" y="91" font-size="9.5">&bull; <tspan font-family="ui-monospace, Menlo, monospace">as_fia_image()</tspan> and <tspan font-family="ui-monospace, Menlo, monospace">as_ebimage()</tspan> handle R matrix <tspan font-family="ui-monospace, Menlo, monospace">[row=y, col=x]</tspan></text>
      <text x="8" y="106" font-size="9.5">vs. EBImage <tspan font-family="ui-monospace, Menlo, monospace">[x, y, c]</tspan> automatically&mdash;never rotated 90&deg;.</text>
    </g>
  </svg>
</div>

<h3>The 5 Primary Data Currencies &amp; Uniform <code>name&lt;type&gt;</code> Grammar</h3>
<p>Every signature in <code>fia_list_tools()</code>, <code>fia_view_tools()</code>, and <code>fia_tool_info()</code> uses copy-pasteable R-native <code>name&lt;type&gt;</code> notation with zero C++ struct names exposed:</p>

<table class="data">
  <thead>
    <tr><th style="width:16%">Currency</th><th style="width:28%">Signature Notation</th><th style="width:56%">R Representation &amp; Usage Notes</th></tr>
  </thead>
  <tbody>
    <tr>
      <td><strong>1. Images</strong></td>
      <td><code>fia_image</code><br/><code>fia_image(1ch)</code></td>
      <td>Named list of 1+ single-channel C++ <code>XPtr</code> handles (<code>"m"</code> for mono; <code>c("r","g","b")</code> auto-split during C++ PNG read; custom stacks via <code>fia_combine()</code>). Metadata lives in <code>fia_meta(img)</code>. 1-channel images pass directly to C++ tools without <code>$m</code>.</td>
    </tr>
    <tr>
      <td><strong>2. Masks &amp; Labels</strong></td>
      <td><code>fia_mask</code><br/><code>fia_labels</code></td>
      <td>C++-resident binary <code>0/1</code> masks (<code>MaskU8</code>) and 32-bit signed integer Label Images (<code>LabelImageI32</code>: <code>0 = background</code>, <code>1..N = ROI IDs</code>).</td>
    </tr>
    <tr>
      <td><strong>3. Vector ROIs</strong></td>
      <td><code>fia_roi</code><br/><code>fia_roi_set</code></td>
      <td>Points, lines, polylines, polygons, rects, circles, and ellipses. Convert seamlessly both ways via <code>fia_labels_to_rois()</code> and <code>fia_rois_to_labels()</code>.</td>
    </tr>
    <tr>
      <td><strong>4. Tables, Matrices &amp; Vectors</strong></td>
      <td><code>dt(x&lt;num&gt;, y&lt;num&gt;)</code><br/><code>matrix(3x3)&lt;num&gt;</code><br/><code>vec&lt;num&gt;</code>, <code>c(x,y)&lt;num&gt;</code></td>
      <td>Every multi-row output (features, peaks, contours, ridges) is a typed <code>data.table</code>. Homographies are plain R <code>3&times;3</code> matrices (base R <code>solve(H)</code> works directly!). Fixed points/rects accept plain R vectors like <code>c(20, 85)</code>.</td>
    </tr>
    <tr>
      <td><strong>5. JSON Maps &amp; Lists</strong></td>
      <td><code>json(...)</code><br/><code>opts&lt;json = NULL&gt;</code><br/><code>list(...)</code></td>
      <td><code>json</code> denotes pure atomic/vector key-value maps (accepting named R <code>list(...)</code>, JSON strings, or <code>fia_opts()</code>). <code>list(...)</code> denotes heterogeneous containers holding images, tables, or ROIs.</td>
    </tr>
  </tbody>
</table>

<!-- ==================== SECTION 3 ==================== -->
<h2 id="sec3" class="page-break"><span class="sec-num">03</span>Building Branching Workflows (<code>fia_workflow() + fia_step()</code>)</h2>
<p>Instead of rigid linear pipes, <code>rfia</code> workflows are <strong>named, environment-scoped DAGs</strong>. Any step can read <code>input</code>, any earlier step by bare name (e.g., <code>g</code>, <code>blur</code>, <code>labels</code>), any sub-output via <code>$</code> (e.g., <code>prof$signal</code>, <code>als$corrected</code>), or execute arbitrary R/<code>data.table</code> logic between C++ calls:</p>

<pre><code>library(rfia); library(data.table)

feats &lt;- fia_features() +
  fia_feat_shape(c(<span class="st">"area"</span>, <span class="st">"perimeter"</span>, <span class="st">"centroid_x"</span>, <span class="st">"centroid_y"</span>, <span class="st">"circularity"</span>, <span class="st">"solidity"</span>)) +
  fia_feat_intensity(c(<span class="st">"mean"</span>, <span class="st">"sd"</span>, <span class="st">"median"</span>, <span class="st">"mad"</span>, <span class="st">"q10"</span>, <span class="st">"q90"</span>)) +
  fia_feat_moments()

wf &lt;- fia_workflow(<span class="st">"object_pipeline"</span>) +
  fia_step(<span class="st">"g"</span>,       input$g) +
  fia_step(<span class="st">"blur"</span>,    fia_gaussian_blur_2d(g, sigma_x = 1.2)) +
  fia_step(<span class="st">"thresh"</span>,  fia_compute_otsu_threshold(blur) * 0.90) +       <span class="cm"># mid-workflow R math!</span>
  fia_step(<span class="st">"raw_msk"</span>, fia_threshold_mask(blur, thresh)) +
  fia_step(<span class="st">"nobord"</span>,  fia_clear_border_mask(raw_msk)) +
  fia_step(<span class="st">"opened"</span>,  fia_morph_open_mask(nobord, radius = 2L, shape = <span class="st">"disk"</span>)) +
  fia_step(<span class="st">"closed"</span>,  fia_morph_close_mask(opened, radius = 3L, shape = <span class="st">"disk"</span>)) +
  fia_step(<span class="st">"mask"</span>,    fia_fill_holes_mask(closed)) +
  fia_step(<span class="st">"labels"</span>,  fia_watershed_distance_labels(mask, min_peak_distance = 12L, min_peak_height = 5)) +
  fia_step(<span class="st">"tbl"</span>,     fia_measure_regions(input, labels, features = feats)) +
  fia_step(<span class="st">"keep_id"</span>, tbl[area &gt;= 150 &amp; circularity &gt;= 0.65]$label_id) + <span class="cm"># R filter</span>
  fia_step(<span class="st">"good"</span>,    fia_filter_labels(labels, keep_id, relabel = TRUE)) +
  fia_step(<span class="st">"rois"</span>,    fia_labels_to_rois(good)) +
  fia_step(<span class="st">"prof"</span>,    fia_extract_line_profile(g, c(20, 85), c(280, 85), band_width = 12)) +
  fia_step(<span class="st">"als"</span>,     fia_baseline_als(prof$signal, lambda = 1e4, p = 0.002)) +
  fia_step(<span class="st">"pks"</span>,     fia_find_peaks_window_auc(als$corrected, win_width = 21L))

img &lt;- fia_read_image(fia_example_image(<span class="st">"cells"</span>))
res &lt;- fia_run(wf, img)

<span class="cm"># Immutable edit + cached incremental re-run (upstream steps 1..14 reused instantly!)</span>
wf2  &lt;- wf + fia_replace(<span class="st">"als"</span>, fia_baseline_als(prof$signal, lambda = 5e4, p = 0.005))
res2 &lt;- fia_run(wf2, prev_run = res)</code></pre>

<div class="fig-grid">
  <div class="fig-box" style="margin:0;">
    <img src="', img_seg_uri, '" alt="Segmentation and pixel-center ROI overlays" />
    <div class="fig-cap"><strong>Figure 1a:</strong> Real output on <code>fia_example_image("cells")</code> &mdash; watershed labels, yellow pixel-center ROIs, and cyan 1D profile line.</div>
  </div>
  <div class="fig-box" style="margin:0;">
    <img src="', img_sig_uri, '" alt="1D line profile, ALS baseline, and peak AUC" />
    <div class="fig-cap"><strong>Figure 1b:</strong> Branching signal sub-pipeline &mdash; <code>prof$signal</code>, O(N) pentadiagonal <code>als$baseline</code>, and Warrick window AUC peaks.</div>
  </div>
</div>

<!-- ==================== SECTION 4 ==================== -->
<h2 id="sec4" class="page-break"><span class="sec-num">04</span>The <code>Cmd+Enter</code> Live Autocompletion &amp; Wiring Loop</h2>
<p>Building a <code>wf</code> object with <code>fia_workflow() + fia_step()</code> runs <strong>zero image processing (~1&ndash;2 ms)</strong>&mdash;it simply records each step&rsquo;s expression and statically looks up its return currency and <code>$fields</code> from the in-memory tool catalog. Pressing <span class="kbd">Cmd+Enter</span> (or <span class="kbd">Ctrl+Enter</span>) after adding a step immediately puts the full workflow type graph into memory to power native RStudio Tab-completion:</p>

<div class="ide-grid">
  <!-- Panel 1: wf$ and wf$prof$ -->
  <div class="ide-card">
    <div class="ide-bar"><span>1. Direct Step &amp; $field Completion</span><span>wf$ &rarr; wf$prof$</span></div>
    <div class="ide-body">
      <div class="ide-line"><span class="cm"># After Cmd+Enter on wf &lt;- ...</span></div>
      <div class="ide-line">fia_step(<span class="st">"als"</span>, fia_baseline_als(<span class="kw">wf$prof$</span><span class="ide-cursor"></span></div>
      <div class="popup">
        <div class="pop-row sel"><span>signal</span><span class="pop-type">vec&lt;num&gt;</span></div>
        <div class="pop-row"><span>x</span><span class="pop-type">vec&lt;num&gt;</span></div>
        <div class="pop-row"><span>y</span><span class="pop-type">vec&lt;num&gt;</span></div>
        <div class="pop-row"><span>band_samples</span><span class="pop-type">int</span></div>
      </div>
    </div>
  </div>

  <!-- Panel 2: wf$. -->
  <div class="ide-card">
    <div class="ide-bar"><span>2. Type-Filter Menu (Dot Prefix)</span><span>wf$. &lt;Tab&gt;</span></div>
    <div class="ide-body">
      <div class="ide-line"><span class="cm"># Type wf$. then press Tab:</span></div>
      <div class="ide-line">fia_step(<span class="st">"als"</span>, fia_baseline_als(<span class="kw">wf$.</span><span class="ide-cursor"></span></div>
      <div class="popup">
        <div class="pop-row sel"><span>.for</span><span class="pop-type">filter by tool &amp; param</span></div>
        <div class="pop-row"><span>.next</span><span class="pop-type">compatible next tools</span></div>
        <div class="pop-row"><span>.img / .mask / .labels</span><span class="pop-type">active currencies</span></div>
        <div class="pop-row"><span>.vec / .json / .num</span><span class="pop-type">active currencies</span></div>
      </div>
    </div>
  </div>

  <!-- Panel 3: wf$.vec$prof$ -->
  <div class="ide-card">
    <div class="ide-bar"><span>3. Currency-Filtered Completion</span><span>wf$.vec$prof$ &lt;Tab&gt;</span></div>
    <div class="ide-body">
      <div class="ide-line"><span class="cm"># Only vec&lt;num&gt; steps (prof, als) &amp; fields:</span></div>
      <div class="ide-line">fia_baseline_als(<span class="kw">wf$.vec$prof$</span><span class="ide-cursor"></span></div>
      <div class="popup">
        <div class="pop-row sel"><span>signal</span><span class="pop-type">vec&lt;num&gt;</span></div>
        <div class="pop-row"><span>x</span><span class="pop-type">vec&lt;num&gt;</span></div>
        <div class="pop-row"><span>y</span><span class="pop-type">vec&lt;num&gt;  (band_samples hidden!)</span></div>
      </div>
    </div>
  </div>

  <!-- Panel 4: wf$.for$tool$param$ -->
  <div class="ide-card">
    <div class="ide-bar"><span>4. Tool &amp; Param-Specific Wiring</span><span>wf$.for$...$x$ &lt;Tab&gt;</span></div>
    <div class="ide-body">
      <div class="ide-line"><span class="cm"># Exact matches for parameter x&lt;vec&lt;num&gt;&gt;:</span></div>
      <div class="ide-line"><span class="kw">wf$.for$fia_baseline_als$x$prof$</span><span class="ide-cursor"></span></div>
      <div class="popup">
        <div class="pop-row sel"><span>signal</span><span class="pop-type">strips to prof$signal!</span></div>
        <div class="pop-row"><span>x</span><span class="pop-type">strips to prof$x!</span></div>
        <div class="pop-row"><span>y</span><span class="pop-type">strips to prof$y!</span></div>
      </div>
    </div>
  </div>
</div>

<div class="callout note">
  <strong class="ctitle">Everything You Tab-Complete Executes Directly (Zero Manual Cleanup)</strong>
  Inside <code>fia_step()</code> and <code>fia_run_dt(keep = .(...))</code>, <code>rfia</code> automatically strips <code>wf$</code>, <code>wf$.&lt;currency&gt;$</code>, and <code>wf$.for$&lt;tool&gt;$&lt;param&gt;$</code> prefixes. So <code>wf$input$g</code>, <code>wf$.img$g</code>, <code>wf$.vec$prof$signal</code>, and <code>wf$.for$fia_baseline_als$x$prof$signal</code> all run identically to <code>input$g</code> / <code>g</code> / <code>prof$signal</code>! Nested C++ structs (like <code>wf$corr$left$p0_img</code>) Tab-complete multi-level too.
</div>

<h3 class="page-break">Interactive HTML5 Tool Browser (<code>fia_view_tools()</code>) &amp; Console Wiring Helpers</h3>
<p>Pair live Tab-completion with <code>fia_view_tools(wf = wf)</code> (non-blocking HTML5 Viewer pane), <code>fia_get_params(wf, tool)</code> (console wiring card + copyable <code>fia_step()</code>), <code>fia_get_next(x)</code> (polymorphic downstream tool finder), and <code>fia_opts(tool)</code> (validated, Tab-completable JSON options):</p>

<pre><code>fia_view_tools(wf = wf)                   <span class="cm"># HTML5 browser with clickable compatible wf outputs per param!</span>
fia_get_params(wf, fia_baseline_als)      <span class="cm"># Console wiring card (bind p &lt;- ... for p$x$&lt;Tab&gt;)</span>
fia_get_next(fia_extract_line_profile)    <span class="cm"># All tools accepting $signal&lt;vec&lt;num&gt;&gt; (add view = TRUE for HTML5)</span>
cfg &lt;- fia_opts(fia_snap_blob_from_seed)  <span class="cm"># Pre-filled options list; Tab-complete with cfg$&lt;Tab&gt;</span></code></pre>

<div class="fig-box dark">
  <img src="', img_vt_uri, '" alt="Real screenshot of fia_view_tools(wf = wf)" />
  <div class="fig-cap"><strong>Figure 2:</strong> Real capture of <code>fia_view_tools(header = "signal", wf = wf)</code> &mdash; top filter bar, workflow output strip, drill-down wiring card with clickable compatible <code>wf</code> output chips, live Copy <code>fia_step()</code>, and <code>&rarr; Next</code> chaining buttons.</div>
</div>

<!-- ==================== SECTION 5 ==================== -->
<h2 id="sec5" class="page-break"><span class="sec-num">05</span>Viewing &amp; Inspecting Results in RStudio</h2>

<h3>Static Plots Pane: <code>fia_view() + fia_layer_*()</code></h3>
<p>Use <code>fia_view()</code> for crisp 1:1 aspect-ratio plots with exact <code>(0, 0)</code> upper-left axes, nearest-neighbor pixels, contrast stretching (<code>zlim = "auto" | "range" | "0_255" | c(lo, hi)</code>), <code>gamma</code>, and <code>palette</code> (<code>"gray"</code>, <code>"viridis"</code>, <code>"magma"</code>, <code>"turbo"</code>, <code>"red"</code>, <code>"green"</code>, <code>"blue"</code>). Layer overlays with <code>+</code>: <code>fia_layer_labels()</code>, <code>fia_layer_mask()</code>, <code>fia_layer_rois()</code>, <code>fia_layer_blob()</code>, <code>fia_layer_quad()</code>, <code>fia_layer_edge()</code>, <code>fia_layer_corridor()</code>, <code>fia_layer_fiducial()</code>, <code>fia_layer_line()</code>, and <code>fia_layer_rect()</code>.</p>

<h3>Non-Blocking HTML5 Viewer, Live Tuning &amp; Stacked Overlays: <code>fia_inspect()</code></h3>
<p><code>fia_inspect()</code> opens by default in RStudio&rsquo;s roomy, non-blocking internal pop-up window (<code>viewer = "window"</code>, never launching Chrome/Firefox) across three levels:</p>
<ol>
  <li><strong>Single image or composed <code>fia_view()</code>:</strong> Live Min/Max/Gamma sliders, intensity histogram, Auto 1&ndash;99% / Full / 0&ndash;255 presets, 7 colormaps, scroll-wheel zoom, drag pan, and live <code>(x, y, raw_value)</code> HUD.</li>
  <li><strong>Live workflow tuner (<code>fia_inspect(wf, img)</code> or <code>fia_inspect(res)</code>):</strong> Step Indexer (<code>0: input</code> &rarr; step N), Datatype Tabs, <strong>stacked cross-step overlays</strong> (overlay any workflow ROIs, binary masks, and auto-colored Glasbey label images onto <code>0: input</code> via compact cascading dropdowns with <code>...</code> Color / Opacity / Label-ID controls), AND interactive widgets for every user-supplied parameter with highlighted <strong>Run (Shift+Enter)</strong> to re-run ONLY affected downstream steps! Retrieve tuned objects anytime via <code>fia_inspect_workflow()</code> / <code>fia_inspect_result()</code>.</li>
  <li><strong>N-dimensional <code>data.table</code> (<code>fia_inspect(exp_dt)</code>):</strong> Auto-generated <strong>dimension dropdown filters</strong> (e.g., <code>method</code>, <code>type</code>, <code>sample_id</code>), row stepper, and toggleable adjacent ROI/overlay columns.</li>
</ol>

<div class="fig-box dark">
  <img src="', img_ins_uri, '" alt="Real screenshot of fia_inspect(res)" />
  <div class="fig-cap"><strong>Figure 3:</strong> Real capture of <code>fia_inspect(res)</code> &mdash; step indexer pills, dedicated step-call bar, datatype tabs, channel selector, display window histogram &amp; sliders, crisp pixel zoom, and live coordinate HUD.</div>
</div>

<!-- ==================== SECTION 6 ==================== -->
<h2 id="sec6" class="page-break"><span class="sec-num">06</span>Region Features &amp; Composable Homography Pipelines</h2>

<h3>Composable Parallel Region Measurement (<code>fia_features()</code>)</h3>
<p>Combine shape, multi-channel intensity, geometric moments, and custom R pixel functions with <code>+</code>. C++17 <code>std::thread</code> parallelism is built directly into <code>fia_measure_regions(..., threads = 4)</code>:</p>
<pre><code>feats &lt;- fia_features() +
  fia_feat_shape(c(<span class="st">"area"</span>, <span class="st">"perimeter"</span>, <span class="st">"centroid_x"</span>, <span class="st">"centroid_y"</span>, <span class="st">"circularity"</span>, <span class="st">"solidity"</span>)) +
  fia_feat_intensity(c(<span class="st">"mean"</span>, <span class="st">"sd"</span>, <span class="st">"median"</span>, <span class="st">"mad"</span>, <span class="st">"q10"</span>, <span class="st">"q90"</span>)) +
  fia_feat_moments() +
  fia_feat_custom(<span class="st">"iqr"</span>, function(px) diff(quantile(px, c(0.25, 0.75))))

tbl &lt;- fia_measure_regions(img, labels, features = feats, threads = 4L)</code></pre>

<h3>Pure Image-Space Snap Tools &amp; Matrix Homographies</h3>
<p>Snap tools (<code>fia_snap_blob_from_seed()</code>, <code>fia_snap_circle()</code>, <code>fia_snap_single_edge()</code>, <code>fia_snap_corridor_edges()</code>, <code>fia_snap_quad_edges()</code>) operate purely in pixel space with only <strong>4&ndash;5 physical knobs</strong> (<code>polarity</code>, <code>outward</code>, <code>max_radius</code>, <code>handle_spacing</code>, <code>grad_sigma</code>) and automatic intensity normalization across <code>[0..1]</code>, 8-bit, and 16-bit images. For tilted/perspective targets, compute a plain <code>3&times;3</code> homography matrix once and compose with polymorphic <code>fia_apply_homography()</code>:</p>

<pre><code><span class="cm"># 1. Compute 3x3 homography once from 4 quad corners [TL, TR, BL, BR]</span>
quad &lt;- data.table(x = c(42, 232, 26, 248), y = c(32, 46, 174, 162))
H &lt;- fia_homography_from_quad(quad, out_w = 140L, out_h = 140L)  <span class="cm"># plain R 3x3 matrix; solve(H) works!</span>

<span class="cm"># 2. Warp image (or mask / labels / ROIs) into clean rectified space, snap, then map contour back!</span>
warped      &lt;- fia_apply_homography(raw_img, H)
snapped     &lt;- fia_snap_circle(warped, center = c(72, 68), radius = 15, polarity = <span class="st">"start_light"</span>)
contour_raw &lt;- fia_apply_homography(snapped$contour_img, H)      <span class="cm"># maps rectified dt(x,y) -&gt; raw image!</span></code></pre>

<div class="fig-box">
  <img src="', img_homog_uri, '" alt="Homography warp, dumb snap, and map back" />
  <div class="fig-cap"><strong>Figure 4:</strong> Real 3-stage perspective pipeline &mdash; (1) raw tilted target with 4-corner quad, (2) rectified image with scale-invariant <code>fia_snap_circle()</code>, (3) snapped boundary mapped back onto raw coordinates via <code>fia_apply_homography(snapped$contour_img, H)</code>.</div>
</div>

<!-- ==================== SECTION 7 (NEW: fia_get_user_roi & Live Snap) ==================== -->
<h2 id="sec7" class="page-break"><span class="sec-num">07</span>Interactive ROI Creation &amp; Live C++ Snap Tuner (<code>fia_get_user_roi()</code>)</h2>
<p style="margin-bottom:4px;">Drop <code>fia_get_user_roi()</code> into any <code>fia_workflow()</code> or <code>data.table</code> batch to draw, edit, or <strong>C++-snap</strong> vector ROIs inside RStudio&rsquo;s internal window (reusing <code>fia_inspect()</code>&rsquo;s histogram &amp; Display Window controls). Prompts <strong>only</strong> when no ROI exists yet for <code>(sample_id, name)</code> or <code>force = TRUE</code>; re-runs load <code>&lt;roi_dir&gt;/&lt;sample_id&gt;/&lt;name&gt;.roi.json</code> automatically with <strong>zero popups</strong>.</p>

<pre style="margin:4px 0 5px 0;"><code><span class="cm"># 1. Explore all 11 C++ snap tools live (or lock to one: "snap.circle", "snap.corridor", "snap.rect"):</span>
r &lt;- fia_get_user_roi(fia_example_image(<span class="st">"cells"</span>), name = <span class="st">"well_roi"</span>, type = <span class="st">"snap"</span>,
                      polarity = <span class="st">"start_light"</span>, max_radius = 65, grad_sigma = 1.2, snap_channel = <span class="st">"g"</span>)
attr(r, <span class="st">"snap"</span>)$r_call       <span class="cm"># exact reproducible fia_snap_*() call for zero-UI automation!</span>

<span class="cm"># 2. Inside a data.table batch workflow (auto-caches per sample_id; force = TRUE edits handles):</span>
wf_roi &lt;- fia_workflow(<span class="st">"guided_snap"</span>) +
  fia_step(<span class="st">"roi"</span>,   fia_get_user_roi(input, <span class="st">"well"</span>, type = <span class="st">"snap.circle"</span>, polarity = <span class="st">"start_light"</span>)) +
  fia_step(<span class="st">"stats"</span>, fia_measure_regions(input, roi))</code></pre>

<ul style="margin:2px 0 5px 0; font-size:9.0pt;">
  <li><strong>All 11 Snap Tools + Manual Shapes:</strong> <code>type = "snap"</code> gives 5 compact pills (<strong>Snap Blob</strong> <code>Seed|Circle|Box|Contour</code>, <strong>Snap Circle</strong>, <strong>Snap Edge</strong>, <strong>Snap Corridor</strong>, <strong>Snap Quad</strong> <code>Free Quad|Parallelogram|Rectangle</code>); specific types lock the toolbar; mixes cleanly with manual shapes (<code>"polygon"</code>, <code>"rect"</code>, <code>"quad"</code>, <code>"line"</code>, <code>"point"</code>, <code>multi = TRUE</code>).</li>
  <li><strong>Live C++ Feedback &amp; Automation:</strong> Click/drag a guess &rarr; snaps in ~2&ndash;4 ms with search guides; drag cyan guess handles, click <strong>Redefine Guess</strong>, or tweak knobs / <strong>Advanced opts&lt;json&gt;</strong> live, then click <strong>Copy R Call</strong>!</li>
</ul>

<div class="fig-box dark compact">
  <img src="', img_roi_uri, '" alt="Real screenshot of fia_get_user_roi() in Live Snap Mode" />
  <div class="fig-cap"><strong>Figure 5:</strong> Real capture of <code>fia_get_user_roi(..., type = "snap")</code> &mdash; live C++ <code>fia_snap_circle()</code> boundary (emerald), draggable cyan guess handle &amp; <code>max_radius</code> ring, diagnostics (<code>r=24.77px, rmse=0.196, inliers=100%</code>), Copy R Call, and shared Display Window.</div>
</div>

<!-- ==================== SECTION 8 (NEW: fia_image_table & fia_get_user_files) ==================== -->
<h2 id="sec8" class="page-break"><span class="sec-num">08</span>Image Folder Organizer &amp; File Picker (<code>fia_image_table()</code> / <code>fia_get_user_files()</code>)</h2>
<p style="margin-bottom:4px;">Turn messy folders into filtered, grouped, and naturally sorted <code>data.table</code>s ready for <code>fia_run_dt()</code> and <code>fia_inspect()</code>. Rows sort in the <strong>exact order of <code>grp</code></strong> (preserving <code>|</code> keyword order, numeric <code>:num</code>/<code>:int</code> order, and <code>img2</code> &lt; <code>img10</code> tie-breaking). <code>fia_get_user_files()</code> opens the interactive folder browser <strong>only</strong> if <code>name</code> isn&rsquo;t already in your workspace or cached in <code>rfia_files/</code> (unless <code>force = TRUE</code>):</p>

<pre style="margin:4px 0 5px 0;"><code>exp1_files &lt;- fia_get_user_files(
  name = <span class="st">"exp1_files"</span>, dir = <span class="st">"data/exp1_images"</span>,
  grp  = list(method = <span class="st">"hand|auto|pump:lowercase"</span>,       <span class="cm"># sorts hand -&gt; auto -&gt; pump!</span>
              type   = <span class="st">"standard|!standard:lowercase"</span>,   <span class="cm"># negation or !standard=&gt;sample</span>
              conc   = <span class="st">"(\\d+)ng:num"</span>, day = <span class="st">":folder"</span>), <span class="cm"># regex :num + parent folder</span>
  replace = list(<span class="st">" "</span> = <span class="st">""</span>, Jaz = <span class="st">"Jazz"</span>), delete = <span class="st">"*&amp;^%"</span>,
  filters = c(<span class="st">"png"</span>, <span class="st">"tif"</span>), exclude = <span class="st">"_preview:lowercase"</span>
)</code></pre>

<table class="data cheat" style="margin:3px 0 5px 0;">
  <thead>
    <tr><th style="width:26%"><code>grp</code> Shorthand</th><th style="width:37%">Example</th><th style="width:37%">Effect</th></tr>
  </thead>
  <tbody>
    <tr><td><code>a|b|c</code>, <code>!kw</code>, <code>=&gt;</code></td><td><code>"standard|!standard=&gt;sample:lowercase"</code></td><td>First match wins; negation/relabel; sorts in exact <code>|</code> order.</td></tr>
    <tr><td><code>(...)</code> &amp; <code>:num</code>/<code>:int</code></td><td><code>"(\\d+\\.?\\d*)ng:num"</code>, <code>"rep(\\d+):int"</code></td><td>Extracts Group 1 and coerces to numeric/integer.</td></tr>
    <tr><td>Stackable <code>:flags</code></td><td><code>:word</code>, <code>:path</code>, <code>:folder</code>, <code>:factor</code>, <code>:desc</code>, <code>:drop</code></td><td>Token boundary, path/folder match, factor, descending, drop NAs.</td></tr>
  </tbody>
</table>

<div class="fig-box dark compact">
  <img src="', img_files_uri, '" alt="Real screenshot of fia_get_user_files()" />
  <div class="fig-cap"><strong>Figure 6:</strong> Real capture of <code>fia_get_user_files("exp1_files", ...)</code> &mdash; native <strong>Browse...</strong> picker + subfolder chips, reorderable (&#9650;/&#9660;) <code>grp</code> rules, live <code>replace</code>/<code>delete</code>/<code>filters</code>, amber <code>NA</code> highlights, row checkboxes, thumbnail peek, and <strong>Copy R Call</strong>.</div>
</div>

<!-- ==================== SECTION 9 ==================== -->
<h2 id="sec9" class="page-break"><span class="sec-num">09</span>Native <code>data.table</code> Batch Analysis (<code>fia_run_dt()</code>)</h2>
<p><code>fia_run_dt()</code> runs any <code>fia_workflow</code> inside a <code>data.table</code> <code>by = .(...)</code> group, cleanly packaging images, masks, tables, vectors, and lists into typed columns while <strong>immediately freeing all unkept C++ handles</strong> on every group iteration:</p>

<pre><code>exp_dt &lt;- data.table(
  sample_id = c(<span class="st">"S1"</span>, <span class="st">"S2"</span>),
  condition = c(<span class="st">"ctrl"</span>, <span class="st">"drug"</span>),
  z_depth   = c(1L, 2L),
  img_path  = c(fia_example_image(<span class="st">"cells"</span>), fia_example_image(<span class="st">"cells"</span>))
)

<span class="cm"># (a) Unquoted keep = .(...): unnamed multi-field results like `als` auto-unpack into columns!</span>
<span class="cm">#     -&gt; g, prof.signal, als.baseline, als.corrected, als.smoothed, als.weights, als.iterations</span>
dt_unpacked &lt;- exp_dt[, fia_run_dt(wf, img_path, keep = .(g, prof$signal, als)),
                      by = .(sample_id, condition, z_depth)]

<span class="cm"># (b) Named items stay packaged as 1 column (`alsObject = als`):</span>
<span class="cm">#     -&gt; g, myprof, alsObject (list&lt;fia_result&gt;)</span>
dt_packaged &lt;- exp_dt[, fia_run_dt(wf, img_path, keep = .(g = g, myprof = prof$signal, alsObject = als)),
                      by = .(sample_id, condition, z_depth)]

<span class="cm"># (c) In-place multi-column := assignment + interactive n-D viewer:</span>
dt_cols &lt;- copy(exp_dt)
dt_cols[, c(<span class="st">"thresh"</span>, <span class="st">"tbl"</span>, <span class="st">"filteredImg"</span>, <span class="st">"rois"</span>) :=
          fia_run_dt(wf, img_path, keep = .(thresh, tbl, blur, rois)),
        by = .(sample_id, condition, z_depth)]
fia_inspect(dt_cols, image_col = <span class="st">"filteredImg"</span>, overlay_col = <span class="st">"rois"</span>)

<span class="cm"># (d) Unpack one region-feature table across all groups (1 row per detected object):</span>
feat_dt &lt;- exp_dt[, fia_run(wf, img_path, keep = <span class="st">"tbl"</span>)$tbl,
                  by = .(sample_id, condition, z_depth)]

<span class="cm"># (e) Convenience wrapper for disk-backed full runs + 3-level step viewer:</span>
exp_dt &lt;- fia_run_table(wf, exp_dt, input_col = <span class="st">"img_path"</span>, out_col = <span class="st">"run"</span>,
                        extract = c(<span class="st">"tbl"</span>, <span class="st">"rois"</span>), id_col = <span class="st">"sample_id"</span>,
                        storage = <span class="st">"disk"</span>, out_dir = file.path(getwd(), <span class="st">"rfia_out"</span>), preview = TRUE)
fia_inspect(exp_dt)</code></pre>

<div class="callout tip">
  <strong class="ctitle">Inspect Column Types Including Non-Atomic List-Columns</strong>
  Run <code>fia_schema(dt_cols)</code> on any <code>data.table</code> to see both atomic column types (<code>num</code>, <code>int</code>, <code>chr</code>) and inner object types of list-columns (<code>list&lt;fia_image(1ch)&gt;</code>, <code>list&lt;data.table&gt;</code>, <code>list&lt;fia_roi_set&gt;</code>).
</div>

<!-- ==================== SECTION 10 ==================== -->
<h2 id="sec10" class="page-break"><span class="sec-num">10</span>Disk Storage, Folder Layout &amp; C++ Memory Safety</h2>

<h3>Lossless Image Formats &amp; Three Storage Modes</h3>
<ul>
  <li><strong><code>.png</code>:</strong> Lossless 8-bit PNG (RGB/RGBA for multi-channel <code>fia_image</code>, 0/255 for <code>fia_mask</code>, Glasbey-colorized transparent-background RGBA for <code>fia_labels</code> preview).</li>
  <li><strong><code>.tif</code> / <code>.tiff</code>:</strong> Zero-dependency uncompressed baseline TIFF (5&ndash;10&times; faster than PNG, opens natively in ImageJ/Fiji) storing <strong>bit-exact 32-bit IEEE floats</strong> (<code>fia_image</code>) and <strong>32-bit signed integers</strong> (<code>fia_labels</code>).</li>
</ul>

<table class="data">
  <thead>
    <tr><th style="width:24%">Operating Mode</th><th style="width:36%">Arguments</th><th style="width:40%">Behavior</th></tr>
  </thead>
  <tbody>
    <tr>
      <td><strong>All in Memory</strong> <em>(Default)</em></td>
      <td><code>storage = "memory", keep = "all"</code></td>
      <td>Fast interactive development; every step remains live on the C++ heap.</td>
    </tr>
    <tr>
      <td><strong>RAM-Efficient Disk</strong></td>
      <td><code>storage = "disk", out_dir = ..., preview = TRUE</code></td>
      <td>Writes image/mask/label steps to disk, frees C++ RAM immediately, keeps lightweight <code>fia_file_ref</code> handles (auto-reloaded by <code>fia_load()</code> / <code>fia_inspect()</code>).</td>
    </tr>
    <tr>
      <td><strong>Selective Save / Keep</strong></td>
      <td><code>save = c("mask","labels"), keep = "results"</code></td>
      <td>Saves only chosen artifacts; retains only named outputs or tables/ROIs/JSON; frees all other C++ handles immediately.</td>
    </tr>
  </tbody>
</table>

<pre><code><span class="cm"># Organized output folder written by storage = "disk" + preview = TRUE:</span>
&lt;out_dir&gt;/
├── workflow.json                 <span class="cm"># Recorded steps, expressions &amp; scalar parameters</span>
└── S1/                           <span class="cm"># One subfolder per sample_id / row</span>
    ├── 00_input.png              <span class="cm"># Input image</span>
    ├── 01_g.tif                  <span class="cm"># Exact lossless 32-bit float image (format = "auto")</span>
    ├── 01_g_preview.png          <span class="cm"># Contrast-stretched Finder/Explorer preview</span>
    ├── 08_mask.png               <span class="cm"># Lossless 0/255 binary mask</span>
    ├── 09_labels.tif             <span class="cm"># Exact 32-bit int LabelImage (ImageJ/Fiji compatible)</span>
    └── 09_labels_preview.png     <span class="cm"># Colorized transparent-background PNG preview</span></code></pre>

<h3>4 Built-In C++ Heap Memory Safeguards</h3>
<p>Because an R External Pointer (<code>XPtr</code>) looks like ~56 bytes to R&rsquo;s garbage collector even when owning a multi-megabyte C++ pixel buffer, <code>rfia</code> protects your session with four layers:</p>
<ol>
  <li><strong>Live Byte Counter + Adaptive Auto-GC Watermark:</strong> Every C++ buffer tracks its exact size atomically. Crossing the soft limit (default <strong>256 MB</strong>; tune with <code>fia_mem_limit(512)</code>) automatically runs <code>gc(FALSE)</code> with hysteresis so naive <code>for</code> loops stay bounded without thrashing.</li>
  <li><strong>Real-Time Telemetry:</strong> Call <code>fia_mem_stats()</code> anytime for <code>live_handles</code>, <code>live_mb</code>, <code>watermark_mb</code>, <code>auto_gc_runs</code>, and <code>by_class</code>.</li>
  <li><strong>Deterministic Immediate Freeing:</strong> Call <code>fia_release(img, res)</code> on any handle, list, or run result to free C++ RAM immediately (reusing a released handle raises a clean R error), or wrap loop bodies in <code>fia_with_scope({ ... })</code>.</li>
  <li><strong>Zero-Leak Batch Execution:</strong> <code>fia_run(..., keep = "results")</code>, <code>storage = "disk"</code>, <code>fia_run_dt()</code>, <code>fia_run_batch()</code>, and <code>fia_run_table()</code> deterministically release dropped intermediates on every iteration.</li>
</ol>

<div class="callout warn">
  <strong class="ctitle">Best Practice: Persisting &amp; Parallelizing Across Files</strong>
  Never save live <code>XPtr</code> handles via <code>saveRDS()</code> (they become null in a new R session)&mdash;save via <code>fia_write_image()</code> or <code>storage = "disk"</code> (<code>fia_file_ref</code> objects serialize safely with <code>saveRDS()</code>). For multi-core speed across many files, pass file paths (not live <code>XPtr</code>s) to <code>fia_run_batch(..., workers = 4)</code>.
</div>

<!-- ==================== SECTION 11 ==================== -->
<h2 id="sec11" class="page-break"><span class="sec-num">11</span>Quick-Reference Cheat Sheet</h2>

<table class="data cheat">
  <thead>
    <tr><th style="width:20%">Category</th><th style="width:36%">Function / Syntax</th><th style="width:44%">Purpose</th></tr>
  </thead>
  <tbody>
    <tr>
      <td><strong>Discovery &amp; Help</strong></td>
      <td><code>fia_view_tools(wf = NULL)</code><br/><code>fia_list_tools(type, header, accepts)</code><br/><code>fia_tool_info(tool)</code> / <code>fia_tutorial()</code></td>
      <td>Interactive HTML5 Viewer browser (with optional <code>wf</code> wiring), console catalog table, single-tool wiring card, or reopen this PDF tutorial.</td>
    </tr>
    <tr>
      <td><strong>Autocompletion &amp; Wiring</strong></td>
      <td><code>wf$&lt;Tab&gt;</code>, <code>wf$step$&lt;Tab&gt;</code><br/><code>wf$.&lt;Tab&gt;</code>, <code>wf$.vec$</code>, <code>wf$.for$</code><br/><code>fia_get_params(wf, tool)</code><br/><code>fia_get_next(x, view = FALSE)</code><br/><code>fia_opts(tool, ...)</code></td>
      <td>Step &amp; nested <code>$field</code> completion; currency/param-filtered live completion (auto-stripped at runtime); console param matcher; downstream tool finder; validated JSON options with <code>cfg$&lt;Tab&gt;</code>.</td>
    </tr>
    <tr>
      <td><strong>Image I/O &amp; Currencies</strong></td>
      <td><code>fia_read_image(path)</code><br/><code>fia_write_image(x, path)</code><br/><code>fia_combine(...)</code> / <code>fia_meta(img)</code><br/><code>as_fia_image()</code> / <code>as_ebimage()</code><br/><code>fia_example_image("cells"|"lfa")</code></td>
      <td>Direct C++ PNG/TIFF reader (auto-splits color PNGs into <code>$r/$g/$b</code>) &amp; writer; stack channels; inspect metadata; convert R/EBImage arrays; bundled sample images.</td>
    </tr>
    <tr>
      <td><strong>Workflows &amp; Batching</strong></td>
      <td><code>fia_workflow() + fia_step()</code><br/><code>fia_replace()</code> / <code>fia_insert_after()</code> / <code>fia_drop()</code><br/><code>fia_run(wf, input, prev_run = ...)</code><br/><code>fia_run_dt(wf, ..., keep = .(...))</code><br/><code>fia_run_table()</code> / <code>fia_run_batch()</code></td>
      <td>Compose branching DAG pipelines, edit immutably with cached re-runs, execute natively inside <code>data.table</code> groups with unquoted <code>keep</code>, or run multi-worker batches.</td>
    </tr>
    <tr>
      <td><strong>Regions &amp; Homographies</strong></td>
      <td><code>fia_features() + fia_feat_*()</code><br/><code>fia_measure_regions(img, labels, feats)</code><br/><code>fia_labels_to_rois()</code> / <code>fia_rois_to_labels()</code><br/><code>fia_homography_from_quad(quad)</code><br/><code>fia_apply_homography(x, H)</code></td>
      <td>Parallel shape/intensity/moment/custom region feature tables; bidirectional ROI&harr;Label conversion; plain <code>3&times;3</code> homography matrices and polymorphic warping/mapping.</td>
    </tr>
    <tr>
      <td><strong>Files &amp; Interactive ROIs</strong></td>
      <td><code>fia_image_table(dir, grp, ...)</code><br/><code>fia_get_user_files(name, dir, grp, ...)</code><br/><code>fia_get_user_roi(img, name, type = "snap", ...)</code><br/><code>fia_write_roi()</code> / <code>fia_read_roi()</code></td>
      <td>Organize folders into grouped, naturally sorted <code>data.table</code>s (or via cached RStudio folder browser); draw or live C++-snap vector ROIs with per-sample JSON caching &amp; Copy R Call.</td>
    </tr>
    <tr>
      <td><strong>Viewers &amp; Live Tuning</strong></td>
      <td><code>fia_view(img) + fia_layer_*()</code><br/><code>fia_inspect(wf, img)</code> / <code>fia_inspect(res)</code><br/><code>fia_inspect_workflow()</code> / <code>fia_inspect_result()</code></td>
      <td>Static 1:1 Plots-pane renderer with pixel-center overlays; non-blocking HTML5 inspector with stacked ROI/Mask/Label overlays &amp; live <code>Shift+Enter</code> parameter tuning.</td>
    </tr>
    <tr>
      <td><strong>Memory &amp; Updates</strong></td>
      <td><code>fia_mem_stats()</code> / <code>fia_mem_limit(mb)</code><br/><code>fia_release(...)</code> / <code>fia_with_scope({})</code><br/><code>fia_update_tools()</code></td>
      <td>Inspect live C++ heap MB, tune auto-GC watermark, free handles immediately, or rebuild &amp; auto-wrap updated C++ tools in one command.</td>
    </tr>
  </tbody>
</table>

</body>
</html>'
)

tut_html <- file.path(work_dir, "rfia_tutorial.html")
writeLines(html_doc, tut_html, useBytes = TRUE)

message("[rfia tutorial] 4/4 Rendering PDF via headless Chrome -> ", out_pdf)
run_chrome(c(
  "--headless=new", "--disable-gpu", "--no-sandbox",
  "--print-to-pdf-no-header",
  "--no-pdf-header-footer",
  paste0("--print-to-pdf=", out_pdf),
  paste0("file://", tut_html)
))

if (!file.exists(out_pdf) || file.info(out_pdf)$size < 10000) {
  stop("Failed to generate valid PDF at: ", out_pdf)
}
message(sprintf("[rfia tutorial] Done! Generated %s (%.1f KB)", out_pdf, file.info(out_pdf)$size / 1024))
