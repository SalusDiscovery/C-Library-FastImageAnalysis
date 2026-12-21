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
#' @param outer_inset_px Outer rim inset in pixels (default `4`).
#' @param well_margin_px Extra inward safety margin from each divider face in pixels (default `2`).
#' @param corner_radius_px Circular fillet radius in pixels for rounding all 4 internal corners of each well (default `12`; `0` = sharp corners).
#' @param divider_inset_px Inward trim in pixels for `divider_labels` to sample pure flat plastic core (default `4`).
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
                                  outer_inset_px = 4,
                                  well_margin_px = 2,
                                  corner_radius_px = 12,
                                  divider_inset_px = 4,
                                  divider_width = NULL,
                                  inner_radius = NULL,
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
  cfg$outer_inset_px <- as.numeric(outer_inset_px)
  cfg$well_margin_px <- as.numeric(well_margin_px)
  cfg$corner_radius <- as.numeric(corner_radius_px)
  cfg$divider_inset_px <- as.numeric(divider_inset_px)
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

.fia_otsu_1d <- function(v, bins = 128L) {
  v <- v[is.finite(v)]
  if (length(v) < 4L) return(50.0)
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

#' Exposure-Invariant Per-Well Bead-Packet Detection, Dust-Resistant Segmentation & Fluid Quantification
#'
#' Automatically determines whether a magnetic bead packet is present in each well (using a
#' strictly exposure-invariant dual contrast + outer-arc proximity presence gate that prevents
#' false positives on empty/no-bead wells), bridges thin bright dust/fiber lines via well-clamped
#' circular grayscale opening (`fia_filter_gray_open(..., radius = dust_radius)`), segments the
#' bead packet using the selected `method` (default `"threshold_otsu"`: exposure-invariant
#' normalized Otsu * `otsu_mult` followed by circular `Open(trim_radius) -> Close(dust_radius)`,
#' without unbounded hole filling), and also reports `bead_area_otsu`, `bead_area_snap`, and
#' `bead_area_diffuse` alongside raw-image bright-pixel fluid quantification.
#'
#' @param img Single-channel `fia_image`.
#' @param well_labels A `fia_labels` map of numbered wells (e.g., `wells$well_labels` from `fia_make_sector_wells()`).
#' @param tube_circle A `fia_snap_circle()` result or `list(center=, radius=)`.
#' @param divider_labels Optional `fia_labels` of numbered divider spokes (`wells$divider_labels`) for per-well flanking divider autofluorescence normalization.
#' @param ext_median,ext_mad Optional exterior background median and MAD (auto-computed from exterior donut when `NULL`).
#' @param method Primary `bead_labels` segmentation mode: `"threshold_otsu"` (default: GrayOpen + scaled normalized Otsu + Open->Close), `"hybrid"` (GrayOpen + `blob_snap` with core fallback), `"blob_snap"`, `"threshold_fwhm"` (GrayOpen + adaptive FWHM midpoint + Open->Close), or `"threshold"` (diffuse hysteresis).
#' @param dust_radius Circular pixel radius (`0L` disables; default `3L`) used both for well-clamped grayscale opening (erases thin bright dust/fiber lines up to `2 * dust_radius` px wide) and post-trim binary closing (seals residual narrow cracks).
#' @param trim_radius Circular pixel radius (`0L` disables; default `4L`) for binary opening (min->max) to trim thin dark divider-corner meniscus arms and break perimeter rings.
#' @param otsu_mult Dimensionless multiplicative factor applied to the `[0, 100]` affine-normalized per-well Otsu threshold (default `0.85`; strictly exposure-invariant).
#' @param fwhm_alpha Dimensionless adaptive midpoint fraction `I_core + fwhm_alpha * (100 - I_core)` for `method = "threshold_fwhm"` (default `0.42`).
#' @param core_dark_frac Normalized darkness cutoff `[0..1]` defining a dense bead core for the presence gate (default `0.55`).
#' @param fringe_dark_frac Lower normalized darkness cutoff `[0..1]` defining the diffuse bead fringe (default `0.42`).
#' @param min_contrast_mad Minimum `I_fluid - I_core` contrast in exterior MAD units (default `3.0`; exposure-invariant).
#' @param min_well_snr Minimum `I_fluid - I_ext` well brightness in exterior MAD units to allow bead calling (default `4.0`; prevents false positives in unlit/empty dark wells).
#' @param min_contrast_abs Optional absolute intensity contrast floor (default `0` = disabled for strict exposure invariance).
#' @param min_bead_area_frac Minimum bead core area as a fraction of the well's pixel area (default `0.008`, ~75 px for a ~9500 px well).
#' @param max_outer_dist_px Maximum radial distance in pixels from the well's outer arc for a component to count as an outer-pulled bead packet (default `16`).
#' @param allow_multi_component Logical; if `TRUE` (default), retains all valid outer-arc core components when an unusually wide artifact still splits a bead packet.
#' @param snap_max_radius_frac Maximum `fia_snap_blob_from_seed()` radius as fraction of `R` (default `0.33`, ~65 px at R=200).
#' @param snap_handle_spacing Spline handle spacing in pixels for `fia_snap_blob_from_seed()` (default `4`).
#' @param snap_grad_sigma Gradient sigma in pixels for `fia_snap_blob_from_seed()` (default `0.4`).
#' @param snap_multi_seed Number of seed locations per core component (`1L` default = single deepest core seed; `> 1L`, e.g. `3L` or `5L`, adds nearby seeds strictly inside the dark core along tangential/radial offsets).
#' @param snap_seed_jitter_px Offset radius in pixels for extra nearby seeds when `snap_multi_seed > 1L` (default `4`).
#' @param snap_combine How to combine valid non-leaked multi-seed snaps when `snap_multi_seed > 1L`: `"median"` (default), `"union"`, or `"intersection"`.
#' @param fluid_bead_margin Dilation margin (px) excluded around detected beads before measuring bead-free fluid fluorescence (default `3L`).
#' @param quantile_lo,quantile_hi Quantile range `[lo, hi]` for bright-pixel fluid quantile mean (default `[0.65, 0.90]`).
#' @param ext_gap_frac,ext_width_frac Exterior donut geometry (used only when `ext_median` / `ext_mad` are `NULL`).
#' @return A `fia_well_beads_result` (`fia_result`) list with `bead_labels`, `bead_diffuse_labels`, `fluid_labels`, `darkness_map`, `bead_clean_map`, `bead_rois`, `seed_rois`, and `summary` (`data.table`).
#' @export
fia_detect_well_beads <- function(img,
                                  well_labels,
                                  tube_circle,
                                  divider_labels = NULL,
                                  ext_median = NULL,
                                  ext_mad = NULL,
                                  method = c("threshold_otsu", "hybrid", "blob_snap", "threshold_fwhm", "threshold"),
                                  dust_radius = 3L,
                                  trim_radius = 4L,
                                  otsu_mult = 0.85,
                                  fwhm_alpha = 0.42,
                                  core_dark_frac = 0.55,
                                  fringe_dark_frac = 0.42,
                                  min_contrast_mad = 3.0,
                                  min_well_snr = 4.0,
                                  min_contrast_abs = 0,
                                  min_bead_area_frac = 0.008,
                                  max_outer_dist_px = 16,
                                  allow_multi_component = TRUE,
                                  snap_max_radius_frac = 0.33,
                                  snap_handle_spacing = 4,
                                  snap_grad_sigma = 0.4,
                                  snap_multi_seed = 1L,
                                  snap_seed_jitter_px = 4,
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
  dust_radius <- max(0L, as.integer(round(dust_radius)))
  trim_radius <- max(0L, as.integer(round(trim_radius)))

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
  bead_clean_mat <- matrix(0.0, nrow = H, ncol = W)

  bead_rois_list <- list()
  seed_rois_list <- list()
  rows <- vector("list", n_wells)

  max_outer_dist_eff <- max(2, as.numeric(max_outer_dist_px))
  snap_max_rad_px <- max(10, snap_max_radius_frac * R)
  roi_pad <- max(12L, dust_radius + trim_radius + 4L)
  core_open_r <- if (trim_radius > 0L) min(2L, trim_radius) else 0L

  for (idx in seq_along(well_ids)) {
    wid <- well_ids[idx]
    in_w <- (w_mat == wid)
    well_area <- sum(in_w)
    if (well_area < 20L) {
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

    # Tight padded ROI around well k for fast morphology, thresholding & snapping
    idx_rc <- which(in_w, arr.ind = TRUE)
    r0 <- max(1L, min(idx_rc[, 1L]) - roi_pad)
    r1 <- min(H, max(idx_rc[, 1L]) + roi_pad)
    c0 <- max(1L, min(idx_rc[, 2L]) - roi_pad)
    c1 <- min(W, max(idx_rc[, 2L]) + roi_pad)
    rh <- r1 - r0 + 1L
    rw <- c1 - c0 + 1L

    m_roi <- m[r0:r1, c0:c1, drop = FALSE]
    w_roi <- in_w[r0:r1, c0:c1, drop = FALSE]
    rr_roi <- rr[r0:r1, c0:c1, drop = FALSE]

    w_vals <- m_roi[w_roi]
    r_w <- rr_roi[w_roi]
    r_max_w <- max(r_w)
    r_min_w <- min(r_w)
    r_mid_w <- r_min_w + 0.55 * (r_max_w - r_min_w)

    # Reference fluid brightness: robust upper quantile of the well (immune to large bead packets!)
    inner_vals <- m_roi[w_roi & rr_roi <= r_mid_w]
    i_fluid_inner <- if (length(inner_vals) >= 20L) stats::quantile(inner_vals, 0.70, names = FALSE) else stats::quantile(w_vals, 0.80, names = FALSE)
    i_fluid <- max(i_fluid_inner, stats::quantile(w_vals, 0.80, names = FALSE))
    fluid_span <- i_fluid - ext_median
    well_snr <- fluid_span / ext_mad

    # Exposure-invariant normalized [0, 100] ROI clamped to bright 100 outside well_labels
    if (fluid_span > 1e-6) {
      norm_roi <- (m_roi - ext_median) * (100.0 / fluid_span)
      clamped_roi <- norm_roi
      clamped_roi[!w_roi] <- 100.0
      if (dust_radius > 0L) {
        clamped_fia <- as_fia_image(clamped_roi)
        opened_fia <- fia_filter_gray_open(clamped_fia, radius = dust_radius, shape = "disk")
        op_roi <- as.matrix(opened_fia)
        fia_release(clamped_fia)
      } else {
        op_roi <- clamped_roi
        opened_fia <- as_fia_image(op_roi)
      }
      d_k <- pmax(0, (100.0 - op_roi[w_roi]) / 100.0)
      bead_clean_mat[r0:r1, c0:c1][w_roi] <- op_roi[w_roi]
    } else {
      op_roi <- matrix(100.0, nrow = rh, ncol = rw)
      opened_fia <- NULL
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
    otsu_thr_val <- NA_real_
    area_otsu <- 0L
    area_snap <- 0L
    area_diffuse <- 0L
    area_primary <- 0L

    if (well_snr >= min_well_snr && fluid_span > eff_contrast_floor && !is.null(opened_fia)) {
      # Core candidate mask on grayscale-opened well ROI (strictly affine exposure-invariant!)
      dark_frac_roi <- (100.0 - op_roi) / 100.0
      contrast_roi <- dark_frac_roi * fluid_span
      core_m <- matrix(0L, nrow = rh, ncol = rw)
      core_m[w_roi & (contrast_roi >= eff_contrast_floor) & (dark_frac_roi >= core_dark_frac)] <- 1L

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
        dist_to_outer <- r_max_w - max(rr_roi[csel])
        if (dist_to_outer <= max_outer_dist_eff) {
          valid_cids <- c(valid_cids, cid)
          valid_areas <- c(valid_areas, sum(csel))
        }
      }
      if (length(valid_cids) > 1L && !isTRUE(allow_multi_component)) {
        best_i <- which.max(valid_areas)
        valid_cids <- valid_cids[best_i]
        valid_areas <- valid_areas[best_i]
      } else if (length(valid_cids) > 1L) {
        ord <- order(valid_areas, decreasing = TRUE)
        valid_cids <- valid_cids[ord]
        valid_areas <- valid_areas[ord]
      }

      if (length(valid_cids) > 0L) {
        bead_present <- TRUE
        all_core_roi <- (cc_mat %in% valid_cids) & w_roi
        core_intensity <- stats::median(m_roi[all_core_roi])
        contrast_ratio <- (i_fluid - core_intensity) / fluid_span
        core_med_norm <- stats::median(op_roi[all_core_roi])

        # Helper: binary threshold -> circular Open(trim_radius) -> Close(dust_radius) -> outer-arc components (NO fill_holes!)
        build_open_close_mask <- function(thr_norm, require_core_overlap = FALSE) {
          bm <- matrix(0L, nrow = rh, ncol = rw)
          bm[w_roi & (op_roi <= thr_norm)] <- 1L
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
          for (cid in unique(as.integer(cm[cm > 0L]))) {
            csel <- (cm == cid) & w_roi
            if (sum(csel) < min_area_px) next
            if (r_max_w - max(rr_roi[csel]) > max_outer_dist_eff) next
            if (require_core_overlap && !any(all_core_roi[csel])) next
            if (stats::median(op_roi[csel]) <= 60.0) keep[csel] <- TRUE
          }
          keep
        }

        # 1) Exposure-invariant normalized Otsu * otsu_mult + Open(trim_radius) -> Close(dust_radius)
        otsu_thr_val <- .fia_otsu_1d(op_roi[w_roi]) * otsu_mult
        otsu_sel_roi <- build_open_close_mask(otsu_thr_val, require_core_overlap = FALSE)
        if (!any(otsu_sel_roi)) otsu_sel_roi <- all_core_roi
        area_otsu <- as.integer(sum(otsu_sel_roi))

        # 2) Adaptive FWHM midpoint + Open(trim_radius) -> Close(dust_radius) (computed when needed)
        fwhm_sel_roi <- NULL
        if (method == "threshold_fwhm") {
          fwhm_thr <- core_med_norm + fwhm_alpha * (100.0 - core_med_norm)
          fwhm_sel_roi <- build_open_close_mask(fwhm_thr, require_core_overlap = TRUE)
          if (!any(fwhm_sel_roi)) fwhm_sel_roi <- all_core_roi
        }

        # 3) Diffuse hysteresis bead footprint (with dust closing & light arm trim; no fill_holes!)
        fringe_m <- matrix(0L, nrow = rh, ncol = rw)
        fringe_m[w_roi & (dark_frac_roi >= fringe_dark_frac)] <- 1L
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

        # 4) Auto-seed + GrayOpen blob_snap per retained outer-arc core component
        snap_union_roi <- matrix(FALSE, nrow = rh, ncol = rw)
        last_fail_status <- "snap_failed"
        total_valid_snaps <- 0L

        for (ci_idx in seq_along(valid_cids)) {
          cid <- valid_cids[ci_idx]
          comp_mat <- matrix(as.integer(cc_mat == cid), nrow = rh, ncol = rw)
          comp_fia <- as_fia_mask(comp_mat)
          dt_img <- fia_mask_distance_transform(comp_fia)
          dt_mat <- as.matrix(dt_img)
          fia_release(comp_fia); fia_release(dt_img)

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
          snap_status <- "otsu_open_close"
        } else if (method == "threshold_fwhm") {
          prim_sel_roi <- fwhm_sel_roi
          snap_status <- "fwhm_open_close"
        } else if (method == "threshold") {
          prim_sel_roi <- diff_sel_roi
          snap_status <- "threshold_mode"
        } else if (method == "blob_snap") {
          prim_sel_roi <- if (snap_ok) snap_union_roi else matrix(FALSE, nrow = rh, ncol = rw)
        } else {
          # "hybrid": prefer snapped dense core; fall back to cleaned Otsu/core mask if snap failed/leaked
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

  # Downstream bright-pixel quantile mean, shape/intensity stats, & radial localization on RAW unmodified img
  if (n_wells > 0L) {
    feats <- fia_features() + fia_feat_quantile_mean(quantile_lo, quantile_hi, name = "qmean")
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
      darkness_map = as_fia_image(darkness_mat),
      bead_clean_map = as_fia_image(bead_clean_mat),
      bead_rois = fia_roi_set(bead_rois_list),
      seed_rois = fia_roi_set(seed_rois_list),
      summary = summary_dt
    ),
    class = c("fia_well_beads_result", "fia_result", "list")
  )
}
