# Weighted Mean Background Filter & TIE Phase Retrieval Wrappers (JEX C++17 Ports)

#' Variance-Weighted Gaussian Background Estimation, Subtraction/Division & Local SNR Thresholding
#'
#' Native C++17 port of JEX `WeightedMeanFilter` / `ImageUtility.getWeightedMeanFilterImage()`.
#' Estimates a smooth background surface by down-weighting high-variance foreground pixels via
#' local standard deviation (`var_radius`) and lower-half histogram first-mode regression, then
#' computes `G(I * w) / G(w)` with a separable Gaussian kernel (`sigma = 0.4 * mean_radius`).
#'
#' @param img A 1-channel `fia_image` (or `fia_file_ref`).
#' @param operation One of `"subtract"` (default), `"background"`, `"divide"`, `"threshold"`,
#'   `"subtract_and_threshold"`, or `"divide_and_threshold"`.
#' @param mean_radius Gaussian background smoothing radius in pixels (`sigma = 0.4 * mean_radius`, default `50`).
#' @param var_radius Circular local standard deviation radius for automatic weights (default `2`).
#' @param sub_scale Inverse-variance exponent for background subtraction/division (default `2`).
#' @param thresh_scale Inverse-variance exponent for local SNR thresholding (default `0.75`).
#' @param nominal Constant offset added back after subtraction/division (default `0`).
#' @param threshold_sigma Threshold cutoff in local background SD units: `> 0` thresholds `SNR >= sigma`,
#'   `0` outputs continuous `snr` only, `< 0` thresholds variance weights directly (brightfield mode).
#' @param darkfield Dark-field intensity subtracted before division in `"divide"` modes (default `0`).
#' @param mean_outer_radius Explicit Gaussian kernel cutoff radius in pixels (`0` auto-uses `5 * sigma`).
#' @param filter_sd_zeros Logical; if `TRUE` (default), exclude `local_sd <= 0` pixels (e.g., dead/masked borders) when estimating background SD mode and MAD.
#' @param mask Optional foreground mask (`fia_mask` / `fia_labels`, where objects `> 0` get weight `1e-7`
#'   and background `0` gets weight `1.0`) OR continuous float weight `fia_image`.
#' @param invert_mask Logical; if `TRUE` and `mask` is a `fia_mask`/`fia_labels`, treats `mask > 0`
#'   as background (`weight = 1.0`) instead of foreground objects (default `FALSE`).
#' @param flat_field Optional 1-channel illumination flat-field `fia_image` (divides corrected image prior to adding `nominal`).
#' @details
#' **Operation modes (`operation`):**
#' \describe{
#'   \item{`"subtract"` (default)}{Estimates a smooth background surface `G(I * w) / G(w)` using continuous
#'     inverse-variance weights `w = 1 / (1 + (|sd - mode| / mad)^sub_scale)` (or `mask` when provided) and
#'     returns `image = (img - background) / flat_field + nominal`. Does not run thresholding (`threshold_sigma`
#'     and `thresh_scale` are unused; `snr` and `mask` are `NULL`).}
#'   \item{`"background"`}{Returns the estimated smooth weighted Gaussian background surface as both `image` and `background`.}
#'   \item{`"divide"`}{Flat-field division relative to the mean background intensity after subtracting `darkfield`,
#'     then dividing by optional `flat_field` and adding `nominal`.}
#'   \item{`"threshold"`}{Computes local background mean and local background SD weighted with `thresh_scale`
#'     (without computing the `"subtract"` image):
#'     \itemize{
#'       \item `threshold_sigma == 0`: populates continuous `snr = (img - thr_bg) / bg_sd` (`mask` is `NULL`).
#'       \item `threshold_sigma > 0`: populates both `snr` and binary `mask = (snr >= threshold_sigma)`.
#'       \item `threshold_sigma < 0`: brightfield weight-thresholding mode (`mask = (thresh_weights <= 1 / (1 + |threshold_sigma|^thresh_scale))`, `snr` is `NULL`).
#'     }}
#'   \item{`"subtract_and_threshold"`}{Runs both `"subtract"` (`image`, `background`) and `"threshold"` (`snr`, `mask`).}
#'   \item{`"divide_and_threshold"`}{Runs both `"divide"` (`image`, `background`) and `"threshold"` (`snr`, `mask`).}
#' }
#'
#' Unlike `fia_filter_tie_phase()` (which thresholds brightfield SD into a binary mask via `var_sigma`),
#' `fia_filter_weighted_mean()` uses continuous variance weights directly inside the Gaussian convolution
#' (returned in `$var_weights`).
#'
#' @return A `fia_weighted_mean_result` (`fia_result`) named list with fields `image`, `background`, `snr`, `mask`, and `var_weights`.
#' @export
fia_filter_weighted_mean <- function(
    img,
    operation = c("subtract", "background", "divide", "threshold",
                  "subtract_and_threshold", "divide_and_threshold"),
    mean_radius = 50,
    var_radius = 2,
    sub_scale = 2,
    thresh_scale = 0.75,
    nominal = 0,
    threshold_sigma = 0,
    darkfield = 0,
    mean_outer_radius = 0,
    filter_sd_zeros = TRUE,
    mask = NULL,
    invert_mask = FALSE,
    flat_field = NULL) {
  if (inherits(img, "fia_file_ref")) img <- fia_load(img)
  if (inherits(mask, "fia_file_ref")) mask <- fia_load(mask)
  if (inherits(flat_field, "fia_file_ref")) flat_field <- fia_load(flat_field)
  operation <- match.arg(operation)

  weight_img <- NULL
  temp_weight <- FALSE
  if (!is.null(mask)) {
    if (inherits(mask, "fia_image")) {
      weight_img <- mask
    } else if (inherits(mask, "fia_mask") || inherits(mask, "fia_labels") ||
               inherits(mask, "fia_roi") || inherits(mask, "fia_roi_set")) {
      # Build float weight image in C++: background = 1.0, foreground objects = 1e-7
      base_w <- fia_math_set(img[1L], if (isTRUE(invert_mask)) 1e-7 else 1.0)
      weight_img <- fia_math_set(base_w, if (isTRUE(invert_mask)) 1.0 else 1e-7, mask = mask)
      fia_release(base_w)
      temp_weight <- TRUE
    } else {
      stop("fia_filter_weighted_mean(): `mask` must be NULL, fia_mask, fia_labels, fia_roi, fia_roi_set, or fia_image.",
           call. = FALSE)
    }
  }
  on.exit(if (temp_weight && !is.null(weight_img)) fia_release(weight_img), add = TRUE)

  rfia_cpp_filter_weighted_mean(
    img,
    operation         = operation,
    mean_radius       = as.numeric(mean_radius),
    var_radius        = as.numeric(var_radius),
    sub_scale         = as.numeric(sub_scale),
    thresh_scale      = as.numeric(thresh_scale),
    nominal           = as.numeric(nominal),
    threshold_sigma   = as.numeric(threshold_sigma),
    darkfield         = as.numeric(darkfield),
    mean_outer_radius = as.numeric(mean_outer_radius),
    filter_sd_zeros   = isTRUE(filter_sd_zeros),
    custom_weights    = weight_img,
    flat_field        = flat_field
  )
}

#' Transport of Intensity Equation (TIE) Quantitative Phase Retrieval
#'
#' Native C++17 port of Zuo et al. (2014) boundary-artifact-free mirror-symmetric 2D-FFT TIE
#' phase retrieval (`TIECalculator` + `TIEPhaseCalculator`), supporting both 2-plane (`mid = NULL`)
#' and 3-plane (`mid` provided) brightfield stacks, uniform (`simple = TRUE`) and full non-uniform
#' Teague 2-Poisson (`simple = FALSE`) solvers, exact physical Tikhonov high-pass regularization
#' (`cutoff_px`), and optional post-TIE background removal (`bg_method`).
#'
#' @param lo Below-focus 1-channel brightfield `fia_image` (`Z - dz/2` or `Z - dz`; swap `lo` and `hi` to invert phase sign).
#' @param hi Above-focus 1-channel brightfield `fia_image` (`Z + dz/2` or `Z + dz`).
#' @param mid Optional in-focus 1-channel brightfield `fia_image` (for 3-plane stacks; default `NULL` = 2-plane method).
#' @param simple Logical; `TRUE` (default) uses fast uniform-illumination 1-Poisson solver; `FALSE` uses full non-uniform Teague 2-Poisson solver.
#' @param dz_um Strictly positive effective z-separation between `lo` and `hi` in microns (`> 0`; for 3-plane stacks spanning `2*step`, pass `2*step`; default `3.0`).
#' @param pixel_size_um Camera sensor pixel pitch in microns (default `6.45`).
#' @param magnification Objective magnification (sample pixel size = `pixel_size_um / magnification`; default `20.0`).
#' @param wavelength_nm Spectrally weighted brightfield wavelength in nanometers (default `600.0`).
#' @param cutoff_px Physical Tikhonov high-pass feature-size cutoff in pixels (exact half-amplitude cutoff; `<= 0` disables regularization; default `250.0`).
#' @param bg_method Post-TIE background subtraction method: `"combo_weighted"` (default, matching JEX `TIEPhaseCalculator`), `"none"`, `"rolling_ball"`, `"rbf_weighted"`, or `"var_weighted"`.
#' @param rbf_radius Rolling-ball / sliding-paraboloid radius in pixels (default `5.0`; for `bg_method = "combo_weighted"`, ~2x `var_radius`; for `"rolling_ball"` only, use a larger radius near `cutoff_px`; small paraboloid radii `0.1-0.25` also supported).
#' @param rbf_paraboloid Logical; `TRUE` (default) uses sliding paraboloid, `FALSE` uses classic hemisphere rolling ball.
#' @param rbf_presmooth Logical; `TRUE` (default) applies 3x3 mean presmoothing before rolling-ball estimation.
#' @param rbf_percentile Lowest X percent (`0..100`) of rolling-ball-subtracted pixels treated as background for `"rbf_weighted"` / `"combo_weighted"` (default `0.5`; `0` disables RBF points).
#' @param var_radius Circular local standard-deviation disk radius in pixels on `hi` (`>= 1`) for `"var_weighted"` / `"combo_weighted"` (default `4.0`).
#' @param var_sigma Signed local-SD cutoff in MAD units (`sd <= mode + var_sigma * mad`) for `"var_weighted"` / `"combo_weighted"` (default `1.0`, matching JEX `w > 0.5`; lower/negative values restrict the background mask to quieter pixels, higher values expand it).
#' @param filter_sd_zeros Logical; if `TRUE` (default), exclude `local_sd <= 0` pixels (e.g., dead/masked borders) when estimating background SD mode and MAD.
#' @param decay_radius Power-decay convolution half-weight radius `R` in pixels for weighted background interpolation (`1 / (1 + (r / R)^p)`, default `5.0`).
#' @param decay_power Power-decay convolution exponent `p` (default `3.5`).
#' @param opts Optional JSON/list overrides for rarely changed parameters such as `intensity_floor_frac` (default `0.001`; build with `fia_opts(fia_filter_tie_phase)`).
#' @details
#' **Stage 1 -- TIE Phase Retrieval:**
#' Solves the Transport of Intensity Equation \eqn{\nabla \cdot (I_0 \nabla \phi) = -k\,\partial_z I} directly on
#' the raw positive brightfield planes (`lo`, `hi`, and optional `mid`) via mirror-symmetric 2D FFT (exact
#' Neumann zero-flux boundary conditions) with physical Tikhonov high-pass regularization at `cutoff_px`
#' (half-amplitude cutoff; `0` disables regularization). Higher-refractive-index features (e.g., nuclei, glass
#' microlenses) yield positive phase shifts in radians; raw TIE phase has zero global mean (`DC = 0`).
#'
#' **Stage 2 -- Post-TIE Background Removal (`bg_method`):**
#' Runs strictly *after* the TIE solver to remove residual low-frequency phase drift/clouding (`output = phase - background`):
#' \describe{
#'   \item{`"none"`}{Returns the raw unsubtracted zero-mean TIE phase (`background`, `bg_mask`, `var_weights`, `var_mask`, and `rbf_mask` are `NULL`).}
#'   \item{`"rolling_ball"`}{Directly subtracts the lower-envelope sliding paraboloid (`rbf_paraboloid = TRUE`) or
#'     hemisphere rolling ball (`rbf_paraboloid = FALSE`) of `phase` (`rbf_radius`, `rbf_presmooth`). Pins narrow
#'     bare-glass crevices and zero-padded borders near `0`, making it effective on confluent monolayers when
#'     `rbf_radius` exceeds cell diameter. Because it is a lower-envelope operator, genuinely negative features
#'     (e.g., low-index vacuoles) can pull the envelope down and elevate surrounding cytoplasm.}
#'   \item{`"rbf_weighted"`}{Two-stage valley-anchored interpolation: runs a small-radius rolling-ball subtraction on
#'     `phase` **only** to locate the lowest `rbf_percentile`\% of pixels as binary background anchors (`rbf_mask`),
#'     then discards the rolling-ball surface and fits a smooth background directly to the original `phase` via
#'     normalized power-law decay FFT convolution
#'     \eqn{\mathrm{BG} = (\mathrm{phase} \cdot W) * K / (W * K)} with \eqn{K(r) = 1 / (1 + (r / R)^p)}
#'     (`decay_radius`, `decay_power`). Does **not** compute brightfield local SD (`var_radius`, `var_sigma`, and
#'     `filter_sd_zeros` are unused).}
#'   \item{`"var_weighted"`}{Builds a binary background anchor mask (`var_mask`) purely from brightfield flatness on
#'     `hi`: computes circular local SD (`var_radius`), estimates background SD mode and MAD (excluding `local_sd <= 0`
#'     when `filter_sd_zeros = TRUE`), selects pixels with `0 < sd <= mode + var_sigma * mad` (`var_sigma = 1`
#'     matches `var_weights > 0.5`), and applies disk morphological opening (`radius = 2 * var_radius`), then runs
#'     the same normalized power-law decay FFT interpolation on `phase`. Because `var_mask` is independent of phase
#'     sign, it centers flat glass around `0` while preserving genuinely negative features (such as vacuoles). Does
#'     **not** use rolling-ball parameters.}
#'   \item{`"combo_weighted"` (default)}{Takes the logical OR union of both binary masks (`bg_mask = var_mask | rbf_mask`)
#'     before normalized power-law decay FFT interpolation. Combines zero-centered flat-glass anchoring from
#'     `var_mask` in open background regions with sparse `rbf_mask` valley tie-down pins across wide confluent
#'     cell clusters.}
#' }
#'
#' **`cutoff_px` vs. `decay_radius`:**
#' \describe{
#'   \item{`cutoff_px` (Stage 1, unmasked)}{Operates inside the TIE Fourier inverse Laplacian across the **entire
#'     image** (cells and background alike) to suppress \eqn{1/f^2} low-frequency clouding at wavelengths larger than
#'     `cutoff_px` (50\% attenuation at spatial period `cutoff_px`). Keep `cutoff_px` well above your largest cell
#'     diameter (e.g., `200-500` px) so real cell phase is not attenuated or surrounded by negative halos.}
#'   \item{`decay_radius` (Stage 2, masked by `bg_mask`)}{Sets the half-weight distance \eqn{R} in
#'     \eqn{K(r) = 1 / (1 + (r / R)^p)} used to interpolate `background` **exclusively from `bg_mask == 1` anchor
#'     pixels** (used by `"rbf_weighted"`, `"var_weighted"`, and `"combo_weighted"`). Because cells have weight `0`,
#'     a small `decay_radius` (e.g., `5-15` px) tracks local glass undulations and anchors cell interiors tightly to
#'     the nearest perimeter glass without flattening cells, whereas a larger `decay_radius` (e.g., `20-50` px)
#'     produces a smoother, stiffer background blended across wider regions.}
#' }
#'
#' @return A `fia_tie_result` (`fia_result`) named list with fields `phase` (radians), `background`, `bg_mask`, `var_weights`, `var_mask`, and `rbf_mask` (unused fields for a given `bg_method` are `NULL`).
#' @export
fia_filter_tie_phase <- function(
    lo,
    hi,
    mid = NULL,
    simple = TRUE,
    dz_um = 3.0,
    pixel_size_um = 6.45,
    magnification = 20.0,
    wavelength_nm = 600.0,
    cutoff_px = 250.0,
    bg_method = c("combo_weighted", "none", "rolling_ball", "rbf_weighted", "var_weighted"),
    rbf_radius = 5.0,
    rbf_paraboloid = TRUE,
    rbf_presmooth = TRUE,
    rbf_percentile = 0.5,
    var_radius = 4.0,
    var_sigma = 1.0,
    filter_sd_zeros = TRUE,
    decay_radius = 5.0,
    decay_power = 3.5,
    opts = NULL) {
  if (inherits(lo, "fia_file_ref")) lo <- fia_load(lo)
  if (inherits(hi, "fia_file_ref")) hi <- fia_load(hi)
  if (inherits(mid, "fia_file_ref")) mid <- fia_load(mid)
  bg_method <- match.arg(bg_method)

  cfg <- if (is.list(opts)) opts else if (is.character(opts)) fia_from_json(opts) else list()
  if (is.null(cfg$simple) || !missing(simple)) cfg$simple <- isTRUE(simple)
  if (is.null(cfg$dz_um) || !missing(dz_um)) cfg$dz_um <- as.numeric(dz_um)
  if (is.null(cfg$pixel_size_um) || !missing(pixel_size_um)) cfg$pixel_size_um <- as.numeric(pixel_size_um)
  if (is.null(cfg$magnification) || !missing(magnification)) cfg$magnification <- as.numeric(magnification)
  if (is.null(cfg$wavelength_nm) || !missing(wavelength_nm)) cfg$wavelength_nm <- as.numeric(wavelength_nm)
  if (is.null(cfg$cutoff_px) || !missing(cutoff_px)) cfg$cutoff_px <- as.numeric(cutoff_px)
  if (is.null(cfg$bg_method) || !missing(bg_method)) cfg$bg_method <- bg_method
  if (is.null(cfg$rbf_radius) || !missing(rbf_radius)) cfg$rbf_radius <- as.numeric(rbf_radius)
  if (is.null(cfg$rbf_paraboloid) || !missing(rbf_paraboloid)) cfg$rbf_paraboloid <- isTRUE(rbf_paraboloid)
  if (is.null(cfg$rbf_presmooth) || !missing(rbf_presmooth)) cfg$rbf_presmooth <- isTRUE(rbf_presmooth)
  if (is.null(cfg$rbf_percentile) || !missing(rbf_percentile)) cfg$rbf_percentile <- as.numeric(rbf_percentile)
  if (is.null(cfg$var_radius) || !missing(var_radius)) cfg$var_radius <- as.numeric(var_radius)
  if (is.null(cfg$var_sigma) || !missing(var_sigma)) cfg$var_sigma <- as.numeric(var_sigma)
  if (is.null(cfg$filter_sd_zeros) || !missing(filter_sd_zeros)) cfg$filter_sd_zeros <- isTRUE(filter_sd_zeros)
  if (is.null(cfg$decay_radius) || !missing(decay_radius)) cfg$decay_radius <- as.numeric(decay_radius)
  if (is.null(cfg$decay_power) || !missing(decay_power)) cfg$decay_power <- as.numeric(decay_power)

  rfia_cpp_filter_tie_phase(lo, hi, mid, cfg)
}
