# Generic Annular Radon, Concurrent Radial-Divider Alignment, Symmetry & Radial Localization Tools
# Plus Composable Exposure-Invariant Multi-Well Tube & Bead-Packet Analysis Helpers

# ============================================================================
# Internal Geometry Resolvers (Magnification-Agnostic Fraction-of-R + Pixel Support)
# ============================================================================

.fia_resolve_circle_geom <- function(x, fn_name = "fia") {
  if (inherits(x, "fia_blob_snap_result") || (is.list(x) && !is.null(x$circle_center_img) && !is.null(x$circle_radius))) {
    return(list(center = as.numeric(x$circle_center_img[1:2]), radius = as.numeric(x$circle_radius)[1L]))
  }
  if (inherits(x, "fia_roi") && identical(x$kind, "circle")) {
    return(list(center = c(as.numeric(x$x), as.numeric(x$y)), radius = as.numeric(x$rx)))
  }
  if (is.list(x) && !is.null(x$center) && !is.null(x$radius)) {
    return(list(center = as.numeric(x$center[1:2]), radius = as.numeric(x$radius)[1L]))
  }
  if (is.numeric(x) && length(x) == 3L) {
    return(list(center = as.numeric(x[1:2]), radius = as.numeric(x[3L])))
  }
  if (is.numeric(x) && length(x) == 2L) {
    return(list(center = as.numeric(x[1:2]), radius = NA_real_))
  }
  stop(fn_name, "(): expected a `fia_snap_circle()` result, circle `fia_roi`, `list(center=, radius=)`, or numeric `c(cx, cy, R)`.",
       call. = FALSE)
}

.fia_resolve_len_px <- function(px_val, frac_val, radius, name, fn_name) {
  if (!is.null(px_val) && length(px_val) == 1L && is.finite(px_val)) {
    return(as.numeric(px_val))
  }
  if (!is.null(frac_val) && length(frac_val) == 1L && is.finite(frac_val)) {
    if (!is.finite(radius) || radius <= 0) {
      stop(fn_name, "(): `", name, "_frac` requires a known circle radius (pass `tube_circle` or `radius`, or supply `",
           name, "` in pixels).", call. = FALSE)
    }
    return(as.numeric(frac_val) * as.numeric(radius))
  }
  stop(fn_name, "(): must supply either `", name, "` (px) or `", name, "_frac`.", call. = FALSE)
}

.fia_compute_exterior_stats <- function(img, cx, cy, R, ext_gap_px, ext_width_px) {
  m <- as.matrix(img)
  H <- nrow(m)
  W <- ncol(m)
  yy <- row(m) - 1
  xx <- col(m) - 1
  rr2 <- (xx - cx)^2 + (yy - cy)^2
  r1 <- R + ext_gap_px
  r2 <- r1 + ext_width_px
  sel <- (rr2 >= r1^2) & (rr2 <= r2^2)
  vals <- m[sel]
  vals <- vals[is.finite(vals)]
  if (length(vals) < 10L) {
    vals <- m[is.finite(m)]
  }
  med <- stats::median(vals)
  md <- stats::mad(vals, constant = 1.4826)
  if (!is.finite(md) || md <= 0) {
    q <- stats::quantile(vals, c(0.25, 0.75), names = FALSE)
    md <- max((q[2] - q[1]) / 1.349, 1e-6)
  }
  mask_mat <- matrix(0L, nrow = H, ncol = W)
  mask_mat[sel] <- 1L
  list(median = as.numeric(med), mad = as.numeric(md), mask = as_fia_mask(mask_mat))
}

# ============================================================================
# 1. Generic 2D / Annular Radon Transform & Matched Filtering
# ============================================================================

#' Compute a 2D or Annular Radon Sinogram
#'
#' Integrates pixel intensities along lines parameterized by orientation `angle` (degrees CW from `+x`)
#' and signed perpendicular offset `rho` from `center`, optionally restricted to an annulus `[r_min, r_max]`
#' and/or binary `mask`. Supports outlier-resistant reductions (`"trimmed_mean"`, `"median"`).
#'
#' @param img Single-channel `fia_image` (or `fia_file_ref`).
#' @param center Origin `c(x, y)` in `(0, 0)` upper-left pixel coordinates (default: image center).
#' @param angle_start_deg,angle_end_deg,angle_step_deg Angular range and step in degrees.
#' @param rho_min,rho_max,rho_step Signed perpendicular offset range and step in pixels.
#' @param r_min,r_max Optional annular radial bounds in pixels (`r_max = 0` uses full image bounds).
#' @param sample_step_px Sampling step along each line in pixels (default `1`).
#' @param reduction Reduction along each line: `"mean"`, `"sum"`, `"trimmed_mean"`, or `"median"`.
#' @param mask Optional `fia_mask` or `fia_labels` restricting contributing pixels.
#' @return A `fia_radon_result` (`fia_result`) list with `sinogram`, `sample_counts`, `angles_deg`, and `rhos`.
#' @export
fia_radon_transform <- function(img,
                                center = NULL,
                                angle_start_deg = 0,
                                angle_end_deg = 180,
                                angle_step_deg = 1,
                                rho_min = -40,
                                rho_max = 40,
                                rho_step = 1,
                                r_min = 0,
                                r_max = 0,
                                sample_step_px = 1,
                                reduction = c("mean", "sum", "trimmed_mean", "median"),
                                mask = NULL) {
  if (inherits(img, "fia_file_ref")) img <- fia_load(img)
  if (inherits(mask, "fia_file_ref")) mask <- fia_load(mask)
  reduction <- match.arg(reduction)
  if (is.null(center)) {
    d <- dim(img)
    center <- c(0.5 * (d[1L] - 1), 0.5 * (d[2L] - 1))
  } else if (is.list(center)) {
    center <- .fia_resolve_circle_geom(center, "fia_radon_transform")$center
  }
  rfia_cpp_radon_transform(
    img, as.numeric(center[1:2]),
    as.numeric(angle_start_deg), as.numeric(angle_end_deg), as.numeric(angle_step_deg),
    as.numeric(rho_min), as.numeric(rho_max), as.numeric(rho_step),
    as.numeric(r_min), as.numeric(r_max), as.numeric(sample_step_px),
    reduction, mask
  )
}

#' Exposure-Invariant Directional Normal-Gradient Annular Radon Sinogram
#'
#' Integrates soft-saturated normal gradient `|grad(I) . n(alpha)| / (|grad(I) . n(alpha)| + g_sat)`
#' along each line `(rho, alpha)` inside `[r_min, r_max]`. When `edge_saturation = 0` (default),
#' `g_sat` automatically adapts to `2 * median(|grad|)` inside the annulus, guaranteeing strict
#' invariance to positive affine exposure scaling `I -> a * I + b`.
#'
#' @inheritParams fia_radon_transform
#' @param grad_sigma Gaussian derivative sigma in pixels (default `1.2`).
#' @param edge_saturation Soft gradient saturation scale (`0` = automatic exposure-invariant scale).
#' @param signed_grad Logical; if `TRUE`, retains normal gradient sign instead of magnitude.
#' @return A `fia_radon_result` (`fia_result`) list.
#' @export
fia_radon_edge_transform <- function(img,
                                     center = NULL,
                                     angle_start_deg = 0,
                                     angle_end_deg = 180,
                                     angle_step_deg = 1,
                                     rho_min = -40,
                                     rho_max = 40,
                                     rho_step = 1,
                                     r_min = 0,
                                     r_max = 0,
                                     sample_step_px = 1,
                                     grad_sigma = 1.2,
                                     edge_saturation = 0,
                                     signed_grad = FALSE,
                                     mask = NULL) {
  if (inherits(img, "fia_file_ref")) img <- fia_load(img)
  if (inherits(mask, "fia_file_ref")) mask <- fia_load(mask)
  if (is.null(center)) {
    d <- dim(img)
    center <- c(0.5 * (d[1L] - 1), 0.5 * (d[2L] - 1))
  } else if (is.list(center)) {
    center <- .fia_resolve_circle_geom(center, "fia_radon_edge_transform")$center
  }
  rfia_cpp_radon_edge_transform(
    img, as.numeric(center[1:2]),
    as.numeric(angle_start_deg), as.numeric(angle_end_deg), as.numeric(angle_step_deg),
    as.numeric(rho_min), as.numeric(rho_max), as.numeric(rho_step),
    as.numeric(r_min), as.numeric(r_max), as.numeric(sample_step_px),
    as.numeric(grad_sigma), as.numeric(edge_saturation), isTRUE(signed_grad), mask
  )
}

#' Apply a 1D Strip or Dual-Edge Matched Filter Along the Rho Axis of a Sinogram
#'
#' @param sinogram A 1-channel `fia_image` (or `fia_radon_result`).
#' @param rho_step Perpendicular offset spacing in pixels (auto-read from `fia_radon_result` when omitted).
#' @param width_px Target divider / strip thickness in pixels.
#' @param kernel One of `"boxcar_core"`, `"boxcar_contrast"`, or `"dual_edge_pair"`.
#' @param margin_px Core inset (`boxcar_core`) or edge half-band (`dual_edge_pair`) in pixels.
#' @param flank_px Negative flanking wing width in pixels (`boxcar_contrast` only).
#' @return Filtered 1-channel `fia_image`.
#' @export
fia_radon_matched_filter <- function(sinogram,
                                     rho_step = NULL,
                                     width_px = 40,
                                     kernel = c("boxcar_core", "boxcar_contrast", "dual_edge_pair"),
                                     margin_px = 2.5,
                                     flank_px = 8) {
  if (inherits(sinogram, "fia_radon_result")) {
    if (is.null(rho_step) && length(sinogram$rhos) >= 2L) {
      rho_step <- sinogram$rhos[2L] - sinogram$rhos[1L]
    }
    sinogram <- sinogram$sinogram
  }
  if (is.null(rho_step)) rho_step <- 1
  kernel <- match.arg(kernel)
  rfia_cpp_radon_matched_filter(
    sinogram, as.numeric(rho_step), as.numeric(width_px),
    kernel, as.numeric(margin_px), as.numeric(flank_px)
  )
}

# ============================================================================
# 2. Generic N-Fold Concurrent Radial-Divider 3-DOF Alignment & Sector Wells
# ============================================================================

#' Align N Concurrent Finite-Width Radial Dividers in Annular Radon Space
#'
#' Exposure-invariant 3-DOF rigid-body solver for `n_lines` straight divider centerlines spaced by
#' `180 / n_lines` degrees intersecting at a common point `(cx + dx, cy + dy)` near `center_prior`.
#' When `wall_evidence` is a `fia_wall_evidence_result` from `fia_wall_evidence_map()`, its search
#' annulus `[r_in, r_out]` is automatically inherited. Secondary solver tolerances and pixel overrides
#' can be supplied via `opts`.
#'
#' @param wall_evidence A `fia_wall_evidence_result` from `fia_wall_evidence_map()` (auto-inherits `[r_in, r_out]`), a single-channel `fia_image`, or `NULL`.
#' @param raw_img Optional single-channel `fia_image` used for exposure-invariant parallel wall-edge gradients.
#' @param center_prior A `fia_snap_circle()` result, circle `fia_roi`, `list(center=, radius=)`, or `c(cx, cy)`.
#' @param n_lines Integer number of concurrent straight divider lines (`3L` for 6-well tubes, `2L` for quadrants, etc.).
#' @param divider_width_frac Parallel divider wall thickness as a fraction of circle radius `R` (default `0.20`).
#' @param max_shift_frac Maximum allowed center offset from `center_prior` as a fraction of `R` (default `0.06`).
#' @param angle_prior_deg Prior orientation for divider axis 0 in degrees CW from `+x` (default `0`).
#' @param edge_weight Relative weight on exposure-invariant parallel wall-face edge pairs at `+/- divider_width/2` (default `0.75`; `0` disables).
#' @param shift_penalty Soft quadratic penalty on `(shift / max_shift)^2` anchoring the intersection gently near tube center (default `0.08`).
#' @param opts Optional named list / JSON overrides for advanced `RadialDividerConfig` fields (`r_in_frac`, `r_out_frac`, `divider_width`, `r_in`, `r_out`, `max_shift_px`, `angle_search_half_deg`, `wall_weight`, `sym_weight`, `angle_penalty`, `grad_sigma`, `edge_saturation`, `radius`, `polish`).
#' @return A `fia_radial_divider_result` (`fia_result`) list with refined `center_img`, `shift_dx`, `shift_dy`, `angle_deg`, SNR diagnostics, sinograms, and `divider_rois`.
#' @export
fia_align_radial_dividers <- function(wall_evidence,
                                      raw_img = NULL,
                                      center_prior,
                                      n_lines = 3L,
                                      divider_width_frac = 0.20,
                                      max_shift_frac = 0.06,
                                      angle_prior_deg = 0,
                                      edge_weight = 0.75,
                                      shift_penalty = 0.08,
                                      opts = NULL) {
  we_r_in <- NULL
  we_r_out <- NULL
  if (inherits(wall_evidence, "fia_wall_evidence_result")) {
    we_r_in <- wall_evidence$r_in_px
    we_r_out <- wall_evidence$r_out_px
    wall_evidence <- wall_evidence$wall_map
  }
  if (inherits(wall_evidence, "fia_file_ref")) wall_evidence <- fia_load(wall_evidence)
  if (inherits(raw_img, "fia_file_ref")) raw_img <- fia_load(raw_img)

  geom <- .fia_resolve_circle_geom(center_prior, "fia_align_radial_dividers")
  cfg <- if (is.list(opts)) unclass(opts) else if (is.character(opts)) fia_from_json(opts) else list()
  R <- if (!is.null(cfg$radius) && is.finite(cfg$radius)) as.numeric(cfg$radius) else geom$radius

  n_lines_i <- max(1L, as.integer(n_lines))
  r_in_px <- if (!is.null(cfg$r_in) && is.finite(cfg$r_in)) {
    as.numeric(cfg$r_in)
  } else if (!is.null(cfg$r_in_frac) && is.finite(cfg$r_in_frac)) {
    .fia_resolve_len_px(NULL, cfg$r_in_frac, R, "r_in", "fia_align_radial_dividers")
  } else if (!is.null(we_r_in) && is.finite(we_r_in)) {
    as.numeric(we_r_in)
  } else {
    .fia_resolve_len_px(NULL, 0.56, R, "r_in", "fia_align_radial_dividers")
  }
  r_out_px <- if (!is.null(cfg$r_out) && is.finite(cfg$r_out)) {
    as.numeric(cfg$r_out)
  } else if (!is.null(cfg$r_out_frac) && is.finite(cfg$r_out_frac)) {
    .fia_resolve_len_px(NULL, cfg$r_out_frac, R, "r_out", "fia_align_radial_dividers")
  } else if (!is.null(we_r_out) && is.finite(we_r_out)) {
    as.numeric(we_r_out)
  } else {
    .fia_resolve_len_px(NULL, 0.94, R, "r_out", "fia_align_radial_dividers")
  }

  cfg$n_lines <- n_lines_i
  cfg$divider_width <- .fia_resolve_len_px(cfg$divider_width, divider_width_frac, R, "divider_width", "fia_align_radial_dividers")
  cfg$r_in <- r_in_px
  cfg$r_out <- r_out_px
  cfg$max_shift_px <- .fia_resolve_len_px(cfg$max_shift_px, max_shift_frac, R, "max_shift", "fia_align_radial_dividers")
  cfg$angle_prior_deg <- as.numeric(angle_prior_deg)
  if (is.null(cfg$angle_search_half_deg)) cfg$angle_search_half_deg <- 90.0 / n_lines_i
  if (is.null(cfg$wall_weight)) cfg$wall_weight <- 1.0
  cfg$edge_weight <- as.numeric(edge_weight)
  if (is.null(cfg$sym_weight)) cfg$sym_weight <- 0.25
  cfg$shift_penalty <- as.numeric(shift_penalty)
  if (is.null(cfg$angle_penalty)) cfg$angle_penalty <- 0.0
  # Strip R-only helper keys before passing to C++ RadialDividerConfig
  cfg[c("r_in_frac", "r_out_frac", "radius")] <- NULL

  rfia_cpp_align_radial_dividers(wall_evidence, raw_img, geom$center, cfg)
}

#' Build Exact Annular-Sector Well Labels, Divider Labels & Vector ROIs
#'
#' Generates numbered annular-sector wells (`1..2N`, defaulting to Well `1` at 12 o'clock / top
#' increasing clockwise), corresponding divider-spoke labels (`1..2N`), an exterior background
#' reference donut, and analytical closed polygon ROIs. Automatically inherits `n_lines` and
#' `divider_width` from `divider_pose`. Small edge/fillet tuning parameters are in pixels.
#'
#' @param dim Target image/mask/labels, `dim(img)`, or `c(width, height)`.
#' @param tube_circle A `fia_snap_circle()` result, circle `fia_roi`, or `list(center=, radius=)`.
#' @param divider_pose A `fia_align_radial_dividers()` result (auto-inherits `center_img`, `angle_deg`, `n_lines`, `divider_width`), or `list(center_img=, angle_deg=)`.
#' @param inner_radius_frac Inner cavity exclusion radius as fraction of `R` (default `0.58`).
#' @param outer_inset_px Outer rim inset in pixels (default `4`).
#' @param well_margin_px Extra inward safety margin from each divider face in pixels (default `2`).
#' @param corner_radius_px Circular fillet radius in pixels rounding all 4 internal molded corners of each well (default `12`; `0` = sharp).
#' @param numbering_start_deg Canonical angle of Well 1 in degrees CW from `+x` (`-90` = top / 12 o'clock).
#' @param clockwise Logical; `TRUE` (default) numbers wells clockwise (`1` top -> `2` upper-right -> ...).
#' @param opts Optional named list of advanced overrides (`n_lines`, `divider_width_frac`, `divider_width`, `inner_radius`, `divider_inset_px`, `ext_donut_gap_frac`, `ext_donut_width_frac`).
#' @return A `fia_sector_wells_result` (`fia_result`) list with `well_labels`, `divider_labels`, `exterior_donut_mask`, `well_center_angles_deg`, `well_rois`, and `divider_rois`.
#' @export
fia_make_sector_wells <- function(dim,
                                  tube_circle,
                                  divider_pose,
                                  inner_radius_frac = 0.58,
                                  outer_inset_px = 4,
                                  well_margin_px = 2,
                                  corner_radius_px = 12,
                                  numbering_start_deg = -90,
                                  clockwise = TRUE,
                                  opts = NULL) {
  wh <- .fia_resolve_wh(dim = dim, fn_name = "fia_make_sector_wells")
  c_geom <- .fia_resolve_circle_geom(tube_circle, "fia_make_sector_wells")
  R <- c_geom$radius
  if (!is.finite(R) || R <= 0) {
    stop("fia_make_sector_wells(): `tube_circle` must supply a positive circle radius.", call. = FALSE)
  }

  div_center <- if (is.list(divider_pose) && !is.null(divider_pose$center_img)) {
    as.numeric(divider_pose$center_img[1:2])
  } else if (is.list(divider_pose) && !is.null(divider_pose$center)) {
    as.numeric(divider_pose$center[1:2])
  } else {
    c_geom$center
  }
  angle_deg <- if (is.list(divider_pose) && !is.null(divider_pose$angle_deg)) {
    as.numeric(divider_pose$angle_deg)[1L]
  } else {
    0
  }

  cfg <- if (is.list(opts)) unclass(opts) else if (is.character(opts)) fia_from_json(opts) else list()
  n_lines <- if (!is.null(cfg$n_lines)) {
    as.integer(cfg$n_lines)
  } else if (is.list(divider_pose) && !is.null(divider_pose$n_lines)) {
    as.integer(divider_pose$n_lines)
  } else {
    3L
  }
  div_w_px <- if (!is.null(cfg$divider_width) && is.finite(cfg$divider_width)) {
    as.numeric(cfg$divider_width)
  } else if (!is.null(cfg$divider_width_frac) && is.finite(cfg$divider_width_frac)) {
    as.numeric(cfg$divider_width_frac) * R
  } else if (is.list(divider_pose) && !is.null(divider_pose$divider_width) && divider_pose$divider_width > 0) {
    as.numeric(divider_pose$divider_width)
  } else {
    0.20 * R
  }
  ext_gap_frac <- if (!is.null(cfg$ext_donut_gap_frac)) as.numeric(cfg$ext_donut_gap_frac) else 0.05
  ext_width_frac <- if (!is.null(cfg$ext_donut_width_frac)) as.numeric(cfg$ext_donut_width_frac) else 0.10

  cfg$n_lines <- n_lines
  cfg$divider_width <- div_w_px
  cfg$inner_radius <- .fia_resolve_len_px(cfg$inner_radius, inner_radius_frac, R, "inner_radius", "fia_make_sector_wells")
  cfg$outer_inset_px <- as.numeric(outer_inset_px)
  cfg$well_margin_px <- as.numeric(well_margin_px)
  cfg$corner_radius <- as.numeric(corner_radius_px)
  if (is.null(cfg$divider_inset_px)) cfg$divider_inset_px <- max(4.0, as.numeric(well_margin_px) + 2.0)
  cfg$numbering_start_deg <- as.numeric(numbering_start_deg)
  cfg$clockwise <- isTRUE(clockwise)
  if (is.null(cfg$ext_donut_gap_px)) cfg$ext_donut_gap_px <- ext_gap_frac * R
  if (is.null(cfg$ext_donut_width_px)) cfg$ext_donut_width_px <- ext_width_frac * R
  cfg[c("divider_width_frac", "ext_donut_gap_frac", "ext_donut_width_frac")] <- NULL

  rfia_cpp_build_sector_wells(
    as.integer(wh$width), as.integer(wh$height),
    c_geom$center, R, div_center, angle_deg, cfg
  )
}

# ============================================================================
# 3. Generic Exposure-Invariant Symmetry & Radial Localization Suite (JEX Ports)
# ============================================================================

#' Exposure-Invariant m-Fold Angular Fourier Harmonics
#'
#' Fast C++17 generalization of JEX `DefaultSymmetryLineAngle`. Computes `m`-fold symmetry angles
#' and normalized amplitudes for `m = 1..max_fold` in a single pass. With `baseline_mode = "min"`
#' (default), both angle and amplitude are strictly invariant to positive affine exposure scaling
#' `I -> a * I + b`.
#'
#' @param img Single-channel `fia_image` (or `NULL` for pure binary shape symmetry on `mask`).
#' @param mask Optional `fia_mask` or `fia_labels`.
#' @param center Optional `c(x, y)` center (or circle result); `NULL` uses intensity-weighted COM.
#' @param max_fold Maximum fold order `m` (default `6L`).
#' @param r_min,r_max Optional radial annulus `[r_min, r_max]` in pixels (`0` = unbounded).
#' @param baseline_mode `"min"` (strictly affine exposure-invariant), `"mean"`, or `"none"` (raw JEX formula).
#' @param radial_power Optional radial weighting exponent `p` in `r^p` (default `0`).
#' @return A `fia_symmetry_harmonics_result` (`fia_result`) list with `center`, `pixel_count`, and `folds` (`data.table`).
#' @export
fia_symmetry_harmonics <- function(img = NULL,
                                   mask = NULL,
                                   center = NULL,
                                   max_fold = 6L,
                                   r_min = 0,
                                   r_max = 0,
                                   baseline_mode = c("min", "mean", "none"),
                                   radial_power = 0) {
  if (inherits(img, "fia_file_ref")) img <- fia_load(img)
  if (inherits(mask, "fia_file_ref")) mask <- fia_load(mask)
  baseline_mode <- match.arg(baseline_mode)
  if (is.list(center)) center <- .fia_resolve_circle_geom(center, "fia_symmetry_harmonics")$center
  rfia_cpp_symmetry_harmonics(
    img, mask, if (is.null(center)) NULL else as.numeric(center[1:2]),
    as.integer(max_fold), as.numeric(r_min), as.numeric(r_max),
    baseline_mode, as.numeric(radial_power)
  )
}

#' Exposure-Invariant Reflectional Symmetry Across User-Specified Mirror Axes
#'
#' Fast C++17 affine-reflection port of JEX `MirroredLabelRegionCursor` / `TwinMirroredLabelRegionCursor`.
#' All three metrics (`"spearman"`, `"pearson"`, `"l1_centered"`) are strictly invariant to positive
#' affine exposure scaling `I -> a * I + b`.
#'
#' @param img Single-channel `fia_image`.
#' @param angles_deg Numeric vector of mirror-line angles in degrees CW from `+x`.
#' @param center Optional `c(x, y)` center (or circle/pose result); `NULL` uses intensity-weighted COM.
#' @param mask Optional `fia_mask` or `fia_labels`.
#' @param r_min,r_max Optional radial annulus bounds in pixels.
#' @param metric Similarity metric: `"spearman"` (default, JEX match), `"pearson"`, or `"l1_centered"`.
#' @param paired_inside_only Logical; `TRUE` requires both pixel and reflection inside mask/annulus.
#' @param weights Optional continuous weight `fia_image`.
#' @return A `fia_symmetry_reflection_result` (`fia_result`) list with `mean_score`, `min_score`, `max_score`, and `axes` (`data.table`).
#' @export
fia_symmetry_reflection <- function(img,
                                    angles_deg,
                                    center = NULL,
                                    mask = NULL,
                                    r_min = 0,
                                    r_max = 0,
                                    metric = c("spearman", "pearson", "l1_centered"),
                                    paired_inside_only = FALSE,
                                    weights = NULL) {
  if (inherits(img, "fia_file_ref")) img <- fia_load(img)
  if (inherits(mask, "fia_file_ref")) mask <- fia_load(mask)
  if (inherits(weights, "fia_file_ref")) weights <- fia_load(weights)
  metric <- match.arg(metric)
  if (is.list(center)) center <- .fia_resolve_circle_geom(center, "fia_symmetry_reflection")$center
  rfia_cpp_symmetry_reflection(
    img, as.numeric(angles_deg),
    if (is.null(center)) NULL else as.numeric(center[1:2]),
    mask, as.numeric(r_min), as.numeric(r_max),
    metric, isTRUE(paired_inside_only), weights
  )
}

#' Exposure-Invariant Rotational C_m Self-Symmetry Correlation
#'
#' @inheritParams fia_symmetry_reflection
#' @param folds Integer vector of rotational fold orders `m` (default `c(2L, 3L, 4L, 6L)`).
#' @return A `data.table` with columns `fold`, `score`, and `pair_count`.
#' @export
fia_symmetry_rotational <- function(img,
                                    folds = c(2L, 3L, 4L, 6L),
                                    center = NULL,
                                    mask = NULL,
                                    r_min = 0,
                                    r_max = 0,
                                    metric = c("spearman", "pearson", "l1_centered"),
                                    weights = NULL) {
  if (inherits(img, "fia_file_ref")) img <- fia_load(img)
  if (inherits(mask, "fia_file_ref")) mask <- fia_load(mask)
  if (inherits(weights, "fia_file_ref")) weights <- fia_load(weights)
  metric <- match.arg(metric)
  if (is.list(center)) center <- .fia_resolve_circle_geom(center, "fia_symmetry_rotational")$center
  rfia_cpp_symmetry_rotational(
    img, as.integer(folds),
    if (is.null(center)) NULL else as.numeric(center[1:2]),
    mask, as.numeric(r_min), as.numeric(r_max),
    metric, weights
  )
}

#' Comprehensive Exposure-Invariant m-Fold Symmetry Feature Suite
#'
#' C++17 port and extension of JEX `DefaultSymmetryCoefficients`: computes angular harmonics,
#' per-axis dihedral reflection correlations, and rotational `C_m` correlations for `m = 1..max_fold`.
#'
#' @inheritParams fia_symmetry_harmonics
#' @param metric Similarity metric: `"spearman"`, `"pearson"`, or `"l1_centered"`.
#' @param paired_inside_only Logical; `TRUE` requires both reflected pixels inside mask/annulus.
#' @return A `fia_symmetry_features_result` (`fia_result`) list with `harmonics`, `axis_corrs`, and `summary` (`data.table`s).
#' @export
fia_symmetry_features <- function(img,
                                  mask = NULL,
                                  center = NULL,
                                  max_fold = 6L,
                                  r_min = 0,
                                  r_max = 0,
                                  metric = c("spearman", "pearson", "l1_centered"),
                                  baseline_mode = c("min", "mean", "none"),
                                  paired_inside_only = FALSE) {
  if (inherits(img, "fia_file_ref")) img <- fia_load(img)
  if (inherits(mask, "fia_file_ref")) mask <- fia_load(mask)
  metric <- match.arg(metric)
  baseline_mode <- match.arg(baseline_mode)
  if (is.list(center)) center <- .fia_resolve_circle_geom(center, "fia_symmetry_features")$center
  res <- rfia_cpp_symmetry_features(
    img, mask, if (is.null(center)) NULL else as.numeric(center[1:2]),
    as.integer(max_fold), as.numeric(r_min), as.numeric(r_max),
    metric, baseline_mode, isTRUE(paired_inside_only)
  )
  if (isTRUE(res$valid) && data.table::is.data.table(res$harmonics)) {
    res$summary <- data.table::data.table(
      fold = res$harmonics$fold,
      angle_deg = res$harmonics$angle_deg,
      amplitude = res$harmonics$amplitude,
      mean_reflection = res$mean_reflection_by_fold,
      min_reflection = res$min_reflection_by_fold,
      rotational = res$rotational_by_fold
    )
  }
  res
}

#' Exposure-Invariant Per-Label Radius of Gyration Squared & Radial Localization Ratio
#'
#' C++17 port of JEX `DefaultRadiusOfGyrationSquared` + `DefaultRadialLocalization`.
#' Computes `rog2_signal / rog2_mask` per foreground label (`> 1` indicates peripheral/rim
#' localization; `< 1` indicates central clustering). With `subtract_min = TRUE` (default),
#' the ratio is strictly invariant to positive affine exposure scaling `I -> a * I + b`.
#'
#' @param img Single-channel `fia_image`.
#' @param labels A `fia_labels` or `fia_mask` defining regions to measure.
#' @param center Optional fixed reference `c(x, y)` (or circle result); `NULL` uses each region's own centroid.
#' @param subtract_min Logical; `TRUE` (default) subtracts each label's minimum intensity for strict exposure invariance.
#' @return A `data.table` with per-label `rog2_signal`, `rog2_mask`, `radial_localization`, and centroids.
#' @export
fia_radial_localization <- function(img, labels, center = NULL, subtract_min = TRUE) {
  if (inherits(img, "fia_file_ref")) img <- fia_load(img)
  if (inherits(labels, "fia_file_ref")) labels <- fia_load(labels)
  if (is.list(center)) center <- .fia_resolve_circle_geom(center, "fia_radial_localization")$center
  rfia_cpp_radial_localization(
    img, labels, if (is.null(center)) NULL else as.numeric(center[1:2]), isTRUE(subtract_min)
  )
}

# ============================================================================
# 4. Composable Exposure-Invariant Tube Wall Evidence & Per-Well Bead Analysis
# ============================================================================

#' Build an Exposure-Invariant Smooth-Autofluorescence Divider-Wall Evidence Map
#'
#' Combines inverse-variance smoothness weights (`fia_filter_variance_weights()`) with an
#' exterior-donut MAD-normalized intensity floor gate (`sigmoid((I - I_floor) / I_scale)`)
#' masked to the tube annulus `[r_in, r_out]`. Strictly invariant to positive affine exposure
#' scaling `I -> a * I + b`. Pass the returned object directly to `fia_align_radial_dividers()`
#' and `fia_detect_well_beads()` to propagate `wall_map`, `ext_median`, `ext_mad`, and `[r_in, r_out]`.
#'
#' @param img Single-channel `fia_image`.
#' @param tube_circle A `fia_snap_circle()` result or `list(center=, radius=)`.
#' @param var_radius Circular local SD disk radius in pixels (default `2`).
#' @param var_scale Inverse-variance weight sharpness exponent (default `2`).
#' @param r_in_frac,r_out_frac Search annulus bounds as fractions of detected radius `R` (defaults `0.56`, `0.94`).
#' @param floor_mad_mult Intensity floor above exterior median in exterior MAD units (default `2.5`; sigmoid softness auto-scales as `0.6 * floor_mad_mult`).
#' @param opts Optional named list of advanced overrides (`r_in`, `r_out` in px, `floor_soft_mad`, `ext_gap_frac`, `ext_width_frac`).
#' @return A `fia_wall_evidence_result` (`fia_result`) list with `wall_map`, `var_weights`, `above_bg`, `ext_mask`, `ext_median`, `ext_mad`, `r_in_px`, and `r_out_px`.
#' @export
.fia_robust_sd_stats <- function(sd_vals, k = 2.0, min_rel_scale = 0.20) {
  s <- as.numeric(sd_vals)
  s <- s[is.finite(s) & s > 0]
  if (length(s) < 16L) return(NULL)
  m0 <- stats::median(s)
  mad0 <- stats::mad(s) # includes 1.4826 consistency factor
  # Quantization guard: prevent discrete 8-bit SD buckets from collapsing scale
  s0 <- max(mad0, min_rel_scale * m0, 1e-6)
  z <- (s - m0) / (k * s0)
  w <- 1 / (1 + z * z)
  w_sum <- sum(w)
  if (!is.finite(w_sum) || w_sum <= 0) return(NULL)
  mu <- sum(w * s) / w_sum
  sig <- max(sqrt(sum(w * (s - mu)^2) / w_sum), min_rel_scale * mu, 1e-6)
  list(mu = mu, sig = sig, n = length(s))
}

fia_wall_evidence_map <- function(img,
                                  tube_circle,
                                  var_radius = 2,
                                  var_scale = 2,
                                  r_in_frac = 0.56,
                                  r_out_frac = 0.94,
                                  floor_mad_mult = 2.5,
                                  opts = NULL) {
  if (inherits(img, "fia_file_ref")) img <- fia_load(img)
  geom <- .fia_resolve_circle_geom(tube_circle, "fia_wall_evidence_map")
  cx <- geom$center[1L]
  cy <- geom$center[2L]
  R <- geom$radius
  if (!is.finite(R) || R <= 0) {
    stop("fia_wall_evidence_map(): `tube_circle` must supply a positive circle radius.", call. = FALSE)
  }

  cfg <- if (is.list(opts)) unclass(opts) else if (is.character(opts)) fia_from_json(opts) else list()
  r_in_px <- .fia_resolve_len_px(cfg$r_in, r_in_frac, R, "r_in", "fia_wall_evidence_map")
  r_out_px <- .fia_resolve_len_px(cfg$r_out, r_out_frac, R, "r_out", "fia_wall_evidence_map")
  floor_soft_mad <- if (!is.null(cfg$floor_soft_mad) && is.finite(cfg$floor_soft_mad)) {
    as.numeric(cfg$floor_soft_mad)
  } else {
    max(0.6 * as.numeric(floor_mad_mult), 0.75)
  }
  ext_gap_frac <- if (!is.null(cfg$ext_gap_frac)) as.numeric(cfg$ext_gap_frac) else 0.05
  ext_width_frac <- if (!is.null(cfg$ext_width_frac)) as.numeric(cfg$ext_width_frac) else 0.10
  sd_outlier_k <- if (!is.null(cfg$sd_outlier_k) && is.finite(cfg$sd_outlier_k) && cfg$sd_outlier_k > 0) {
    as.numeric(cfg$sd_outlier_k)
  } else {
    2.0
  }
  sd_min_rel_scale <- if (!is.null(cfg$sd_min_rel_scale) && is.finite(cfg$sd_min_rel_scale) && cfg$sd_min_rel_scale > 0) {
    as.numeric(cfg$sd_min_rel_scale)
  } else {
    0.20
  }

  ext <- .fia_compute_exterior_stats(img, cx, cy, R, ext_gap_frac * R, ext_width_frac * R)

  # Compute local SD via C++ variance filter (strictly positive-affine exposure-invariant)
  vw <- fia_filter_variance_weights(img, var_radius = var_radius, scale = var_scale, filter_sd_zeros = TRUE)
  sd_mat <- as.matrix(vw$local_sd)
  ext_mask_mat <- as.matrix(ext$mask) > 0
  rs <- .fia_robust_sd_stats(sd_mat[ext_mask_mat], k = sd_outlier_k, min_rel_scale = sd_min_rel_scale)
  sd_source <- "exterior_weighted"
  if (is.null(rs)) {
    # If exterior ring has <16 non-zero SD pixels (e.g., clipped/constant border),
    # apply the exact same Lorentzian-weighted estimator over the whole image.
    rs <- .fia_robust_sd_stats(sd_mat, k = sd_outlier_k, min_rel_scale = sd_min_rel_scale)
    sd_source <- "image_weighted"
  }
  if (is.null(rs)) {
    # Completely flat image (fewer than 16 non-zero SD pixels anywhere)
    rs <- list(mu = 0, sig = 1, n = 0L)
    sd_source <- "flat"
  }

  inv_sig <- 1 / max(rs$sig, 1e-6)
  z_sd <- abs(sd_mat - rs$mu) * inv_sig
  p <- as.numeric(var_scale)
  denom <- if (abs(p - 1.0) < 1e-6) (1 + z_sd) else (1 + z_sd^p)
  w_mat <- 1 / denom
  bad <- !is.finite(sd_mat) | (sd_mat <= 0) | !is.finite(w_mat)
  w_mat[bad] <- 1e-7
  w_mat <- pmin(pmax(w_mat, 1e-7), 1.0)
  sd_mode <- rs$mu
  sd_scale <- rs$sig

  m <- as.matrix(img)
  yy <- row(m) - 1
  xx <- col(m) - 1
  rr2 <- (xx - cx)^2 + (yy - cy)^2
  ann <- (rr2 >= r_in_px^2) & (rr2 <= r_out_px^2)

  # Strictly exposure-invariant floor gate: both numerator and denominator scale linearly with exposure `a`
  i_floor <- ext$median + floor_mad_mult * ext$mad
  i_scale <- max(floor_soft_mad * ext$mad, 1e-6)
  z <- pmax(pmin((m - i_floor) / i_scale, 40), -40)
  above_mat <- 1 / (1 + exp(-z))

  wall_mat <- w_mat * above_mat
  wall_mat[!ann] <- 0

  structure(
    list(
      wall_map = as_fia_image(wall_mat),
      var_weights = as_fia_image(w_mat),
      above_bg = as_fia_image(above_mat),
      ext_mask = ext$mask,
      ext_median = ext$median,
      ext_mad = ext$mad,
      sd_mode = sd_mode,
      sd_scale = sd_scale,
      sd_source = sd_source,
      r_in_px = r_in_px,
      r_out_px = r_out_px
    ),
    class = c("fia_wall_evidence_result", "fia_result", "list")
  )
}

.fia_otsu_1d <- function(v, bins = 128L) {
  v <- v[is.finite(v)]
  if (length(v) < 4L) return(0.5)
  lo <- min(v)
  hi <- max(v)
  if (hi - lo < 1e-6) return(0.5 * (lo + hi))
  breaks <- seq(lo, hi, length.out = as.integer(bins) + 1L)
  h <- graphics::hist(v, breaks = breaks, plot = FALSE)
  cnt <- as.numeric(h$counts)
  tot <- sum(cnt)
  if (tot <= 0) return(0.5 * (lo + hi))
  p <- cnt / tot
  mids <- h$mids
  w0 <- cumsum(p)
  w1 <- 1.0 - w0
  cs_mu <- cumsum(p * mids)
  mu_tot <- cs_mu[length(cs_mu)]
  mu0 <- cs_mu / pmax(w0, 1e-12)
  mu1 <- (mu_tot - cs_mu) / pmax(w1, 1e-12)
  sb2 <- w0 * w1 * (mu0 - mu1)^2
  sb2[w0 <= 1e-6 | w1 <= 1e-6] <- -1
  mids[which.max(sb2)]
}

#' Exposure-Invariant 2-Predictor Per-Well Bead-Packet Detection & Fluid Quantification
#'
#' Discriminates magnetic bead packets from both autofluorescent plastic shoulders and highly
#' variable well fluid using two decoupled, strictly affine exposure-invariant predictors:
#' \enumerate{
#'   \item \strong{Predictor 1 (Bead vs. Autofluorescent Plastic — fluid-intensity-agnostic):}
#'     Anchors each grayscale-opened pixel strictly to the exterior black floor (`ext_median`) and
#'     flanking autofluorescent plastic divider intensity (`divider_labels`), combined with smooth plastic
#'     evidence (`wall_ev$wall_map`), divider-wall proximity, and an outer-rim radial prior.
#'     Controlled by `plastic_weight` (`0` disables, `0.5` default, `>1` stricter rejection).
#'   \item \strong{Predictor 2 (Dark Object vs. Variable Fluid):}
#'     Adapts independently per well via exposure-invariant Otsu (`* otsu_mult`), handling large
#'     well-to-well variation in fluorescence (including dim unamplified droplets).
#' }
#' Thin bright dust/fiber lines are bridged via well-clamped circular grayscale opening
#' (`dust_radius`), and final masks are cleaned via circular `Open(trim_radius) -> Close(dust_radius)`
#' without unbounded hole filling.
#'
#' @param img Raw single-channel `fia_image`.
#' @param wells A `fia_sector_wells_result` from `fia_make_sector_wells()` (supplies both `well_labels` and `divider_labels`) or a bare `fia_labels` map.
#' @param tube_circle A `fia_snap_circle()` result or `list(center=, radius=)`.
#' @param wall_ev Optional `fia_wall_evidence_result` from `fia_wall_evidence_map()` (supplies `wall_map`, `ext_median`, `ext_mad`), or a bare `fia_image` wall map.
#' @param method Primary `bead_labels` segmentation mode: `"threshold_otsu"` (default: 2-predictor score + Open->Close), `"hybrid"` (`blob_snap` with 2-predictor fallback), `"blob_snap"`, `"threshold_fwhm"`, or `"threshold"` (diffuse hysteresis).
#' @param dust_radius Circular pixel radius (`0L` disables; default `3L`) for well-clamped grayscale opening (erases bright dust lines up to `2 * dust_radius` px wide) and post-trim binary closing.
#' @param trim_radius Circular pixel radius (`0L` default = disabled) for binary opening trimming thin dark meniscus/divider arms.
#' @param otsu_mult Multiplicative adjustment on Predictor 2's per-well exposure-invariant Otsu cutoff (default `0.85`).
#' @param plastic_weight Strength of Predictor 1 (Bead vs. Plastic; `0` = pure fluid Otsu, `0.5` = default, `>=1` = stricter plastic rejection for defocused images).
#' @param min_bead_area_frac Minimum bead area as a fraction of the well's pixel area required to call a bead packet present (default `0.008`).
#' @param max_outer_dist_px Maximum radial distance in pixels from the well's outer rim for a dark component to qualify as a magnet-pulled bead packet (default `16`).
#' @param fluid_bead_margin Exclusion margin in pixels applied to BOTH the well perimeter (erodes `well_labels`) and detected beads (dilates `bead_labels`) when building `fluid_labels` (default `3L`).
#' @param opts Optional named list of secondary/micro-tuning overrides (`divider_labels`, `ext_median`, `ext_mad`, `fwhm_alpha`, `core_dark_frac`, `fringe_dark_frac`, `min_contrast_mad`, `min_well_snr`, `min_contrast_abs`, `allow_multi_component`, `snap_max_radius_frac`, `snap_handle_spacing`, `snap_grad_sigma`, `snap_multi_seed`, `snap_seed_jitter_px`, `snap_combine`, `quantile_lo`, `quantile_hi`, `ext_gap_frac`, `ext_width_frac`).
#' @return A `fia_well_beads_result` (`fia_result`) list with `bead_labels`, `bead_diffuse_labels`, `fluid_labels`, `bead_score_map`, `plastic_score_map`, `fluid_score_map`, `bead_clean_map`, `darkness_map`, `bead_rois`, `seed_rois`, and `summary` (`data.table`).
#' @export
fia_detect_well_beads <- function(img,
                                  wells,
                                  tube_circle,
                                  wall_ev = NULL,
                                  method = c("threshold_otsu", "hybrid", "blob_snap", "threshold_fwhm", "threshold"),
                                  dust_radius = 3L,
                                  trim_radius = 0L,
                                  otsu_mult = 0.85,
                                  plastic_weight = 0.5,
                                  min_bead_area_frac = 0.008,
                                  max_outer_dist_px = 16,
                                  fluid_bead_margin = 3L,
                                  opts = NULL) {
  if (inherits(img, "fia_file_ref")) img <- fia_load(img)
  if (inherits(wells, "fia_file_ref")) wells <- fia_load(wells)
  if (inherits(wall_ev, "fia_file_ref")) wall_ev <- fia_load(wall_ev)
  method <- match.arg(method)

  cfg <- if (is.list(opts)) unclass(opts) else if (is.character(opts)) fia_from_json(opts) else list()
  opt_get <- function(nm, default) if (!is.null(cfg[[nm]])) cfg[[nm]] else default

  # Unpack `wells` (either fia_sector_wells_result or bare fia_labels)
  if (inherits(wells, "fia_sector_wells_result") || (is.list(wells) && !is.null(wells$well_labels))) {
    well_labels <- wells$well_labels
    divider_labels <- opt_get("divider_labels", wells$divider_labels)
  } else {
    well_labels <- wells
    divider_labels <- opt_get("divider_labels", NULL)
  }
  if (inherits(well_labels, "fia_file_ref")) well_labels <- fia_load(well_labels)
  if (inherits(divider_labels, "fia_file_ref")) divider_labels <- fia_load(divider_labels)

  # Unpack `wall_ev` (either fia_wall_evidence_result, bare wall_map fia_image, or NULL)
  wall_map_img <- NULL
  ext_median <- opt_get("ext_median", NULL)
  ext_mad <- opt_get("ext_mad", NULL)
  if (inherits(wall_ev, "fia_wall_evidence_result") || (is.list(wall_ev) && !is.null(wall_ev$wall_map))) {
    wall_map_img <- wall_ev$wall_map
    if (is.null(ext_median)) ext_median <- wall_ev$ext_median
    if (is.null(ext_mad)) ext_mad <- wall_ev$ext_mad
  } else if (inherits(wall_ev, "fia_image")) {
    wall_map_img <- wall_ev
  }

  # Secondary / micro-tuning options (with calibrated defaults)
  fwhm_alpha <- as.numeric(opt_get("fwhm_alpha", 0.42))
  core_dark_frac <- as.numeric(opt_get("core_dark_frac", 0.55))
  fringe_dark_frac <- as.numeric(opt_get("fringe_dark_frac", 0.42))
  min_contrast_mad <- as.numeric(opt_get("min_contrast_mad", 3.0))
  min_well_snr <- as.numeric(opt_get("min_well_snr", 4.0))
  min_contrast_abs <- as.numeric(opt_get("min_contrast_abs", 0))
  allow_multi_component <- isTRUE(opt_get("allow_multi_component", TRUE))
  snap_max_radius_frac <- as.numeric(opt_get("snap_max_radius_frac", 0.33))
  snap_handle_spacing <- as.numeric(opt_get("snap_handle_spacing", 4))
  snap_grad_sigma <- as.numeric(opt_get("snap_grad_sigma", 0.4))
  snap_multi_seed <- max(1L, as.integer(round(as.numeric(opt_get("snap_multi_seed", 1L)))))
  snap_seed_jitter_px <- as.numeric(opt_get("snap_seed_jitter_px", 4))
  snap_combine <- match.arg(as.character(opt_get("snap_combine", "median")), c("median", "union", "intersection"))
  quantile_lo <- as.numeric(opt_get("quantile_lo", 0.65))
  quantile_hi <- as.numeric(opt_get("quantile_hi", 0.90))
  ext_gap_frac <- as.numeric(opt_get("ext_gap_frac", 0.05))
  ext_width_frac <- as.numeric(opt_get("ext_width_frac", 0.10))

  dust_radius <- max(0L, as.integer(round(dust_radius)))
  trim_radius <- max(0L, as.integer(round(trim_radius)))
  fluid_bead_margin <- max(0L, as.integer(round(fluid_bead_margin)))
  pw_exp <- max(0.0, as.numeric(plastic_weight))

  geom <- .fia_resolve_circle_geom(tube_circle, "fia_detect_well_beads")
  cx <- geom$center[1L]
  cy <- geom$center[2L]
  R <- geom$radius
  if (!is.finite(R) || R <= 0) {
    stop("fia_detect_well_beads(): `tube_circle` must supply a positive circle radius.", call. = FALSE)
  }

  if (is.null(ext_median) || is.null(ext_mad) || !is.finite(ext_median) || !is.finite(ext_mad)) {
    ext <- .fia_compute_exterior_stats(img, cx, cy, R, ext_gap_frac * R, ext_width_frac * R)
    if (is.null(ext_median) || !is.finite(ext_median)) ext_median <- ext$median
    if (is.null(ext_mad) || !is.finite(ext_mad)) ext_mad <- ext$mad
  }
  ext_mad <- max(as.numeric(ext_mad), 1e-6)
  ext_median <- as.numeric(ext_median)

  m <- as.matrix(img)
  w_mat <- as.matrix(well_labels)
  wm_mat <- if (!is.null(wall_map_img)) as.matrix(wall_map_img) else NULL
  d_mat <- if (!is.null(divider_labels)) as.matrix(divider_labels) else NULL
  H <- nrow(m)
  W <- ncol(m)
  yy <- row(m) - 1
  xx <- col(m) - 1
  rr <- sqrt((xx - cx)^2 + (yy - cy)^2)

  well_ids <- sort(unique(as.integer(w_mat[w_mat > 0L])))
  n_wells <- length(well_ids)

  # Precompute Euclidean distance to nearest plastic divider pixel (for defocused shoulder prior)
  dist_div <- NULL
  if (!is.null(d_mat) && any(d_mat > 0L)) {
    div_bin <- fia_mask_to_binary(divider_labels, 0L)
    not_div <- fia_mask_not(div_bin)
    dt_fia <- fia_mask_distance_transform(not_div)
    dist_div <- as.matrix(dt_fia)
    fia_release(div_bin, not_div, dt_fia)
  }

  # ==========================================================================
  # Pass 1: Gather per-well grayscale-opened ROIs, per-well fluid refs, and
  #         FLUID-AGNOSTIC flanking plastic/bead prototypes
  # ==========================================================================
  roi_pad <- max(12L, dust_radius + trim_radius + 4L)
  per_well <- vector("list", n_wells)
  div_medians <- stats::setNames(rep(NA_real_, n_wells), as.character(well_ids))

  for (idx in seq_along(well_ids)) {
    wid <- well_ids[idx]
    in_w <- (w_mat == wid)
    well_area <- sum(in_w)
    if (well_area < 20L) {
      per_well[[idx]] <- list(wid = wid, well_area = well_area, empty = TRUE)
      next
    }

    idx_rc <- which(in_w, arr.ind = TRUE)
    r0 <- max(1L, min(idx_rc[, 1L]) - roi_pad)
    r1 <- min(H, max(idx_rc[, 1L]) + roi_pad)
    c0 <- max(1L, min(idx_rc[, 2L]) - roi_pad)
    c1 <- min(W, max(idx_rc[, 2L]) + roi_pad)

    m_roi <- m[r0:r1, c0:c1, drop = FALSE]
    w_roi <- in_w[r0:r1, c0:c1, drop = FALSE]
    rr_roi <- rr[r0:r1, c0:c1, drop = FALSE]
    w_vals <- m_roi[w_roi]
    r_w <- rr_roi[w_roi]
    r_max_w <- max(r_w)
    r_min_w <- min(r_w)
    r_mid_w <- r_min_w + 0.55 * (r_max_w - r_min_w)

    # Well-clamped circular grayscale opening (bridges thin bright dust/fiber lines; strictly affine invariant!)
    clamp_hi <- max(stats::quantile(w_vals, 0.95, names = FALSE), ext_median + 2.0 * ext_mad)
    clamped_raw <- m_roi
    clamped_raw[!w_roi] <- clamp_hi
    if (dust_radius > 0L) {
      cf <- as_fia_image(clamped_raw)
      of <- fia_filter_gray_open(cf, radius = dust_radius, shape = "disk")
      op_raw <- as.matrix(of)
      fia_release(cf, of)
    } else {
      op_raw <- clamped_raw
    }

    # Per-well fluid brightness reference (independent per well!)
    inner_vals <- m_roi[w_roi & rr_roi <= r_mid_w]
    i_fluid_inner <- if (length(inner_vals) >= 20L) stats::quantile(inner_vals, 0.70, names = FALSE) else stats::quantile(w_vals, 0.80, names = FALSE)
    i_fluid <- max(i_fluid_inner, stats::quantile(w_vals, 0.80, names = FALSE))
    fluid_span <- i_fluid - ext_median

    # Flanking plastic divider statistics (completely independent of i_fluid!)
    i_div_loc <- NA_real_
    sd_div_loc <- NA_real_
    mu_b_loc <- 0.25
    if (!is.null(d_mat)) {
      d1 <- wid
      d2 <- if (idx < n_wells) well_ids[idx + 1L] else well_ids[1L]
      d_vals <- m[(d_mat == d1) | (d_mat == d2)]
      d_vals <- d_vals[is.finite(d_vals)]
      if (length(d_vals) >= 10L) {
        i_div_loc <- stats::median(d_vals)
        sd_div_loc <- max(stats::mad(d_vals, constant = 1.4826), ext_mad)
        div_medians[as.character(wid)] <- i_div_loc
        dspan_loc <- max(i_div_loc - ext_median, 2.0 * ext_mad)
        outer_op <- op_raw[w_roi & rr_roi >= r_mid_w]
        u_q <- (stats::quantile(outer_op, 0.10, names = FALSE) - ext_median) / dspan_loc
        mu_b_loc <- min(max(u_q, 0.0), 0.55)
      }
    }

    per_well[[idx]] <- list(
      wid = wid, well_area = well_area, empty = FALSE,
      r0 = r0, r1 = r1, c0 = c0, c1 = c1,
      m_roi = m_roi, w_roi = w_roi, rr_roi = rr_roi, op_raw = op_raw,
      r_max_w = r_max_w, r_min_w = r_min_w,
      i_fluid = i_fluid, fluid_span = fluid_span,
      i_div_loc = i_div_loc, sd_div_loc = sd_div_loc, mu_b_loc = mu_b_loc
    )
  }

  has_div <- any(is.finite(div_medians))

  # Predictor 1 evaluator: P(Bead vs Autofluorescent Plastic) in plastic-referenced space U_div
  eval_p_vs_plastic <- function(op_raw, wm_roi, dd_roi, r_frac, i_div, sd_div, mu_b) {
    dspan <- max(i_div - ext_median, 2.0 * ext_mad)
    u_div <- (op_raw - ext_median) / dspan  # 0 = ext floor, ~0.25 = bead core, 1.0 = autofluorescent plastic
    gap_bp <- max(1.0 - mu_b, 0.30)
    sd_b <- max(0.32 * gap_bp, 0.14)
    sd_p <- max(1.40 * (sd_div / dspan), 0.28 * gap_bp, 0.14)

    e_b <- 0.5 * (pmax(0.0, u_div - mu_b) / sd_b)^2 + 1.2 * pmax(0.0, r_frac - 0.65)^2
    e_p <- 0.5 * ((u_div - 1.0) / sd_p)^2
    if (!is.null(wm_roi)) e_p <- e_p - 1.15 * wm_roi
    if (!is.null(dd_roi)) e_p <- e_p - 0.50 * exp(-dd_roi / 8.0)

    1.0 / (1.0 + exp(-pmax(pmin(e_p - e_b, 30.0), -30.0)))
  }

  # ==========================================================================
  # Pass 2: Score every well with Predictor 1 * Predictor 2 & segment beads
  # ==========================================================================
  bead_primary_mat <- matrix(0L, nrow = H, ncol = W)
  bead_snap_mat <- matrix(0L, nrow = H, ncol = W)
  bead_diffuse_mat <- matrix(0L, nrow = H, ncol = W)
  bead_score_mat <- matrix(0.0, nrow = H, ncol = W)
  plastic_score_mat <- matrix(0.0, nrow = H, ncol = W)
  fluid_score_mat <- matrix(0.0, nrow = H, ncol = W)
  darkness_mat <- matrix(0.0, nrow = H, ncol = W)
  bead_clean_mat <- matrix(0.0, nrow = H, ncol = W)

  bead_rois_list <- list()
  seed_rois_list <- list()
  rows <- vector("list", n_wells)

  max_outer_dist_eff <- max(2, as.numeric(max_outer_dist_px))
  snap_max_rad_px <- max(10, snap_max_radius_frac * R)
  core_open_r <- if (trim_radius > 0L) min(2L, trim_radius) else 0L

  for (idx in seq_along(well_ids)) {
    pw <- per_well[[idx]]
    wid <- pw$wid
    well_area <- pw$well_area
    if (isTRUE(pw$empty)) {
      rows[[idx]] <- data.table::data.table(
        well_id = wid, well_area = well_area, bead_present = FALSE,
        snap_status = "empty_well", snap_n_valid = 0L,
        bead_area = 0L, bead_area_frac = 0,
        bead_area_otsu = 0L, bead_area_otsu_frac = 0,
        bead_area_snap = 0L, bead_area_snap_frac = 0,
        bead_area_diffuse = 0L, bead_area_diffuse_frac = 0,
        otsu_thresh = NA_real_,
        bead_core_intensity = NA_real_, bead_contrast_ratio = 0,
        seed_x = NA_real_, seed_y = NA_real_,
        fluid_ref_intensity = NA_real_, divider_autofluor = div_medians[as.character(wid)]
      )
      next
    }

    r0 <- pw$r0; r1 <- pw$r1; c0 <- pw$c0; c1 <- pw$c1
    rh <- r1 - r0 + 1L; rw <- c1 - c0 + 1L
    m_roi <- pw$m_roi; w_roi <- pw$w_roi; rr_roi <- pw$rr_roi; op_raw <- pw$op_raw
    r_max_w <- pw$r_max_w; r_min_w <- pw$r_min_w
    i_fluid <- pw$i_fluid; fluid_span <- pw$fluid_span
    well_snr <- fluid_span / ext_mad

    wm_roi <- if (!is.null(wm_mat)) wm_mat[r0:r1, c0:c1, drop = FALSE] else NULL
    dd_roi <- if (!is.null(dist_div)) dist_div[r0:r1, c0:c1, drop = FALSE] else NULL
    r_frac <- pmin(pmax((r_max_w - rr_roi) / max(r_max_w - r_min_w, 1.0), 0.0), 1.0)

    # Predictor 1: Fluid-agnostic Bead vs. Plastic (independent per well, anchored to flanking dividers)
    if (has_div && is.finite(pw$i_div_loc)) {
      p_vs_plastic_raw <- eval_p_vs_plastic(op_raw, wm_roi, dd_roi, r_frac, pw$i_div_loc, pw$sd_div_loc, pw$mu_b_loc)
      p_vs_plastic_eff <- if (pw_exp <= 0.0) matrix(1.0, nrow = rh, ncol = rw) else (pmax(p_vs_plastic_raw, 0.0) ^ pw_exp)
    } else {
      p_vs_plastic_raw <- matrix(1.0, nrow = rh, ncol = rw)
      p_vs_plastic_eff <- p_vs_plastic_raw
    }

    # Predictor 2: Per-well normalized [0, 100] map + fluid-adaptive Otsu sigmoid
    if (fluid_span > 1e-6) {
      op_norm01 <- (op_raw - ext_median) / fluid_span
      op_roi <- op_norm01 * 100.0
      op_roi[!w_roi] <- 100.0
      opened_fia <- as_fia_image(op_roi)
      t_otsu_01 <- .fia_otsu_1d(op_norm01[w_roi]) * otsu_mult
      otsu_thr_val <- t_otsu_01 * 100.0
      p_vs_fluid <- 1.0 / (1.0 + exp(pmax(pmin((op_norm01 - t_otsu_01) / 0.08, 30.0), -30.0)))
      d_k <- pmax(0.0, (100.0 - op_roi[w_roi]) / 100.0)
      bead_clean_mat[r0:r1, c0:c1][w_roi] <- op_roi[w_roi]
    } else {
      op_roi <- matrix(100.0, nrow = rh, ncol = rw)
      opened_fia <- NULL
      otsu_thr_val <- NA_real_
      p_vs_fluid <- matrix(0.0, nrow = rh, ncol = rw)
      d_k <- rep(0.0, well_area)
    }

    # Combined 2-predictor Bead Likelihood Score in [0, 1]
    s_bead <- p_vs_plastic_eff * p_vs_fluid
    s_bead[!w_roi] <- 0.0
    bead_score_mat[r0:r1, c0:c1][w_roi] <- s_bead[w_roi]
    plastic_score_mat[r0:r1, c0:c1][w_roi] <- p_vs_plastic_raw[w_roi]
    fluid_score_mat[r0:r1, c0:c1][w_roi] <- p_vs_fluid[w_roi]
    darkness_mat[r0:r1, c0:c1][w_roi] <- pmin(d_k, 1.2)

    # Presence gate & bead segmentation
    min_area_px <- max(15L, as.integer(round(min_bead_area_frac * well_area)))
    eff_contrast_floor <- max(min_contrast_mad * ext_mad, min_contrast_abs)

    bead_present <- FALSE
    snap_status <- "none"
    snap_n_valid <- 0L
    seed_xy <- c(NA_real_, NA_real_)
    core_intensity <- NA_real_
    contrast_ratio <- 0
    area_otsu <- 0L
    area_snap <- 0L
    area_diffuse <- 0L
    area_primary <- 0L

    if (well_snr >= min_well_snr && fluid_span > eff_contrast_floor && !is.null(opened_fia)) {
      # Helper: binary mask -> circular Open(trim_radius) -> Close(dust_radius) -> outer-arc components (NO fill_holes!)
      clean_outer_mask <- function(bin_roi, require_core_mat = NULL) {
        bm <- matrix(0L, nrow = rh, ncol = rw)
        bm[w_roi & bin_roi] <- 1L
        f0 <- as_fia_mask(bm)
        f1 <- if (trim_radius > 0L) fia_mask_open(f0, radius = trim_radius, shape = "disk") else f0
        f2 <- if (dust_radius > 0L) fia_mask_close(f1, radius = dust_radius, shape = "disk") else f1
        fcc <- fia_mask_connected(f2, eight_connected = TRUE, min_area = min_area_px)
        cm <- as.matrix(fcc)
        fia_release(f0)
        if (trim_radius > 0L) fia_release(f1)
        if (dust_radius > 0L) fia_release(f2)
        fia_release(fcc)
        keep <- matrix(FALSE, nrow = rh, ncol = rw)
        cids <- unique(as.integer(cm[cm > 0L]))
        areas <- integer(length(cids))
        for (k in seq_along(cids)) {
          csel <- (cm == cids[k]) & w_roi
          if (sum(csel) < min_area_px) next
          if (r_max_w - max(rr_roi[csel]) > max_outer_dist_eff) next
          if (!is.null(require_core_mat) && !any(require_core_mat[csel])) next
          if ((i_fluid - stats::median(op_raw[csel])) < eff_contrast_floor) next
          areas[k] <- sum(csel)
        }
        ok_idx <- which(areas > 0L)
        if (length(ok_idx) > 1L && !allow_multi_component) {
          ok_idx <- ok_idx[which.max(areas[ok_idx])]
        }
        for (k in ok_idx) keep[(cm == cids[k]) & w_roi] <- TRUE
        keep
      }

      # 1) Primary 2-predictor Otsu score mask (S_bead >= 0.50 -> Open(trim) -> Close(dust))
      otsu_sel_roi <- clean_outer_mask(s_bead >= 0.50)

      # 2) Core candidate components (plastic-gated when plastic_weight > 0) for seeding snap & diffuse
      dark_frac_roi <- (100.0 - op_roi) / 100.0
      contrast_roi <- dark_frac_roi * fluid_span
      core_m <- matrix(0L, nrow = rh, ncol = rw)
      core_m[w_roi & (contrast_roi >= eff_contrast_floor) & (dark_frac_roi >= core_dark_frac) & (p_vs_plastic_eff >= 0.45)] <- 1L

      core_fia <- as_fia_mask(core_m)
      core_clean <- if (core_open_r > 0L) fia_mask_open(core_fia, radius = core_open_r, shape = "disk") else core_fia
      core_cc <- fia_mask_connected(core_clean, eight_connected = TRUE, min_area = min_area_px)
      cc_mat <- as.matrix(core_cc)
      fia_release(core_fia)
      if (core_open_r > 0L) fia_release(core_clean)
      fia_release(core_cc)

      cand_ids <- sort(unique(as.integer(cc_mat[cc_mat > 0L])))
      valid_cids <- integer(0)
      valid_areas <- integer(0)
      for (cid in cand_ids) {
        csel <- (cc_mat == cid)
        if ((r_max_w - max(rr_roi[csel])) <= max_outer_dist_eff) {
          valid_cids <- c(valid_cids, cid)
          valid_areas <- c(valid_areas, sum(csel))
        }
      }
      if (length(valid_cids) > 1L && !allow_multi_component) {
        best_i <- which.max(valid_areas)
        valid_cids <- valid_cids[best_i]
      } else if (length(valid_cids) > 1L) {
        valid_cids <- valid_cids[order(valid_areas, decreasing = TRUE)]
      }

      # If otsu_sel_roi found a valid bead packet but strict core_dark_frac missed (e.g., low-contrast), derive seeds from otsu_sel_roi
      if (length(valid_cids) == 0L && any(otsu_sel_roi)) {
        of_m <- as_fia_mask(matrix(as.integer(otsu_sel_roi), nrow = rh, ncol = rw))
        of_cc <- fia_mask_connected(of_m, eight_connected = TRUE, min_area = min_area_px)
        cc_mat <- as.matrix(of_cc)
        fia_release(of_m, of_cc)
        valid_cids <- sort(unique(as.integer(cc_mat[cc_mat > 0L])))
      }

      has_bead <- if (method == "threshold_otsu") any(otsu_sel_roi) else (length(valid_cids) > 0L || any(otsu_sel_roi))

      if (has_bead) {
        bead_present <- TRUE
        all_core_roi <- if (length(valid_cids) > 0L) ((cc_mat %in% valid_cids) & w_roi) else otsu_sel_roi
        if (!any(otsu_sel_roi)) otsu_sel_roi <- all_core_roi
        area_otsu <- as.integer(sum(otsu_sel_roi))
        core_intensity <- stats::median(m_roi[all_core_roi])
        contrast_ratio <- (i_fluid - core_intensity) / fluid_span
        core_med_norm <- stats::median(op_roi[all_core_roi])

        # 3) Adaptive FWHM midpoint + plastic gate + Open->Close (computed when needed)
        fwhm_sel_roi <- NULL
        if (method == "threshold_fwhm") {
          fwhm_thr <- core_med_norm + fwhm_alpha * (100.0 - core_med_norm)
          fwhm_sel_roi <- clean_outer_mask((op_roi <= fwhm_thr) & (p_vs_plastic_eff >= 0.50), require_core_mat = all_core_roi)
          if (!any(fwhm_sel_roi)) fwhm_sel_roi <- all_core_roi
        }

        # 4) Diffuse hysteresis bead footprint (plastic-gated when plastic_weight > 0)
        fringe_m <- matrix(0L, nrow = rh, ncol = rw)
        fringe_m[w_roi & (dark_frac_roi >= fringe_dark_frac) & (p_vs_plastic_eff >= 0.45)] <- 1L
        fringe_fia <- as_fia_mask(fringe_m)
        fringe_op <- if (core_open_r > 0L) fia_mask_open(fringe_fia, radius = core_open_r, shape = "disk") else fringe_fia
        fringe_cl <- if (dust_radius > 0L) fia_mask_close(fringe_op, radius = dust_radius, shape = "disk") else fringe_op
        fringe_cc <- fia_mask_connected(fringe_cl, eight_connected = TRUE, min_area = min_area_px)
        fcc_mat <- as.matrix(fringe_cc)
        fia_release(fringe_fia)
        if (core_open_r > 0L) fia_release(fringe_op)
        if (dust_radius > 0L) fia_release(fringe_cl)
        fia_release(fringe_cc)

        overlap_fids <- unique(as.integer(fcc_mat[all_core_roi & fcc_mat > 0L]))
        diff_sel_roi <- ((fcc_mat %in% overlap_fids) | all_core_roi) & w_roi
        bead_diffuse_mat[r0:r1, c0:c1][diff_sel_roi] <- wid
        area_diffuse <- as.integer(sum(diff_sel_roi))

        # 5) Auto-seed + GrayOpen blob_snap per retained outer-arc core component
        snap_union_roi <- matrix(FALSE, nrow = rh, ncol = rw)
        last_fail_status <- "snap_failed"
        total_valid_snaps <- 0L

        for (ci_idx in seq_along(valid_cids)) {
          cid <- valid_cids[ci_idx]
          comp_mat <- matrix(as.integer(cc_mat == cid), nrow = rh, ncol = rw)
          comp_fia <- as_fia_mask(comp_mat)
          dt_img <- fia_mask_distance_transform(comp_fia)
          dt_mat <- as.matrix(dt_img)
          fia_release(comp_fia, dt_img)

          max_dt <- max(dt_mat)
          peak_idx <- which(dt_mat >= max_dt - 1e-4, arr.ind = TRUE)
          if (nrow(peak_idx) > 1L) {
            pick <- which.min(op_roi[peak_idx])
            sy_r <- peak_idx[pick, 1L] - 1
            sx_r <- peak_idx[pick, 2L] - 1
          } else {
            sy_r <- peak_idx[1L, 1L] - 1
            sx_r <- peak_idx[1L, 2L] - 1
          }
          sx_img <- sx_r + (c0 - 1L)
          sy_img <- sy_r + (r0 - 1L)
          if (ci_idx == 1L) seed_xy <- c(as.numeric(sx_img), as.numeric(sy_img))
          seed_rois_list[[length(seed_rois_list) + 1L]] <- fia_roi_point(
            sx_img, sy_img, id = wid, label = paste0("seed_", wid, if (ci_idx > 1L) paste0("_c", ci_idx) else ""),
            role = "bead_seed", color = "#facc15"
          )

          seed_pts_roi <- list(c(as.numeric(sx_r), as.numeric(sy_r)))
          if (snap_multi_seed > 1L) {
            jitter_px <- max(1.0, as.numeric(snap_seed_jitter_px))
            r_vec <- c(sx_img - cx, sy_img - cy)
            r_len <- sqrt(sum(r_vec^2))
            ur <- if (r_len > 1e-6) r_vec / r_len else c(1, 0)
            ut <- c(-ur[2L], ur[1L])

            n_extra <- snap_multi_seed - 1L
            if (n_extra == 1L) {
              cand_dirs <- list(ut)
            } else if (n_extra == 2L) {
              cand_dirs <- list(ut, -ut)
            } else {
              angs <- seq(0, 2 * pi, length.out = n_extra + 1L)[seq_len(n_extra)]
              cand_dirs <- lapply(angs, function(a) cos(a) * ut + sin(a) * ur)
            }
            for (ei in seq_along(cand_dirs)) {
              dir_v <- cand_dirs[[ei]]
              placed <- NULL
              for (frac_step in c(1.0, 0.75, 0.5, 0.25)) {
                px <- sx_r + frac_step * jitter_px * dir_v[1L]
                py <- sy_r + frac_step * jitter_px * dir_v[2L]
                ix <- as.integer(round(px)) + 1L
                iy <- as.integer(round(py)) + 1L
                if (ix >= 1L && ix <= rw && iy >= 1L && iy <= rh && comp_mat[iy, ix] == 1L) {
                  placed <- c(as.numeric(px), as.numeric(py))
                  break
                }
              }
              if (!is.null(placed)) {
                seed_pts_roi[[length(seed_pts_roi) + 1L]] <- placed
                seed_rois_list[[length(seed_rois_list) + 1L]] <- fia_roi_point(
                  placed[1L] + (c0 - 1L), placed[2L] + (r0 - 1L), id = wid,
                  label = paste0("seed_", wid, "_", ei), role = "bead_seed_extra", color = "#38bdf8"
                )
              }
            }
          }

          comp_valid_masks <- list()
          for (sp_pt in seed_pts_roi) {
            snap_res <- tryCatch(
              fia_snap_blob_from_seed(
                opened_fia, seed = sp_pt, polarity = "start_dark",
                max_radius = snap_max_rad_px,
                handle_spacing = snap_handle_spacing,
                grad_sigma = snap_grad_sigma
              ),
              error = function(e) list(valid = FALSE)
            )
            if (isTRUE(snap_res$valid) && !is.null(snap_res$contour_img) && nrow(snap_res$contour_img) >= 3L) {
              poly_roi <- fia_roi_polygon(snap_res$contour_img, id = wid, label = paste0("bead_", wid))
              snap_mask_fia <- fia_rois_to_mask(poly_roi, width = rw, height = rh)
              snap_raw <- as.matrix(snap_mask_fia) > 0L
              fia_release(snap_mask_fia)
              cand_sel <- snap_raw & w_roi
              a_s <- as.integer(sum(cand_sel))
              if (a_s >= min_area_px && a_s <= 0.85 * well_area) {
                if (stats::median(op_roi[cand_sel]) <= 70.0) {
                  comp_valid_masks[[length(comp_valid_masks) + 1L]] <- cand_sel
                } else {
                  last_fail_status <- "snap_leaked"
                }
              } else {
                last_fail_status <- "snap_area_rejected"
              }
            } else {
              last_fail_status <- "snap_failed"
            }
          }

          nc <- length(comp_valid_masks)
          total_valid_snaps <- total_valid_snaps + nc
          if (nc == 1L) {
            snap_union_roi <- snap_union_roi | comp_valid_masks[[1L]]
          } else if (nc > 1L) {
            vote_mat <- Reduce(`+`, lapply(comp_valid_masks, function(x) matrix(as.integer(x), nrow = rh, ncol = rw)))
            comb <- if (snap_combine == "union") {
              (vote_mat >= 1L)
            } else if (snap_combine == "intersection") {
              (vote_mat >= nc)
            } else {
              (vote_mat >= as.integer(ceiling(0.5 * nc)))
            }
            snap_union_roi <- snap_union_roi | comb
          }
        }

        snap_n_valid <- total_valid_snaps
        snap_ok <- FALSE
        a_s_tot <- as.integer(sum(snap_union_roi))
        if (snap_n_valid >= 1L && a_s_tot >= min_area_px && a_s_tot <= 0.85 * well_area) {
          snap_ok <- TRUE
          area_snap <- a_s_tot
          bead_snap_mat[r0:r1, c0:c1][snap_union_roi] <- wid
          snap_status <- if (snap_multi_seed > 1L) paste0("snapped_", snap_combine) else "snapped"
        } else {
          snap_status <- if (snap_n_valid >= 1L) "snap_area_rejected" else last_fail_status
        }

        # Select primary bead mask according to `method`
        if (method == "threshold_otsu") {
          prim_sel_roi <- otsu_sel_roi
          snap_status <- if (has_div && pw_exp > 0) "otsu_2pred" else "otsu_open_close"
        } else if (method == "threshold_fwhm") {
          prim_sel_roi <- fwhm_sel_roi
          snap_status <- "fwhm_open_close"
        } else if (method == "threshold") {
          prim_sel_roi <- diff_sel_roi
          snap_status <- "threshold_mode"
        } else if (method == "blob_snap") {
          prim_sel_roi <- if (snap_ok) snap_union_roi else matrix(FALSE, nrow = rh, ncol = rw)
        } else {
          if (snap_ok) {
            prim_sel_roi <- snap_union_roi
          } else {
            prim_sel_roi <- otsu_sel_roi
            area_snap <- as.integer(sum(prim_sel_roi))
            bead_snap_mat[r0:r1, c0:c1][prim_sel_roi] <- wid
            snap_status <- paste0(snap_status, "_fallback_otsu")
          }
        }

        bead_primary_mat[r0:r1, c0:c1][prim_sel_roi] <- wid
        area_primary <- as.integer(sum(prim_sel_roi))

        if (area_primary > 0L) {
          prim_lbl <- as_fia_labels(matrix(as.integer(prim_sel_roi) * wid, nrow = rh, ncol = rw))
          rois_p <- fia_mask_to_rois(prim_lbl, simplify = TRUE)
          fia_release(prim_lbl)
          for (ri in seq_along(rois_p)) {
            r_item <- rois_p[[ri]]
            r_item$points$x <- r_item$points$x + (c0 - 1L)
            r_item$points$y <- r_item$points$y + (r0 - 1L)
            r_item$id <- wid
            r_item$label <- if (length(rois_p) == 1L) paste0("bead_", wid) else paste0("bead_", wid, "_", ri)
            r_item$role <- "bead"
            r_item$color <- "#ef4444"
            bead_rois_list[[length(bead_rois_list) + 1L]] <- r_item
          }
        }
      }
    }
    if (!is.null(opened_fia)) fia_release(opened_fia)

    rows[[idx]] <- data.table::data.table(
      well_id = wid,
      well_area = as.integer(well_area),
      bead_present = bead_present,
      snap_status = snap_status,
      snap_n_valid = as.integer(snap_n_valid),
      bead_area = as.integer(area_primary),
      bead_area_frac = area_primary / well_area,
      bead_area_otsu = as.integer(area_otsu),
      bead_area_otsu_frac = area_otsu / well_area,
      bead_area_snap = as.integer(area_snap),
      bead_area_snap_frac = area_snap / well_area,
      bead_area_diffuse = as.integer(area_diffuse),
      bead_area_diffuse_frac = area_diffuse / well_area,
      otsu_thresh = as.numeric(otsu_thr_val),
      bead_core_intensity = as.numeric(core_intensity),
      bead_contrast_ratio = as.numeric(contrast_ratio),
      seed_x = seed_xy[1L],
      seed_y = seed_xy[2L],
      fluid_ref_intensity = as.numeric(i_fluid),
      divider_autofluor = as.numeric(div_medians[as.character(wid)])
    )
  }

  bead_labels_fia <- as_fia_labels(bead_primary_mat)
  bead_diffuse_fia <- as_fia_labels(bead_diffuse_mat)

  # Build fluid_labels = erode(well_labels, fluid_bead_margin) - dilate(primary_beads, fluid_bead_margin)
  # Ensures clean exclusion margin from BOTH the well walls and any detected bead packets!
  if (fluid_bead_margin > 0L) {
    well_eroded <- fia_mask_erode(well_labels, radius = as.integer(fluid_bead_margin), shape = "disk")
    if (any(bead_primary_mat > 0L)) {
      bead_bin <- fia_mask_to_binary(bead_labels_fia, 0L)
      bead_dil <- fia_mask_dilate(bead_bin, radius = as.integer(fluid_bead_margin), shape = "disk")
      fluid_labels_fia <- fia_mask_subtract(well_eroded, bead_dil)
      fia_release(bead_bin, bead_dil, well_eroded)
    } else {
      fluid_labels_fia <- well_eroded
    }
  } else {
    fluid_labels_fia <- fia_mask_subtract(well_labels, bead_labels_fia)
  }

  summary_dt <- data.table::rbindlist(rows, fill = TRUE)

  # Downstream bright-pixel quantile mean, shape/intensity stats, & radial localization on RAW unmodified img
  if (n_wells > 0L) {
    feats <- fia_features() +
      fia_feat_shape("area") +
      fia_feat_intensity(c("median", "q75", "q90")) +
      fia_feat_quantile_mean(quantile_lo, quantile_hi, name = "qmean")
    f_stats <- fia_measure_regions(img, fluid_labels_fia, features = feats)
    rl_dt <- fia_radial_localization(img, fluid_labels_fia, center = c(cx, cy), subtract_min = TRUE)

    f_idx <- match(summary_dt$well_id, f_stats$label_id)
    rl_idx <- match(summary_dt$well_id, rl_dt$label_id)
    qcol <- grep("qmean$", names(f_stats), value = TRUE)[1L]
    medcol <- grep("median$", names(f_stats), value = TRUE)[1L]
    q75col <- grep("q75$", names(f_stats), value = TRUE)[1L]
    q90col <- grep("q90$", names(f_stats), value = TRUE)[1L]
    summary_dt[, fluid_area := ifelse(is.na(f_idx), 0L, as.integer(f_stats$area[f_idx]))]
    summary_dt[, fluid_area_frac := fluid_area / pmax(well_area, 1L)]
    summary_dt[, fluid_median := if (!is.na(medcol)) ifelse(is.na(f_idx), NA_real_, as.numeric(f_stats[[medcol]][f_idx])) else NA_real_]
    summary_dt[, fluid_q75 := if (!is.na(q75col)) ifelse(is.na(f_idx), NA_real_, as.numeric(f_stats[[q75col]][f_idx])) else NA_real_]
    summary_dt[, fluid_q90 := if (!is.na(q90col)) ifelse(is.na(f_idx), NA_real_, as.numeric(f_stats[[q90col]][f_idx])) else NA_real_]
    summary_dt[, fluid_qmean := if (!is.na(qcol)) ifelse(is.na(f_idx), NA_real_, as.numeric(f_stats[[qcol]][f_idx])) else NA_real_]
    summary_dt[, ext_median := ext_median]
    summary_dt[, ext_mad := ext_mad]
    summary_dt[, fluid_norm_to_divider := ifelse(
      is.finite(divider_autofluor) & (divider_autofluor - ext_median) > 1e-6,
      (fluid_qmean - ext_median) / (divider_autofluor - ext_median),
      NA_real_
    )]
    summary_dt[, fluid_radial_localization := ifelse(is.na(rl_idx), NA_real_, as.numeric(rl_dt$radial_localization[rl_idx]))]
  }

  structure(
    list(
      bead_labels = bead_labels_fia,
      bead_diffuse_labels = bead_diffuse_fia,
      fluid_labels = fluid_labels_fia,
      bead_score_map = as_fia_image(bead_score_mat),
      plastic_score_map = as_fia_image(plastic_score_mat),
      fluid_score_map = as_fia_image(fluid_score_mat),
      bead_clean_map = as_fia_image(bead_clean_mat),
      darkness_map = as_fia_image(darkness_mat),
      bead_rois = fia_roi_set(bead_rois_list),
      seed_rois = fia_roi_set(seed_rois_list),
      summary = summary_dt
    ),
    class = c("fia_well_beads_result", "fia_result", "list")
  )
}
