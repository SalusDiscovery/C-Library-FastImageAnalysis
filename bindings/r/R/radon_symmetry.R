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
#' Supports magnification-agnostic dimensions as fractions of the detected circle radius (`*_frac`)
#' or explicit pixel overrides (`divider_width`, `r_in`, `r_out`, `max_shift_px`).
#'
#' @param wall_evidence Single-channel `fia_image` wall-likelihood map (or `fia_wall_evidence_result`), or `NULL` if aligning on edges alone.
#' @param raw_img Optional single-channel `fia_image` used for exposure-invariant parallel wall-edge gradients.
#' @param center_prior A `fia_snap_circle()` result, circle `fia_roi`, `list(center=, radius=)`, or `c(cx, cy)`.
#' @param n_lines Integer number of concurrent straight divider lines (`3L` for 6-well tubes, `2L` for quadrants, etc.).
#' @param divider_width_frac,divider_width Divider wall thickness as fraction of circle radius `R` (default `0.20`) or explicit pixels.
#' @param r_in_frac,r_in Inner search annulus radius as fraction of `R` (default `0.56`) or explicit pixels.
#' @param r_out_frac,r_out Outer search annulus radius as fraction of `R` (default `0.94`) or explicit pixels.
#' @param max_shift_frac,max_shift_px Maximum allowed center offset as fraction of `R` (default `0.06`) or explicit pixels.
#' @param angle_prior_deg Prior orientation for divider axis 0 in degrees CW from `+x` (default `0`).
#' @param angle_search_half_deg Angular search half-width in degrees (capped to `90 / n_lines`).
#' @param wall_weight,edge_weight,sym_weight Relative weights on smooth wall flatness, parallel wall-edge pairs, and 2N-axis dihedral reflection symmetry.
#' @param shift_penalty,angle_penalty Soft quadratic regularization penalties in dimensionless SNR units.
#' @param radius Optional explicit reference radius `R` in pixels (auto-extracted when `center_prior` is a circle snap result).
#' @param opts Optional named list / JSON overrides for advanced `RadialDividerConfig` fields.
#' @return A `fia_radial_divider_result` (`fia_result`) list with refined `center_img`, `shift_dx`, `shift_dy`, `angle_deg`, SNR diagnostics, sinograms, and `divider_rois`.
#' @export
fia_align_radial_dividers <- function(wall_evidence,
                                      raw_img = NULL,
                                      center_prior,
                                      n_lines = 3L,
                                      divider_width_frac = 0.20,
                                      r_in_frac = 0.56,
                                      r_out_frac = 0.94,
                                      max_shift_frac = 0.06,
                                      divider_width = NULL,
                                      r_in = NULL,
                                      r_out = NULL,
                                      max_shift_px = NULL,
                                      angle_prior_deg = 0,
                                      angle_search_half_deg = 30,
                                      wall_weight = 1.0,
                                      edge_weight = 0.75,
                                      sym_weight = 0.25,
                                      shift_penalty = 0.08,
                                      angle_penalty = 0.0,
                                      radius = NULL,
                                      opts = NULL) {
  if (inherits(wall_evidence, "fia_wall_evidence_result")) wall_evidence <- wall_evidence$wall_map
  if (inherits(wall_evidence, "fia_file_ref")) wall_evidence <- fia_load(wall_evidence)
  if (inherits(raw_img, "fia_file_ref")) raw_img <- fia_load(raw_img)

  geom <- .fia_resolve_circle_geom(center_prior, "fia_align_radial_dividers")
  R <- if (!is.null(radius) && is.finite(radius)) as.numeric(radius) else geom$radius

  cfg <- if (is.list(opts)) unclass(opts) else if (is.character(opts)) fia_from_json(opts) else list()
  cfg$n_lines <- as.integer(n_lines)
  cfg$divider_width <- .fia_resolve_len_px(divider_width, divider_width_frac, R, "divider_width", "fia_align_radial_dividers")
  cfg$r_in <- .fia_resolve_len_px(r_in, r_in_frac, R, "r_in", "fia_align_radial_dividers")
  cfg$r_out <- .fia_resolve_len_px(r_out, r_out_frac, R, "r_out", "fia_align_radial_dividers")
  cfg$max_shift_px <- .fia_resolve_len_px(max_shift_px, max_shift_frac, R, "max_shift", "fia_align_radial_dividers")
  cfg$angle_prior_deg <- as.numeric(angle_prior_deg)
  cfg$angle_search_half_deg <- as.numeric(angle_search_half_deg)
  cfg$wall_weight <- as.numeric(wall_weight)
  cfg$edge_weight <- as.numeric(edge_weight)
  cfg$sym_weight <- as.numeric(sym_weight)
  cfg$shift_penalty <- as.numeric(shift_penalty)
  cfg$angle_penalty <- as.numeric(angle_penalty)

  rfia_cpp_align_radial_dividers(wall_evidence, raw_img, geom$center, cfg)
}

#' Build Exact Annular-Sector Well Labels, Divider Labels & Vector ROIs
#'
#' Generates numbered annular-sector wells (`1..2N`, defaulting to Well `1` at 12 o'clock / top
#' increasing clockwise), corresponding divider-spoke labels (`1..2N`), an exterior background
#' reference donut, and analytical closed polygon ROIs. Dimensions default to magnification-agnostic
#' fractions of the detected outer circle radius `R` (with optional explicit pixel overrides).
#'
#' @param dim Target image/mask/labels, `dim(img)`, or `c(width, height)`.
#' @param tube_circle A `fia_snap_circle()` result, circle `fia_roi`, or `list(center=, radius=)`.
#' @param divider_pose A `fia_align_radial_dividers()` result, or `list(center_img=, angle_deg=)`.
#' @param n_lines Integer number of divider lines (defaults to `divider_pose$n_lines` or `3L`).
#' @param divider_width_frac,divider_width Parallel divider thickness as fraction of `R` (default `0.20`) or pixels.
#' @param inner_radius_frac,inner_radius Inner cavity exclusion radius as fraction of `R` (default `0.58`) or pixels.
#' @param outer_inset_frac,outer_inset_px Outer rim inset as fraction of `R` (default `0.02`, ~4 px at R=200) or pixels.
#' @param well_margin_frac,well_margin_px Extra inward safety margin from each divider face as fraction of `R` (default `0.01`) or pixels.
#' @param corner_radius_frac,corner_radius_px Circular fillet radius for rounding all 4 internal corners of each well as fraction of `R` (default `0` = sharp corners; e.g., `0.06` for molded rounded corners) or pixels.
#' @param divider_inset_frac,divider_inset_px Inward trim for `divider_labels` to sample pure flat plastic core (default `0.02`).
#' @param numbering_start_deg Canonical angle of Well 1 in degrees CW from `+x` (`-90` = top / 12 o'clock).
#' @param clockwise Logical; `TRUE` (default) numbers wells clockwise (`1` top -> `2` upper-right -> ...).
#' @param ext_donut_gap_frac,ext_donut_width_frac Exterior background donut gap and width as fractions of `R`.
#' @param opts Optional named list of advanced overrides.
#' @return A `fia_sector_wells_result` (`fia_result`) list with `well_labels`, `divider_labels`, `exterior_donut_mask`, `well_center_angles_deg`, `well_rois`, and `divider_rois`.
#' @export
fia_make_sector_wells <- function(dim,
                                  tube_circle,
                                  divider_pose,
                                  n_lines = NULL,
                                  divider_width_frac = 0.20,
                                  inner_radius_frac = 0.58,
                                  outer_inset_frac = 0.02,
                                  well_margin_frac = 0.01,
                                  corner_radius_frac = 0,
                                  divider_inset_frac = 0.02,
                                  divider_width = NULL,
                                  inner_radius = NULL,
                                  outer_inset_px = NULL,
                                  well_margin_px = NULL,
                                  corner_radius_px = NULL,
                                  divider_inset_px = NULL,
                                  numbering_start_deg = -90,
                                  clockwise = TRUE,
                                  ext_donut_gap_frac = 0.05,
                                  ext_donut_width_frac = 0.10,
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
  if (is.null(n_lines)) {
    n_lines <- if (is.list(divider_pose) && !is.null(divider_pose$n_lines)) as.integer(divider_pose$n_lines) else 3L
  }
  if (is.null(divider_width) && missing(divider_width_frac) &&
      is.list(divider_pose) && !is.null(divider_pose$divider_width) && divider_pose$divider_width > 0) {
    divider_width <- as.numeric(divider_pose$divider_width)
  }

  cfg <- if (is.list(opts)) unclass(opts) else if (is.character(opts)) fia_from_json(opts) else list()
  cfg$n_lines <- as.integer(n_lines)
  cfg$divider_width <- .fia_resolve_len_px(divider_width, divider_width_frac, R, "divider_width", "fia_make_sector_wells")
  cfg$inner_radius <- .fia_resolve_len_px(inner_radius, inner_radius_frac, R, "inner_radius", "fia_make_sector_wells")
  cfg$outer_inset_px <- .fia_resolve_len_px(outer_inset_px, outer_inset_frac, R, "outer_inset", "fia_make_sector_wells")
  cfg$well_margin_px <- .fia_resolve_len_px(well_margin_px, well_margin_frac, R, "well_margin", "fia_make_sector_wells")
  cfg$corner_radius <- .fia_resolve_len_px(corner_radius_px, corner_radius_frac, R, "corner_radius", "fia_make_sector_wells")
  cfg$divider_inset_px <- .fia_resolve_len_px(divider_inset_px, divider_inset_frac, R, "divider_inset", "fia_make_sector_wells")
  cfg$numbering_start_deg <- as.numeric(numbering_start_deg)
  cfg$clockwise <- isTRUE(clockwise)
  cfg$ext_donut_gap_px <- as.numeric(ext_donut_gap_frac) * R
  cfg$ext_donut_width_px <- as.numeric(ext_donut_width_frac) * R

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
#' Combines inverse-variance smoothness weights (`fia_filter_weighted_mean()`) with an
#' exterior-donut MAD-normalized intensity floor gate (`sigmoid((I - I_floor) / I_scale)`)
#' masked to the tube annulus `[r_in, r_out]`. Strictly invariant to positive affine exposure
#' scaling `I -> a * I + b`.
#'
#' @param img Single-channel `fia_image`.
#' @param tube_circle A `fia_snap_circle()` result or `list(center=, radius=)`.
#' @param var_radius Circular local SD disk radius in pixels (default `2`).
#' @param var_scale Inverse-variance weight sharpness exponent (default `2`).
#' @param r_in_frac,r_out_frac Search annulus bounds as fractions of detected radius `R` (defaults `0.56`, `0.94`).
#' @param r_in,r_out Optional explicit pixel overrides for annulus bounds.
#' @param floor_mad_mult Intensity floor above exterior median in exterior MAD units (default `2.5`).
#' @param floor_soft_mad Sigmoid softness width in exterior MAD units (default `1.5`).
#' @param ext_gap_frac,ext_width_frac Exterior background donut gap and width as fractions of `R` (defaults `0.05`, `0.10`).
#' @return A `fia_wall_evidence_result` (`fia_result`) list with `wall_map`, `var_weights`, `above_bg`, `ext_mask`, `ext_median`, and `ext_mad`.
#' @export
fia_wall_evidence_map <- function(img,
                                  tube_circle,
                                  var_radius = 2,
                                  var_scale = 2,
                                  r_in_frac = 0.56,
                                  r_out_frac = 0.94,
                                  r_in = NULL,
                                  r_out = NULL,
                                  floor_mad_mult = 2.5,
                                  floor_soft_mad = 1.5,
                                  ext_gap_frac = 0.05,
                                  ext_width_frac = 0.10) {
  if (inherits(img, "fia_file_ref")) img <- fia_load(img)
  geom <- .fia_resolve_circle_geom(tube_circle, "fia_wall_evidence_map")
  cx <- geom$center[1L]
  cy <- geom$center[2L]
  R <- geom$radius
  if (!is.finite(R) || R <= 0) {
    stop("fia_wall_evidence_map(): `tube_circle` must supply a positive circle radius.", call. = FALSE)
  }

  r_in_px <- .fia_resolve_len_px(r_in, r_in_frac, R, "r_in", "fia_wall_evidence_map")
  r_out_px <- .fia_resolve_len_px(r_out, r_out_frac, R, "r_out", "fia_wall_evidence_map")
  ext <- .fia_compute_exterior_stats(img, cx, cy, R, ext_gap_frac * R, ext_width_frac * R)

  # Inverse-variance smoothness weights (strictly affine exposure-invariant in C++)
  vw <- fia_filter_variance_weights(img, var_radius = var_radius, scale = var_scale, filter_sd_zeros = TRUE)
  w_mat <- as.matrix(vw$weights)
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
      var_weights = vw$weights,
      above_bg = as_fia_image(above_mat),
      ext_mask = ext$mask,
      ext_median = ext$median,
      ext_mad = ext$mad,
      r_in_px = r_in_px,
      r_out_px = r_out_px
    ),
    class = c("fia_wall_evidence_result", "fia_result", "list")
  )
}

#' Exposure-Invariant Per-Well Bead-Packet Detection, Dual Area Measurement & Fluid Quantification
#'
#' Automatically determines whether a magnetic bead packet is present in each well (using a
#' strictly exposure-invariant dual contrast + outer-arc proximity presence gate that prevents
#' false positives on empty/no-bead wells), segments **both** the snapped dense dark core
#' (`bead_area_snap` via `fia_snap_blob_from_seed()` on per-well affine-normalized `[0, 100]`
#' intensity clipped to each well mask) and the full diffuse dark footprint (`bead_area_diffuse`
#' via outer-connected hysteresis darkness thresholding), and quantifies the bead-free bright
#' fluid region (`fluid_qmean`, flanking divider autofluorescence reference, and radial localization).
#'
#' @param img Single-channel `fia_image`.
#' @param well_labels A `fia_labels` map of numbered wells (e.g., `wells$well_labels` from `fia_make_sector_wells()`).
#' @param tube_circle A `fia_snap_circle()` result or `list(center=, radius=)`.
#' @param divider_labels Optional `fia_labels` of numbered divider spokes (`wells$divider_labels`) for per-well flanking divider autofluorescence normalization.
#' @param ext_median,ext_mad Optional exterior background median and MAD (auto-computed from exterior donut when `NULL`).
#' @param method Primary `bead_labels` output mode: `"hybrid"` (default: `blob_snap` with leak/failure fallback to hysteresis core), `"blob_snap"`, or `"threshold"`.
#' @param core_dark_frac Normalized darkness cutoff `[0..1]` defining a dense bead core (default `0.55`).
#' @param fringe_dark_frac Lower normalized darkness cutoff `[0..1]` defining the diffuse bead fringe (default `0.35`).
#' @param min_contrast_mad Minimum `I_fluid - I_core` contrast in exterior MAD units (default `3.0`; exposure-invariant).
#' @param min_well_snr Minimum `I_fluid - I_ext` well brightness in exterior MAD units to allow bead calling (default `4.0`; prevents false positives in unlit/empty dark wells).
#' @param min_contrast_abs Optional absolute intensity contrast floor (default `0` = disabled for strict exposure invariance).
#' @param min_bead_area_frac Minimum bead core area as a fraction of the well's pixel area (default `0.008`, ~75 px for a ~9500 px well).
#' @param max_outer_dist_frac Maximum radial distance from the well's outer arc (as fraction of `R`) for a component to count as an outer-pulled bead packet (default `0.08`).
#' @param snap_max_radius_frac Maximum `fia_snap_blob_from_seed()` radius as fraction of `R` (default `0.33`, ~65 px at R=200).
#' @param snap_handle_spacing Spline handle spacing in pixels for `fia_snap_blob_from_seed()` (default `4`).
#' @param snap_grad_sigma Gradient sigma in pixels for `fia_snap_blob_from_seed()` (default `0.4`).
#' @param snap_multi_seed Number of seed locations per bead packet (`1L` default = single deepest core seed; `> 1L`, e.g. `3L` or `5L`, adds nearby seeds strictly inside the dark core along tangential/radial offsets to better probe crescent corners).
#' @param snap_seed_jitter_frac Offset radius for extra nearby seeds as fraction of `R` (default `0.02`, ~4 px at R=200; automatically pulled inward if needed to stay strictly inside the dark core).
#' @param snap_combine How to combine valid non-leaked multi-seed snaps when `snap_multi_seed > 1L`: `"median"` (default, pixelwise majority vote >= 50%), `"union"` (OR of valid snaps to reach deep into corners), or `"intersection"` (strict consensus).
#' @param fluid_bead_margin Dilation margin (px) excluded around detected beads before measuring bead-free fluid fluorescence (default `3L`).
#' @param quantile_lo,quantile_hi Quantile range `[lo, hi]` for bright-pixel fluid quantile mean (default `[0.65, 0.90]`).
#' @param ext_gap_frac,ext_width_frac Exterior donut geometry (used only when `ext_median` / `ext_mad` are `NULL`).
#' @return A `fia_well_beads_result` (`fia_result`) list with `bead_labels`, `bead_diffuse_labels`, `fluid_labels`, `darkness_map`, `bead_rois`, `seed_rois`, and `summary` (`data.table`).
#' @export
fia_detect_well_beads <- function(img,
                                  well_labels,
                                  tube_circle,
                                  divider_labels = NULL,
                                  ext_median = NULL,
                                  ext_mad = NULL,
                                  method = c("hybrid", "blob_snap", "threshold"),
                                  core_dark_frac = 0.55,
                                  fringe_dark_frac = 0.42,
                                  min_contrast_mad = 3.0,
                                  min_well_snr = 4.0,
                                  min_contrast_abs = 0,
                                  min_bead_area_frac = 0.008,
                                  max_outer_dist_frac = 0.08,
                                  snap_max_radius_frac = 0.33,
                                  snap_handle_spacing = 4,
                                  snap_grad_sigma = 0.4,
                                  snap_multi_seed = 1L,
                                  snap_seed_jitter_frac = 0.02,
                                  snap_combine = c("median", "union", "intersection"),
                                  fluid_bead_margin = 3L,
                                  quantile_lo = 0.65,
                                  quantile_hi = 0.90,
                                  ext_gap_frac = 0.05,
                                  ext_width_frac = 0.10) {
  if (inherits(img, "fia_file_ref")) img <- fia_load(img)
  if (inherits(well_labels, "fia_file_ref")) well_labels <- fia_load(well_labels)
  if (inherits(divider_labels, "fia_file_ref")) divider_labels <- fia_load(divider_labels)
  method <- match.arg(method)
  snap_combine <- match.arg(snap_combine)
  snap_multi_seed <- max(1L, as.integer(round(snap_multi_seed)))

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
  H <- nrow(m)
  W <- ncol(m)
  yy <- row(m) - 1
  xx <- col(m) - 1
  rr <- sqrt((xx - cx)^2 + (yy - cy)^2)

  well_ids <- sort(unique(as.integer(w_mat[w_mat > 0L])))
  n_wells <- length(well_ids)

  # Optional flanking divider autofluorescence reference (divider k and divider (k %% n_wells) + 1)
  div_medians <- stats::setNames(rep(NA_real_, n_wells), as.character(well_ids))
  if (!is.null(divider_labels)) {
    d_mat <- as.matrix(divider_labels)
    d_ids <- sort(unique(as.integer(d_mat[d_mat > 0L])))
    d_val_map <- stats::setNames(numeric(length(d_ids)), as.character(d_ids))
    for (did in d_ids) {
      d_val_map[as.character(did)] <- stats::median(m[d_mat == did], na.rm = TRUE)
    }
    for (idx in seq_along(well_ids)) {
      wid <- well_ids[idx]
      d1 <- as.character(wid)
      d2 <- as.character(if (idx < n_wells) well_ids[idx + 1L] else well_ids[1L])
      vals <- c(d_val_map[d1], d_val_map[d2])
      vals <- vals[is.finite(vals)]
      if (length(vals) > 0L) div_medians[as.character(wid)] <- mean(vals)
    }
  }

  bead_primary_mat <- matrix(0L, nrow = H, ncol = W)
  bead_snap_mat <- matrix(0L, nrow = H, ncol = W)
  bead_diffuse_mat <- matrix(0L, nrow = H, ncol = W)
  darkness_mat <- matrix(0.0, nrow = H, ncol = W)

  bead_rois_list <- list()
  seed_rois_list <- list()
  rows <- vector("list", n_wells)

  max_outer_dist_px <- max(2, max_outer_dist_frac * R)
  snap_max_rad_px <- max(10, snap_max_radius_frac * R)

  for (idx in seq_along(well_ids)) {
    wid <- well_ids[idx]
    in_w <- (w_mat == wid)
    well_area <- sum(in_w)
    if (well_area < 20L) {
      rows[[idx]] <- data.table::data.table(
        well_id = wid, well_area = well_area, bead_present = FALSE,
        snap_status = "empty_well", snap_n_valid = 0L, bead_area = 0L, bead_area_frac = 0,
        bead_area_snap = 0L, bead_area_snap_frac = 0,
        bead_area_diffuse = 0L, bead_area_diffuse_frac = 0,
        bead_core_intensity = NA_real_, bead_contrast_ratio = 0,
        seed_x = NA_real_, seed_y = NA_real_,
        fluid_ref_intensity = NA_real_, divider_autofluor = div_medians[as.character(wid)]
      )
      next
    }

    w_vals <- m[in_w]
    r_w <- rr[in_w]
    r_max_w <- max(r_w)
    r_min_w <- min(r_w)
    r_mid_w <- r_min_w + 0.55 * (r_max_w - r_min_w)

    # Reference fluid brightness: robust upper quantile of the well (immune to a large bead packet occupying up to ~50% of well!)
    inner_vals <- m[in_w & rr <= r_mid_w]
    i_fluid_inner <- if (length(inner_vals) >= 20L) stats::quantile(inner_vals, 0.70, names = FALSE) else stats::quantile(w_vals, 0.80, names = FALSE)
    i_fluid <- max(i_fluid_inner, stats::quantile(w_vals, 0.80, names = FALSE))
    fluid_span <- i_fluid - ext_median
    well_snr <- fluid_span / ext_mad

    # Exposure-invariant normalized darkness D_k in [0, 1.5]
    if (fluid_span > 1e-6) {
      d_k <- pmax(0, (i_fluid - m[in_w]) / fluid_span)
    } else {
      d_k <- rep(0, well_area)
    }
    darkness_mat[in_w] <- pmin(d_k, 1.2)

    # Presence gate & core/fringe candidate extraction
    min_area_px <- max(15L, as.integer(round(min_bead_area_frac * well_area)))
    eff_contrast_floor <- max(min_contrast_mad * ext_mad, min_contrast_abs)

    bead_present <- FALSE
    snap_status <- "none"
    snap_n_valid <- 0L
    seed_xy <- c(NA_real_, NA_real_)
    core_intensity <- NA_real_
    contrast_ratio <- 0
    area_snap <- 0L
    area_diffuse <- 0L
    area_primary <- 0L

    if (well_snr >= min_well_snr && fluid_span > eff_contrast_floor) {
      # Build core mask & fringe mask inside well k
      core_m <- matrix(0L, nrow = H, ncol = W)
      fringe_m <- matrix(0L, nrow = H, ncol = W)
      core_sel <- in_w & ((i_fluid - m) >= eff_contrast_floor) & ((i_fluid - m) / fluid_span >= core_dark_frac)
      fringe_sel <- in_w & ((i_fluid - m) / fluid_span >= fringe_dark_frac)
      core_m[core_sel] <- 1L
      fringe_m[fringe_sel] <- 1L

      # Open core slightly (radius 2) to remove noise specks & narrow artifacts, then label components
      core_fia <- as_fia_mask(core_m)
      core_clean <- fia_mask_open(core_fia, radius = 2L, shape = "disk")
      core_cc <- fia_mask_connected(core_clean, eight_connected = TRUE, min_area = min_area_px)
      cc_mat <- as.matrix(core_cc)
      fia_release(core_fia); fia_release(core_clean); fia_release(core_cc)

      cand_ids <- sort(unique(as.integer(cc_mat[cc_mat > 0L])))
      best_cid <- 0L
      best_c_area <- 0L
      for (cid in cand_ids) {
        csel <- (cc_mat == cid)
        # Positional prior: bead packet is pulled against the outer arc of the well!
        dist_to_outer <- r_max_w - max(rr[csel])
        if (dist_to_outer <= max_outer_dist_px) {
          ca <- sum(csel)
          if (ca > best_c_area) {
            best_c_area <- ca
            best_cid <- cid
          }
        }
      }

      if (best_cid > 0L) {
        bead_present <- TRUE
        best_core_mat <- matrix(0L, nrow = H, ncol = W)
        best_core_mat[cc_mat == best_cid] <- 1L
        core_intensity <- stats::median(m[cc_mat == best_cid])
        contrast_ratio <- (i_fluid - core_intensity) / fluid_span

        # 1) Diffuse bead footprint: hysteresis flood from best core into opened fringe_m (restricted to well k)
        # Morphological opening (radius 2) severs thin 2-3px divider-meniscus rims while preserving genuine diffuse bead halos!
        fringe_fia <- as_fia_mask(fringe_m)
        fringe_clean <- fia_mask_open(fringe_fia, radius = 2L, shape = "disk")
        fringe_cc <- fia_mask_connected(fringe_clean, eight_connected = TRUE, min_area = min_area_px)
        fcc_mat <- as.matrix(fringe_cc)
        fia_release(fringe_fia); fia_release(fringe_clean); fia_release(fringe_cc)

        overlap_fids <- unique(as.integer(fcc_mat[best_core_mat == 1L & fcc_mat > 0L]))
        diff_sel <- ((fcc_mat %in% overlap_fids) | (best_core_mat == 1L)) & in_w
        bead_diffuse_mat[diff_sel] <- wid
        area_diffuse <- as.integer(sum(diff_sel))

        # 2) Automatic seed = maximum Euclidean distance-transform pixel of the dark core
        #    (guaranteed strictly inside thin concave crescents!)
        best_core_fia <- as_fia_mask(best_core_mat)
        dt_img <- fia_mask_distance_transform(best_core_fia)
        dt_mat <- as.matrix(dt_img)
        fia_release(best_core_fia); fia_release(dt_img)

        max_dt <- max(dt_mat)
        peak_idx <- which(dt_mat >= max_dt - 1e-4, arr.ind = TRUE)
        # Among tied deepest points, pick the darkest pixel
        if (nrow(peak_idx) > 1L) {
          p_vals <- m[peak_idx]
          pick <- which.min(p_vals)
          sy <- peak_idx[pick, 1L] - 1
          sx <- peak_idx[pick, 2L] - 1
        } else {
          sy <- peak_idx[1L, 1L] - 1
          sx <- peak_idx[1L, 2L] - 1
        }
        seed_xy <- c(as.numeric(sx), as.numeric(sy))
        seed_rois_list[[length(seed_rois_list) + 1L]] <- fia_roi_point(
          sx, sy, id = wid, label = paste0("seed_", wid), role = "bead_seed", color = "#facc15"
        )

        # 3) Exposure-invariant per-well affine normalization [ext_median, i_fluid] -> [0, 100]
        #    before calling fia_snap_blob_from_seed() so snap boundary is 100% exposure-independent!
        #    When snap_multi_seed > 1, also seed nearby offsets strictly inside best_core_mat
        #    (tangential wing directions first to better probe crescent corners) and combine valid snaps.
        seed_pts <- list(seed_xy)
        if (snap_multi_seed > 1L) {
          jitter_px <- max(1.5, snap_seed_jitter_frac * R)
          # Radial & tangential unit vectors at primary seed relative to tube center
          r_vec <- c(sx - cx, sy - cy)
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
            # Pull inward along dir_v if needed so every extra seed sits strictly inside best_core_mat
            placed <- NULL
            for (frac_step in c(1.0, 0.75, 0.5, 0.25)) {
              px <- sx + frac_step * jitter_px * dir_v[1L]
              py <- sy + frac_step * jitter_px * dir_v[2L]
              ix <- as.integer(round(px)) + 1L
              iy <- as.integer(round(py)) + 1L
              if (ix >= 1L && ix <= W && iy >= 1L && iy <= H && best_core_mat[iy, ix] == 1L) {
                placed <- c(as.numeric(px), as.numeric(py))
                break
              }
            }
            if (!is.null(placed)) {
              seed_pts[[length(seed_pts) + 1L]] <- placed
              seed_rois_list[[length(seed_rois_list) + 1L]] <- fia_roi_point(
                placed[1L], placed[2L], id = wid, label = paste0("seed_", wid, "_", ei),
                role = "bead_seed_extra", color = "#38bdf8"
              )
            }
          }
        }

        scale_fac <- 100.0 / fluid_span
        img_norm_sub <- fia_math_subtract(img, ext_median)
        img_norm <- fia_math_multiply(img_norm_sub, scale_fac)
        fia_release(img_norm_sub)

        valid_masks <- list()
        last_fail_status <- "snap_failed"
        for (sp_pt in seed_pts) {
          snap_res <- tryCatch(
            fia_snap_blob_from_seed(
              img_norm, seed = sp_pt, polarity = "start_dark",
              max_radius = snap_max_rad_px,
              handle_spacing = snap_handle_spacing,
              grad_sigma = snap_grad_sigma
            ),
            error = function(e) list(valid = FALSE)
          )
          if (isTRUE(snap_res$valid) && !is.null(snap_res$contour_img) && nrow(snap_res$contour_img) >= 3L) {
            poly_roi <- fia_roi_polygon(
              snap_res$contour_img, id = wid, label = paste0("bead_", wid), role = "bead", color = "#ef4444"
            )
            snap_mask_fia <- fia_rois_to_mask(poly_roi, width = W, height = H)
            snap_raw <- as.matrix(snap_mask_fia) > 0L
            fia_release(snap_mask_fia)
            # Clip strictly to well k mask (removes any expansion past outer tube wall or divider walls!)
            cand_sel <- snap_raw & in_w
            a_s <- as.integer(sum(cand_sel))
            # Sanity guard: ensure snapped blob didn't collapse to 0 or explode over the entire bright fluid
            if (a_s >= min_area_px && a_s <= 0.85 * well_area) {
              snap_med <- stats::median(m[cand_sel])
              if ((i_fluid - snap_med) / fluid_span >= 0.30) {
                valid_masks[[length(valid_masks) + 1L]] <- cand_sel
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
        fia_release(img_norm)

        snap_n_valid <- length(valid_masks)
        snap_ok <- FALSE
        snap_sel <- matrix(FALSE, nrow = H, ncol = W)
        if (snap_n_valid >= 1L) {
          if (snap_n_valid == 1L) {
            snap_sel <- valid_masks[[1L]]
          } else {
            vote_mat <- Reduce(`+`, lapply(valid_masks, function(x) matrix(as.integer(x), nrow = H, ncol = W)))
            if (snap_combine == "union") {
              snap_sel <- (vote_mat >= 1L)
            } else if (snap_combine == "intersection") {
              snap_sel <- (vote_mat >= snap_n_valid)
            } else {
              # "median" (majority vote >= 50% of valid snaps)
              snap_sel <- (vote_mat >= as.integer(ceiling(0.5 * snap_n_valid)))
            }
          }
          a_s <- as.integer(sum(snap_sel))
          if (a_s >= min_area_px && a_s <= 0.85 * well_area) {
            snap_ok <- TRUE
            area_snap <- a_s
            bead_snap_mat[snap_sel] <- wid
            snap_status <- if (snap_multi_seed > 1L) paste0("snapped_", snap_combine) else "snapped"
          } else {
            snap_status <- "snap_area_rejected"
          }
        } else {
          snap_status <- last_fail_status
        }

        # Select primary bead mask according to `method`
        if (method == "threshold") {
          prim_sel <- diff_sel
          snap_status <- "threshold_mode"
        } else if (method == "blob_snap") {
          prim_sel <- if (snap_ok) snap_sel else matrix(FALSE, nrow = H, ncol = W)
        } else {
          # "hybrid": prefer snapped dense core; fall back to cleaned core mask if snap failed/leaked
          if (snap_ok) {
            prim_sel <- snap_sel
          } else {
            prim_sel <- (best_core_mat == 1L)
            area_snap <- as.integer(sum(prim_sel))
            bead_snap_mat[prim_sel] <- wid
            snap_status <- paste0(snap_status, "_fallback_core")
          }
        }
        bead_primary_mat[prim_sel] <- wid
        area_primary <- as.integer(sum(prim_sel))

        if (area_primary > 0L) {
          prim_lbl <- as_fia_labels(matrix(as.integer(prim_sel) * wid, nrow = H, ncol = W))
          rois_p <- fia_mask_to_rois(prim_lbl, simplify = TRUE)
          fia_release(prim_lbl)
          if (length(rois_p) >= 1L) {
            r0 <- rois_p[[1L]]
            r0$id <- wid
            r0$label <- paste0("bead_", wid)
            r0$role <- "bead"
            r0$color <- "#ef4444"
            bead_rois_list[[length(bead_rois_list) + 1L]] <- r0
          }
        }
      }
    }

    rows[[idx]] <- data.table::data.table(
      well_id = wid,
      well_area = as.integer(well_area),
      bead_present = bead_present,
      snap_status = snap_status,
      snap_n_valid = as.integer(snap_n_valid),
      bead_area = as.integer(area_primary),
      bead_area_frac = area_primary / well_area,
      bead_area_snap = as.integer(area_snap),
      bead_area_snap_frac = area_snap / well_area,
      bead_area_diffuse = as.integer(area_diffuse),
      bead_area_diffuse_frac = area_diffuse / well_area,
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

  # Build bead-free fluid_labels = well_labels - dilate(primary_beads, fluid_bead_margin)
  if (fluid_bead_margin > 0L && any(bead_primary_mat > 0L)) {
    bead_bin <- fia_mask_to_binary(bead_labels_fia, 0L)
    bead_dil <- fia_mask_dilate(bead_bin, radius = as.integer(fluid_bead_margin), shape = "disk")
    fluid_labels_fia <- fia_mask_subtract(well_labels, bead_dil)
    fia_release(bead_bin); fia_release(bead_dil)
  } else {
    fluid_labels_fia <- fia_mask_subtract(well_labels, bead_labels_fia)
  }

  summary_dt <- data.table::rbindlist(rows, fill = TRUE)

  # Downstream bright-pixel quantile mean, shape/intensity stats, & radial localization on bead-free fluid
  if (n_wells > 0L) {
    feats <- fia_features() + fia_feat_quantile_mean(quantile_lo, quantile_hi, name = "qmean")
    f_stats <- fia_measure_regions(img, fluid_labels_fia, features = feats)
    rl_dt <- fia_radial_localization(img, fluid_labels_fia, center = c(cx, cy), subtract_min = TRUE)

    # Align by label_id cleanly even if a well had 0 fluid pixels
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
      darkness_map = as_fia_image(darkness_mat),
      bead_rois = fia_roi_set(bead_rois_list),
      seed_rois = fia_roi_set(seed_rois_list),
      summary = summary_dt
    ),
    class = c("fia_well_beads_result", "fia_result", "list")
  )
}
