# Clean, "Dumb" Image-Space Snap Tools with Top-Level Real Physical Knobs
# Internal solver constants stay tucked inside `opts<json = NULL>` (discoverable via `fia_opts()` / `fia_get_params()`).

.merge_snap_opts <- function(opts, overrides) {
  base_list <- if (is.null(opts)) {
    list()
  } else if (is.character(opts) && length(opts) == 1L) {
    jsonlite::fromJSON(opts, simplifyVector = TRUE)
  } else if (is.list(opts)) {
    unclass(opts)
  } else {
    stop("`opts` must be a named R list, a JSON string, a fia_opts() object, or NULL")
  }
  for (nm in names(overrides)) {
    base_list[[nm]] <- overrides[[nm]]
  }
  if (length(base_list) == 0L) NULL else base_list
}

# ============================================================================
# Blob & Circle Snapping (Image Pixel Space; Scale-Invariant Across [0..1] / 8-bit / 16-bit)
# ============================================================================

#' Snap a Smooth Closed Blob Boundary Outward from an Interior Seed Point
#'
#' @param img Single-channel `fia_image(1ch)` (any intensity range: `[0..1]`, `[0..255]`, or 16-bit).
#' @param seed Interior seed point `c(x, y)<num>` in `(0, 0)` upper-left pixel coordinates.
#' @param polarity Starting-region contrast polarity: `"start_any"`, `"start_light"` (light->dark), or `"start_dark"` (dark->light).
#' @param max_radius Maximum search radius from `seed` in pixels (default `150`).
#' @param handle_spacing Control-point spacing / boundary smoothness in pixels (default `12`; smaller = sharper corners).
#' @param grad_sigma Edge smoothing Gaussian sigma in pixels (default `1.1`).
#' @param opts Optional advanced solver overrides (`json`: named R `list(...)`, JSON string, or `fia_opts(fia_snap_blob_from_seed)`).
#' @return A named `fia_result` list (`valid`, `contour_img`, `control_points_img`, `centroid_img`, `area`, `perimeter`, `circularity`, ...).
#' @export
fia_snap_blob_from_seed <- function(img,
                                    seed,
                                    polarity = "start_any",
                                    max_radius = 150,
                                    handle_spacing = 12,
                                    grad_sigma = 1.1,
                                    opts = NULL) {
  ov <- list()
  if (!missing(polarity)) ov$polarity <- polarity
  if (!missing(max_radius)) ov$max_radius <- max_radius
  if (!missing(handle_spacing)) ov$handle_spacing <- handle_spacing
  if (!missing(grad_sigma)) ov$grad_sigma <- grad_sigma
  rfia_cpp_snap_blob_from_seed(img, seed, .merge_snap_opts(opts, ov))
}

#' Snap a Smooth Closed Blob Boundary Starting from a Circle ROI
#'
#' @param img Single-channel `fia_image(1ch)`.
#' @param center Circle center `c(x, y)<num>`.
#' @param radius Initial circle radius in pixels.
#' @param outward Logical: `TRUE` expands outward from an interior circle; `FALSE` cinches inward from an enclosing circle.
#' @param polarity Contrast polarity: `"start_any"`, `"start_light"`, or `"start_dark"`.
#' @param handle_spacing Control-point spacing / boundary smoothness in pixels (default `12`).
#' @param grad_sigma Edge smoothing Gaussian sigma in pixels (default `1.1`).
#' @param opts Optional advanced solver overrides (`json`, built via `fia_opts(fia_snap_blob_from_circle)`).
#' @return A named `fia_result` list (`valid`, `contour_img`, `centroid_img`, `area`, ...).
#' @export
fia_snap_blob_from_circle <- function(img,
                                      center,
                                      radius,
                                      outward = TRUE,
                                      polarity = "start_any",
                                      handle_spacing = 12,
                                      grad_sigma = 1.1,
                                      opts = NULL) {
  ov <- list()
  if (!missing(outward)) ov$outward <- outward
  if (!missing(polarity)) ov$polarity <- polarity
  if (!missing(handle_spacing)) ov$handle_spacing <- handle_spacing
  if (!missing(grad_sigma)) ov$grad_sigma <- grad_sigma
  rfia_cpp_snap_blob_from_circle(img, center, radius, .merge_snap_opts(opts, ov))
}

#' Snap a Smooth Closed Blob Boundary Starting from an Initial Closed Contour
#'
#' @param img Single-channel `fia_image(1ch)`.
#' @param init_contour Closed contour points `dt(x<num>, y<num>)` or Nx2 numeric matrix.
#' @param outward Logical: `TRUE` expands outward; `FALSE` cinches inward.
#' @param polarity Contrast polarity: `"start_any"`, `"start_light"`, or `"start_dark"`.
#' @param handle_spacing Control-point spacing / boundary smoothness in pixels (default `12`).
#' @param grad_sigma Edge smoothing Gaussian sigma in pixels (default `1.1`).
#' @param opts Optional advanced solver overrides (`json`, built via `fia_opts(fia_snap_blob_from_contour)`).
#' @return A named `fia_result` list (`valid`, `contour_img`, `centroid_img`, `area`, ...).
#' @export
fia_snap_blob_from_contour <- function(img,
                                       init_contour,
                                       outward = TRUE,
                                       polarity = "start_any",
                                       handle_spacing = 12,
                                       grad_sigma = 1.1,
                                       opts = NULL) {
  ov <- list()
  if (!missing(outward)) ov$outward <- outward
  if (!missing(polarity)) ov$polarity <- polarity
  if (!missing(handle_spacing)) ov$handle_spacing <- handle_spacing
  if (!missing(grad_sigma)) ov$grad_sigma <- grad_sigma
  rfia_cpp_snap_blob_from_contour(img, init_contour, .merge_snap_opts(opts, ov))
}

#' Snap a Smooth Closed Blob Boundary Starting from a Bounding Box ROI
#'
#' @param img Single-channel `fia_image(1ch)`.
#' @param roi Bounding box `c(x, y, width, height)<int>` or `list(x=, y=, width=, height=)`.
#' @param outward Logical: `TRUE` expands outward; `FALSE` cinches inward.
#' @param polarity Contrast polarity: `"start_any"`, `"start_light"`, or `"start_dark"`.
#' @param handle_spacing Control-point spacing / boundary smoothness in pixels (default `12`).
#' @param grad_sigma Edge smoothing Gaussian sigma in pixels (default `1.1`).
#' @param opts Optional advanced solver overrides (`json`, built via `fia_opts(fia_snap_blob_from_box)`).
#' @return A named `fia_result` list (`valid`, `contour_img`, `centroid_img`, `area`, ...).
#' @export
fia_snap_blob_from_box <- function(img,
                                   roi,
                                   outward = TRUE,
                                   polarity = "start_any",
                                   handle_spacing = 12,
                                   grad_sigma = 1.1,
                                   opts = NULL) {
  ov <- list()
  if (!missing(outward)) ov$outward <- outward
  if (!missing(polarity)) ov$polarity <- polarity
  if (!missing(handle_spacing)) ov$handle_spacing <- handle_spacing
  if (!missing(grad_sigma)) ov$grad_sigma <- grad_sigma
  rfia_cpp_snap_blob_from_box(img, roi, .merge_snap_opts(opts, ov))
}

#' Snap an Exact 3-DOF Circle `(cx, cy, R)` Outward or Inward onto a Circular Object
#'
#' @param img Single-channel `fia_image(1ch)`.
#' @param center Initial center `c(x, y)<num>`.
#' @param radius Initial radius in pixels (`0` expands outward from `center`).
#' @param outward Logical: `TRUE` expands outward from inside; `FALSE` cinches inward from an enclosing circle.
#' @param polarity Contrast polarity: `"start_any"`, `"start_light"`, or `"start_dark"`.
#' @param max_radius Maximum search radius in pixels when expanding outward (default `150`).
#' @param grad_sigma Edge smoothing Gaussian sigma in pixels (default `1.1`).
#' @param opts Optional advanced solver overrides (`json`, built via `fia_opts(fia_snap_circle)`).
#' @return A named `fia_result` list (`valid`, `circle_center_img`, `circle_radius`, `circle_rmse`, `inlier_fraction`, `contour_img`, ...).
#' @export
fia_snap_circle <- function(img,
                            center,
                            radius = 0,
                            outward = TRUE,
                            polarity = "start_any",
                            max_radius = 150,
                            grad_sigma = 1.1,
                            opts = NULL) {
  ov <- list()
  if (!missing(polarity)) ov$polarity <- polarity
  if (!missing(max_radius)) ov$max_radius <- max_radius
  if (!missing(grad_sigma)) ov$grad_sigma <- grad_sigma
  rfia_cpp_snap_circle(img, center, radius, outward, .merge_snap_opts(opts, ov))
}

# ============================================================================
# Straight-Edge, Corridor & Four-Sided Snapping (Image Pixel Space)
# ============================================================================

#' Snap a Single Straight Line Outward onto an Image Edge
#'
#' @param img Single-channel `fia_image(1ch)`.
#' @param guess_p0,guess_p1 Start and end points `c(x, y)<num>` of the initial guess segment.
#' @param search_dir Search normal direction: `+1` (right-hand normal) or `-1` (left-hand normal).
#' @param polarity Contrast polarity: `"start_any"`, `"start_light"`, or `"start_dark"`.
#' @param max_offset Maximum outward search distance in pixels (default `25`).
#' @param max_angle_deg Allowed angular tilt search range in degrees (default `10`).
#' @param nearest_edge Logical: `TRUE` stops at first consensus edge outward; `FALSE` selects global strongest edge.
#' @param opts Optional advanced solver overrides (`json`, built via `fia_opts(fia_snap_single_edge)`).
#' @return A named `fia_result` list (`valid`, `offset`, `angle_deg`, `p0_img`, `p1_img`, `edge_strength`, ...).
#' @export
fia_snap_single_edge <- function(img,
                                 guess_p0,
                                 guess_p1,
                                 search_dir = 1L,
                                 polarity = "start_any",
                                 max_offset = 25,
                                 max_angle_deg = 10,
                                 nearest_edge = TRUE,
                                 opts = NULL) {
  ov <- list(max_offset = max_offset)
  if (!missing(polarity)) ov$polarity <- polarity
  if (!missing(max_angle_deg)) ov$max_angle_deg <- max_angle_deg
  if (!missing(nearest_edge)) ov$nearest_edge <- nearest_edge
  if (!is.null(opts)) {
    # Respect explicit max_offset inside opts if user didn't pass top-level max_offset
    if (missing(max_offset)) ov$max_offset <- NULL
  }
  rfia_cpp_snap_single_edge(img, guess_p0, guess_p1, as.integer(search_dir), .merge_snap_opts(opts, ov))
}

#' Snap Two Opposing Corridor Walls Outward from a Centerline Guess
#'
#' @param img Single-channel `fia_image(1ch)`.
#' @param guess_p0,guess_p1 Start and end points `c(x, y)<num>` of the corridor centerline guess.
#' @param polarity Contrast polarity: `"start_any"`, `"start_light"`, or `"start_dark"`.
#' @param max_offset Maximum outward search distance in pixels (default `25`).
#' @param max_angle_deg Allowed angular tilt search range in degrees (default `10`).
#' @param parallel Logical: `TRUE` co-optimizes a shared parallel slope across left & right walls.
#' @param nearest_edge Logical: `TRUE` stops at first consensus edge outward.
#' @param opts Optional advanced solver overrides (`json`, built via `fia_opts(fia_snap_corridor_edges)`).
#' @return A named `fia_result` list (`valid`, `left`, `right`, `width`, `mid_angle_deg`, `mid_p0_img`, `mid_p1_img`, ...).
#' @export
fia_snap_corridor_edges <- function(img,
                                    guess_p0,
                                    guess_p1,
                                    polarity = "start_any",
                                    max_offset = 25,
                                    max_angle_deg = 10,
                                    parallel = FALSE,
                                    nearest_edge = TRUE,
                                    opts = NULL) {
  ov <- list(max_offset = max_offset)
  if (!missing(polarity)) ov$polarity <- polarity
  if (!missing(max_angle_deg)) ov$max_angle_deg <- max_angle_deg
  if (!missing(parallel)) ov$parallel <- parallel
  if (!missing(nearest_edge)) ov$nearest_edge <- nearest_edge
  if (!is.null(opts) && missing(max_offset)) ov$max_offset <- NULL
  rfia_cpp_snap_corridor_edges(img, guess_p0, guess_p1, .merge_snap_opts(opts, ov))
}

#' Snap Four Sides of a Quad, Parallelogram, or Rectangle onto Image Edges
#'
#' @param img Single-channel `fia_image(1ch)`.
#' @param guess Initial guess as a Rect `c(x, y, w, h)<int>`, a 4-point quad `dt(x<num>, y<num>)[4]` (`[TL, TR, BL, BR]`), or a BoxGuess `list(...)`.
#' @param constraint Geometric constraint: `"free_quad"` (8 DOF), `"parallelogram"` (6 DOF), or `"rectangle"` (5 DOF).
#' @param polarity Contrast polarity: `"start_any"`, `"start_light"`, or `"start_dark"`.
#' @param max_offset Maximum outward search distance in pixels (default `25`).
#' @param max_angle_deg Allowed angular tilt search range in degrees (default `10`).
#' @param opts Optional advanced solver overrides (`json`, applied to Axis 1 or both axes).
#' @param opts_axis2 Optional separate advanced solver overrides (`json`) for Axis 2 (left/right walls).
#' @param span_frac Inset fraction for centerline spans when deriving from Rect/Quad (default `0.72`).
#' @return A named `fia_result` list (`valid`, `corners_img`, `center_img`, `length_axis1`, `width_axis2`, `angle_axis1_deg`, ...).
#' @export
fia_snap_four_side_edges <- function(img,
                                     guess,
                                     constraint = "free_quad",
                                     polarity = "start_any",
                                     max_offset = 25,
                                     max_angle_deg = 10,
                                     opts = NULL,
                                     opts_axis2 = NULL,
                                     span_frac = 0.72) {
  ov <- list(max_offset = max_offset)
  if (!missing(polarity)) ov$polarity <- polarity
  if (!missing(max_angle_deg)) ov$max_angle_deg <- max_angle_deg
  if (!is.null(opts) && missing(max_offset)) ov$max_offset <- NULL
  c1 <- .merge_snap_opts(opts, ov)
  c2 <- if (!is.null(opts_axis2)) {
    ov2 <- ov
    if (missing(max_offset)) ov2$max_offset <- NULL
    .merge_snap_opts(opts_axis2, ov2)
  } else {
    NULL
  }
  rfia_cpp_snap_four_side_edges(img, guess, constraint, c1, c2, span_frac)
}

#' Snap an 8-DOF Free Quadrilateral onto Image Edges
#' @inheritParams fia_snap_four_side_edges
#' @export
fia_snap_quad_edges <- function(img, guess, polarity = "start_any", max_offset = 25,
                                max_angle_deg = 10, opts = NULL, opts_axis2 = NULL, span_frac = 0.72) {
  mc <- match.call()
  mc[[1L]] <- quote(fia_snap_four_side_edges)
  mc$constraint <- "free_quad"
  eval(mc, envir = parent.frame())
}

#' Snap a 6-DOF Parallelogram onto Image Edges
#' @inheritParams fia_snap_four_side_edges
#' @export
fia_snap_parallelogram_edges <- function(img, guess, polarity = "start_any", max_offset = 25,
                                         max_angle_deg = 10, opts = NULL, opts_axis2 = NULL, span_frac = 0.72) {
  mc <- match.call()
  mc[[1L]] <- quote(fia_snap_four_side_edges)
  mc$constraint <- "parallelogram"
  eval(mc, envir = parent.frame())
}

#' Snap a 5-DOF Rectangle onto Image Edges
#' @inheritParams fia_snap_four_side_edges
#' @export
fia_snap_rectangle_edges <- function(img, guess, polarity = "start_any", max_offset = 25,
                                     max_angle_deg = 10, opts = NULL, opts_axis2 = NULL, span_frac = 0.72) {
  mc <- match.call()
  mc[[1L]] <- quote(fia_snap_four_side_edges)
  mc$constraint <- "rectangle"
  eval(mc, envir = parent.frame())
}
