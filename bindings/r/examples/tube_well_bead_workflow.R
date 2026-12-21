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
                                            floor_mad_mult = 2.5)) +
  fia_step("pose",    fia_align_radial_dividers(wall_ev, g, tube,
                                                n_lines = 3L,
                                                divider_width_frac = 0.20,
                                                max_shift_frac = 0.06,
                                                angle_prior_deg = 0,
                                                edge_weight = 0.75,
                                                shift_penalty = 0.08)) +
  fia_step("wells",   fia_make_sector_wells(g, tube, pose,
                                            inner_radius_frac = 0.58,
                                            outer_inset_px = 4,
                                            well_margin_px = 2,
                                            corner_radius_px = 12,
                                            numbering_start_deg = -90,
                                            clockwise = TRUE)) +
  fia_step("beads",   fia_detect_well_beads(g, wells, tube, wall_ev,
                                            method = "threshold_otsu",
                                            dust_radius = 3L,
                                            trim_radius = 0L,
                                            otsu_mult = 0.85,
                                            plastic_weight = 0.5,
                                            min_bead_area_frac = 0.008,
                                            max_outer_dist_px = 16,
                                            fluid_bead_margin = 3L)) +
runs <- files_dt[, fia_run_dt(wf, img=path, include_run=T), by=.(file)]
fia_inspect(runs)