# Automated 6-Well Fluorescent Tube Alignment, Well Segmentation & Bead-Packet Analysis
# Exposure-invariant, magnification-agnostic (fraction-of-R) rfia workflow with fia_inspect() debugging.

library(rfia)
library(data.table)

# ----------------------------------------------------------------------------
# 1. Point to a dataset directory (e.g., CDP vs Hand Jump Dist or future runs)
# ----------------------------------------------------------------------------
img_dir <- "/Users/jaywarrick/Downloads/CDP vs Hand Jump Dist"
files_dt <- data.table(
  file = sort(list.files(img_dir, pattern = "\\.(png|tif|tiff|jpg)$", ignore.case = TRUE)),
  path = sort(list.files(img_dir, pattern = "\\.(png|tif|tiff|jpg)$", ignore.case = TRUE, full.names = TRUE))
)

# ----------------------------------------------------------------------------
# 2. Define the composable, inspectable workflow
#    - Well 1 is at the top (12 o'clock, -90 deg), increasing clockwise (1..6)
#    - All physical geometry is expressed as fractions of the snapped tube radius R
#    - Strictly invariant to positive affine exposure scaling I -> a*I + b
# ----------------------------------------------------------------------------
wf <- fia_workflow("tube_6well_bead_pipeline") +
  fia_step("g",       img$g) +
  fia_step("tube",    fia_snap_circle(g, center = c(dim(g)[1] / 2, dim(g)[2] / 2),
                                      radius = min(dim(g)[1:2]) * 0.40,
                                      outward = FALSE, polarity = "start_dark")) +
  fia_step("wall_ev", fia_wall_evidence_map(g, tube,
                                            var_radius = 2, var_scale = 2,
                                            r_in_frac = 0.56, r_out_frac = 0.94,
                                            floor_mad_mult = 2.5, floor_soft_mad = 1.5)) +
  fia_step("pose",    fia_align_radial_dividers(wall_ev$wall_map, g, tube,
                                                n_lines = 3L,
                                                divider_width_frac = 0.20,
                                                r_in_frac = 0.56, r_out_frac = 0.94,
                                                max_shift_frac = 0.06,
                                                angle_prior_deg = 0,
                                                angle_search_half_deg = 30,
                                                wall_weight = 1.0, edge_weight = 0.75,
                                                sym_weight = 0.25, shift_penalty = 0.08)) +
  fia_step("wells",   fia_make_sector_wells(g, tube, pose,
                                            n_lines = 3L,
                                            divider_width_frac = 0.20,
                                            inner_radius_frac = 0.58,
                                            outer_inset_px = 4,
                                            well_margin_px = 2,
                                            corner_radius_px = 12,
                                            divider_inset_px = 4,
                                            numbering_start_deg = -90,
                                            clockwise = TRUE)) +
  fia_step("beads",   fia_detect_well_beads(g, wells$well_labels, tube,
                                            divider_labels = wells$divider_labels,
                                            ext_median = wall_ev$ext_median,
                                            ext_mad = wall_ev$ext_mad,
                                            method = "threshold_otsu",
                                            dust_radius = 3L,
                                            trim_radius = 4L,
                                            otsu_mult = 0.85,
                                            core_dark_frac = 0.55,
                                            fringe_dark_frac = 0.42,
                                            min_contrast_mad = 3.0,
                                            min_well_snr = 4.0,
                                            min_bead_area_frac = 0.008,
                                            max_outer_dist_px = 16,
                                            allow_multi_component = TRUE,
                                            snap_max_radius_frac = 0.33,
                                            snap_handle_spacing = 4,
                                            snap_grad_sigma = 0.4,
                                            snap_multi_seed = 1L,
                                            snap_seed_jitter_px = 4,
                                            snap_combine = "median",
                                            fluid_bead_margin = 3L,
                                            quantile_lo = 0.65,
                                            quantile_hi = 0.90))

# ----------------------------------------------------------------------------
# 3. Single-image interactive debugging via fia_inspect()
#    Inspect every step: g -> tube -> wall_ev (wall_map/var_weights/above_bg)
#    -> pose (sinogram_wall/sinogram_edge/divider_rois) -> wells (well_labels/rois)
#    -> beads (bead_labels/bead_diffuse_labels/fluid_labels/darkness_map/summary)
# ----------------------------------------------------------------------------
if (interactive() && nrow(files_dt) > 0L) {
  run1 <- fia_run(wf, img = files_dt$path[1L])
  fia_inspect(run1)
}

# ----------------------------------------------------------------------------
# 4. Batch run across an entire dataset folder + inspectable results table
# ----------------------------------------------------------------------------
if (nrow(files_dt) > 0L) {
  runs <- lapply(seq_len(nrow(files_dt)), function(i) fia_run(wf, img = files_dt$path[i]))
  all_wells_dt <- rbindlist(lapply(seq_along(runs), function(i) {
    r <- runs[[i]]
    dt <- copy(r$beads$summary)
    dt[, `:=`(
      file = files_dt$file[i],
      tube_cx = r$tube$circle_center_img[1L],
      tube_cy = r$tube$circle_center_img[2L],
      tube_R = r$tube$circle_radius,
      pose_angle_deg = r$pose$angle_deg,
      pose_dx = r$pose$shift_dx,
      pose_dy = r$pose$shift_dy,
      pose_snr = r$pose$peak_to_median_snr
    )]
    dt
  }), fill = TRUE)

  print(all_wells_dt[, .(
    file, well_id, bead_present, snap_status,
    bead_area_snap, bead_area_diffuse, fluid_qmean,
    divider_autofluor, fluid_norm_to_divider
  )])

  # Interactive multi-image browser (step through all files + overlays!)
  if (interactive()) {
    inspect_dt <- copy(files_dt)
    inspect_dt[, run := runs]
    fia_inspect(inspect_dt)
  }
}
