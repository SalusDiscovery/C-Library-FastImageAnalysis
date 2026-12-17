# ==============================================================================
# rfia RStudio Quick-Start & Self-Contained Test Script
# ==============================================================================
# Run line-by-line in RStudio (Cmd+Enter) or Source the whole file!
# Demonstrates:
#   1. Auto-discovered C++ tool catalog
#   2. Line-by-line C++-resident image processing + static fia_view() overlays
#   3. Composable DAG fia_workflow() + mid-workflow R math + cached fia_replace()
#   4. Binary morphology, LabelImageI32, Vector ROIs & parallel fia_features() -> data.table
#   5. Disk-backed saving (storage = "disk") & organized output directory inspection
#   6. N-dimensional data.table batch run (fia_run_table) + unified 3-level fia_inspect()
#   7. Memory monitoring & safeguards (fia_mem_stats, fia_with_scope, fia_release, auto-GC)
# ==============================================================================

library(rfia)
library(data.table)

cat("\n=== 1. Auto-Discovered C++ fia::tools Catalog ===\n")
tools_dt <- fia_list_tools()
cat(sprintf("Total auto-wrapped C++ tools available: %d\n", nrow(tools_dt)))
print(tools_dt[, .(count = .N), by = header])

# ------------------------------------------------------------------------------
# Prepare a test image (uses a real image from test_data/ if available,
# AND creates a crisp synthetic multi-object color PNG so every demo works anywhere!)
# ------------------------------------------------------------------------------
demo_dir <- file.path(getwd(), "rfia_quickstart_demo")
dir.create(demo_dir, showWarnings = FALSE, recursive = TRUE)
cat("\nDemo working directory:", demo_dir, "\n")

make_synthetic_png <- function(path, brightness_scale = 1.0, shift_x = 0) {
  w <- 240L; h <- 180L
  r <- matrix(18, nrow = h, ncol = w)
  g <- matrix(22, nrow = h, ncol = w)
  b <- matrix(26, nrow = h, ncol = w)

  # Helper to paint a disk with optional interior hole & channel intensities
  paint_disk <- function(cx, cy, rad, vr, vg, vb, hole_r = 0) {
    for (y in seq_len(h) - 1L) {
      for (x in seq_len(w) - 1L) {
        d2 <- (x - cx)^2 + (y - cy)^2
        if (d2 <= rad^2 && d2 >= hole_r^2) {
          r[y + 1L, x + 1L] <<- vr * brightness_scale
          g[y + 1L, x + 1L] <<- vg * brightness_scale
          b[y + 1L, x + 1L] <<- vb * brightness_scale
        }
      }
    }
  }

  # 1) Bright green-dominant ring with interior hole (tests fill_holes)
  paint_disk(60 + shift_x, 60, 22, vr = 90,  vg = 220, vb = 80,  hole_r = 7)
  # 2) Two touching red/yellow disks (tests watershed splitting!)
  paint_disk(145 + shift_x, 65, 18, vr = 230, vg = 190, vb = 60)
  paint_disk(174 + shift_x, 65, 18, vr = 210, vg = 175, vb = 70)
  # 3) Dim blue-ish circle (great for testing Min/Max sliders in fia_inspect!)
  paint_disk(105 + shift_x, 130, 20, vr = 45,  vg = 95,  vb = 195)
  # 4) Tiny 3x3 speckle noise (tests remove_small_objects)
  g[20:22, 200:202] <- 220
  # 5) Border-touching artifact (tests clear_border)
  g[1:14, 1:18] <- 210

  rgb_img <- fia_combine(r = as_fia_image(r), g = as_fia_image(g), b = as_fia_image(b))
  fia_write_image(rgb_img, path)
  fia_release(rgb_img)
  path
}

img_ctrl_1 <- make_synthetic_png(file.path(demo_dir, "ctrl_z1.png"), brightness_scale = 1.00, shift_x = 0)
img_ctrl_2 <- make_synthetic_png(file.path(demo_dir, "ctrl_z2.png"), brightness_scale = 0.85, shift_x = 4)
img_drug_1 <- make_synthetic_png(file.path(demo_dir, "drug_z1.png"), brightness_scale = 0.65, shift_x = -3)
img_drug_2 <- make_synthetic_png(file.path(demo_dir, "drug_z2.png"), brightness_scale = 0.50, shift_x = 2)

# ------------------------------------------------------------------------------
cat("\n=== 2. Line-by-Line Interactive Workflow (Data Stays in C++) ===\n")
# ------------------------------------------------------------------------------
img <- fia_read_image(img_ctrl_1)
print(img)                  # Unified fia_image [r, g, b], metadata in fia_meta(img)
print(fia_meta(img))

g    <- img$g               # 1-channel fia_image (zero copy, still in C++!)
blur <- g |> fia_gaussian_blur_2d(sigma_x = 1.0)
mask <- blur |>
  fia_threshold_mask(60) |>
  fia_fill_holes_mask() |>
  fia_clear_border_mask() |>
  fia_remove_small_objects_mask(min_area = 40L)

# Split the two touching disks via Euclidean distance transform + watershed!
labels <- fia_watershed_distance_labels(mask, min_peak_distance = 12L, min_peak_height = 5.0)
rois   <- fia_labels_to_rois(labels)
print(labels)
print(rois)

# Composable + feature specification -> parallel C++ measurement -> data.table!
feats <- fia_features() +
  fia_feat_shape(c("area", "perimeter", "centroid_x", "centroid_y", "circularity", "solidity")) +
  fia_feat_intensity(c("mean", "sd", "median", "q10", "q90")) +
  fia_feat_moments() +
  fia_feat_custom("iqr", function(px) diff(quantile(px, c(0.25, 0.75))))

# Passing multi-channel `img` automatically measures r_, g_, and b_ in one call!
dt_regions <- fia_measure_regions(img, labels, features = feats)
print(dt_regions[, .(label_id, area, circularity, r_mean, g_mean, b_mean, g_iqr)])

# Static Plots-pane view with + overlays (exact (0, 0) upper-left (x, y) coords)
v <- fia_view(img, main = "Static fia_view() + Label & ROI Overlays") +
  fia_layer_labels(labels, alpha = 0.30, show_ids = TRUE) +
  fia_layer_rois(rois, color = "#facc15", lwd = 2)

if (interactive()) {
  print(v)            # Plots pane
  fia_inspect(v)      # RStudio Viewer pane: try the Min/Max sliders, zoom/pan, and overlay toggles!
} else {
  html_v <- fia_inspect(v, open = FALSE)
  cat("Generated single-view HTML inspector:", html_v, "\n")
}

# ------------------------------------------------------------------------------
cat("\n=== 3. Composable DAG Workflow + Mid-Workflow R Math + Cached Re-Run ===\n")
# ------------------------------------------------------------------------------
wf <- fia_workflow("multi_object_demo") +
  fia_step("g",      input$g) +
  fia_step("blur",   fia_gaussian_blur_2d(g, sigma_x = 1.0)) +
  fia_step("thresh", fia_compute_otsu_threshold(blur) * 0.55) +  # Pure R math mid-workflow!
  fia_step("mask",   fia_threshold_mask(blur, thresh) |>
                       fia_fill_holes_mask() |>
                       fia_clear_border_mask() |>
                       fia_remove_small_objects_mask(min_area = 40L)) +
  fia_step("labels", fia_watershed_distance_labels(mask, min_peak_distance = 12L, min_peak_height = 5.0)) +
  fia_step("tbl",    fia_measure_regions(input, labels, features = feats)) +
  fia_step("rois",   fia_labels_to_rois(labels)) +
  fia_step("prof",   fia_extract_line_profile(g, p1 = c(10, 65), p2 = c(225, 65), band_width = 10)) +
  fia_step("als",    fia_baseline_als(prof$signal, lambda = 1e4, p = 0.002)) +
  fia_step("pks",    fia_find_peaks_window_auc(als$corrected, win_width = 15L))

print(wf)

res1 <- fia_run(wf, img)
print(res1)

# Swap ONLY the "als" step -> reuses g, blur, thresh, mask, labels, tbl, rois, prof from cache!
wf2  <- wf + fia_replace("als", fia_baseline_als(prof$signal, lambda = 5e4, p = 0.005))
res2 <- fia_run(wf2, prev_run = res1)
print(res2)

if (interactive()) {
  # Interactive step-by-step workflow inspector (Step 0: input -> Step 10: pks)
  fia_inspect(res1)
} else {
  html_wf <- fia_inspect(res1, open = FALSE)
  cat("Generated workflow HTML inspector:", html_wf, "\n")
}

# ------------------------------------------------------------------------------
cat("\n=== 4. Disk-Backed Saving & Directory Organization ===\n")
# ------------------------------------------------------------------------------
out_dir <- file.path(demo_dir, "saved_outputs")
unlink(out_dir, recursive = TRUE)

# storage = "disk" saves images/masks/labels to out_dir/<sample_id>/, frees C++ RAM,
# and stores lightweight fia_file_ref pointers that reload transparently via fia_load()!
res_disk <- fia_run(
  wf, img_ctrl_1,
  storage   = "disk",
  out_dir   = out_dir,
  sample_id = "ctrl_z1",
  format    = "auto",   # PNG for RGB/Mask, exact lossless 32-bit TIFF for F32/Labels!
  preview   = TRUE      # Also writes Finder-friendly _preview.png next to .tif files!
)
print(res_disk)
cat("\nFiles saved to", out_dir, ":\n")
cat(paste0("  ", sort(list.files(out_dir, recursive = TRUE))), sep = "\n")

# Lazily reload a disk-backed label map into C++ memory when needed:
lbl_reloaded <- fia_load(res_disk$labels)
cat("\nReloaded from disk:", capture.output(print(lbl_reloaded)), "\n")
fia_release(lbl_reloaded)

# ------------------------------------------------------------------------------
cat("\n=== 5. N-Dimensional data.table Batch Run + Unified Viewer ===\n")
# ------------------------------------------------------------------------------
exp_dt <- data.table(
  sample_id = c("ctrl_z1", "ctrl_z2", "drug_z1", "drug_z2"),
  condition = c("ctrl",    "ctrl",    "drug",    "drug"),
  z_depth   = c(1L,        2L,        1L,        2L),
  img_path  = c(img_ctrl_1, img_ctrl_2, img_drug_1, img_drug_2)
)

batch_out_dir <- file.path(demo_dir, "batch_outputs")
unlink(batch_out_dir, recursive = TRUE)

# The data.table way of batch analysis...
# (a) Unquoted keep = .(...) inside data.table (unnamed `als` auto-unpacks into als.baseline, als.corrected, ...!)
dt_unpacked <- exp_dt[, fia_run_dt(wf, img_path, keep = .(g, prof$signal, als)),
                      by = .(sample_id, condition, z_depth)]
cat("\nUnquoted keep = .(g, prof$signal, als) columns:\n ", paste(names(dt_unpacked), collapse = ", "), "\n")
fia_release(dt_unpacked$g)

# (b) Named items stay packaged in 1 column (`alsObject = als`)!
dt_packaged <- exp_dt[, fia_run_dt(wf, img_path, keep = .(g = g, myprof = prof$signal, alsObject = als)),
                      by = .(sample_id, condition, z_depth)]
cat("Named keep = .(g = g, myprof = prof$signal, alsObject = als) columns:\n ", paste(names(dt_packaged), collapse = ", "), "\n")
fia_release(dt_packaged$g)

# (c) In-place := assignment with unquoted step names (unkept C++ RAM freed immediately!)
dt_cols <- copy(exp_dt)
dt_cols[, c("thresh", "tbl", "filteredImg", "rois") :=
          fia_run_dt(wf, img_path, keep = .(thresh, tbl, blur, rois)),
        by = .(sample_id, condition, z_depth)]
fia_release(dt_cols$filteredImg)

# (d) Unpack one table step directly across all groups (1 row per object)
feat_dt <- exp_dt[, fia_run(wf, img_path, keep = "tbl")$tbl,
                  by = .(sample_id, condition, z_depth)]
cat("Pooled features via native data.table by = grouping:", nrow(feat_dt), "rows\n")

# (e) Or keep disk-backed full runs + every unpacked step column for fia_inspect():
dt_runs <- exp_dt[, fia_run_dt(wf, img_path, storage = "disk", out_dir = batch_out_dir,
                               sample_id = sample_id, preview = TRUE, include_run = TRUE),
                  by = .(sample_id, condition, z_depth)]

# Convenience wrapper: fia_run_table() (adds run + extracted step columns to exp_dt)
exp_dt <- fia_run_table(
  wf, exp_dt,
  input_col = "img_path",
  out_col   = "run",
  extract   = c("tbl", "rois"),
  id_col    = "sample_id",
  storage   = "disk",
  out_dir   = batch_out_dir,
  preview   = TRUE
)

# Summarize all segmented regions across the entire n-D experiment with data.table!
all_regions <- rbindlist(
  lapply(seq_len(nrow(exp_dt)), function(i) {
    cbind(exp_dt[i, .(sample_id, condition, z_depth)], exp_dt$tbl[[i]])
  })
)
cat("\nPooled multi-condition region summary (data.table):\n")
print(all_regions[, .(n_objects = .N, mean_g = round(mean(g_mean), 1), mean_area = round(mean(area), 1)),
                  by = .(condition, z_depth)])

if (interactive()) {
  # Level 0 (condition/z_depth dropdowns) -> Level 1 (Step indexer) -> Level 2 (Images/Tables/JSON/ROIs/Vectors)
  fia_inspect(exp_dt)
} else {
  html_nd <- fia_inspect(exp_dt, open = FALSE)
  cat("Generated n-D data.table HTML inspector:", html_nd, "\n")
}

# ------------------------------------------------------------------------------
cat("\n=== 6. Memory Monitoring & Loop Safeguards Demo ===\n")
# ------------------------------------------------------------------------------
# Release all handles from earlier interactive steps
fia_release(img, blur, mask, labels, res1, res2)
gc(FALSE)
cat("Live C++ handles after cleanup:", fia_mem_stats()$live_handles,
    sprintf("(%.3f MB)\n", fia_mem_stats()$live_mb))

# Recommended flat-RAM loop pattern using fia_with_scope():
loop_files <- rep(c(img_ctrl_1, img_drug_1), 5)
loop_means <- numeric(length(loop_files))
for (i in seq_along(loop_files)) {
  loop_means[i] <- fia_with_scope({
    im <- fia_read_image(loop_files[i])
    b  <- fia_gaussian_blur_2d(im$g, sigma_x = 1.5)
    fia_region_mean(b, NULL)
  })
}
cat("After 10-image scoped loop -> live C++ handles:", fia_mem_stats()$live_handles,
    sprintf("(%.3f MB)\n", fia_mem_stats()$live_mb))

# Optional: inspect a real image from test_data/ if running inside the repo
real_img_path <- "/Users/jaywarrick/Documents/GitHub/C-Library-FastImageAnalysis/test_data/public/wikimedia_lfa/NHS_COVID-19_Rapid_Antigen_Test_Kit_1.jpg"
if (file.exists(real_img_path)) {
  cat("\n=== Bonus: Real Lab/Public Image Check ===\n")
  real_img <- fia_read_image(real_img_path)
  print(real_img)
  if (interactive()) fia_inspect(real_img)
  fia_release(real_img)
}

cat("\n[DONE] rfia quick-start script completed cleanly!\n")
