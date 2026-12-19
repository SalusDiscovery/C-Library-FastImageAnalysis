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
#' @param filter_sd_zeros Logical; if `TRUE`, exclude `local_sd <= 0` pixels (e.g., dead/masked borders) when estimating background SD mode and MAD (default `FALSE`).
#' @param mask Optional foreground mask (`fia_mask` / `fia_labels`, where objects `> 0` get weight `1e-7`
#'   and background `0` gets weight `1.0`) OR continuous float weight `fia_image`.
#' @param invert_mask Logical; if `TRUE` and `mask` is a `fia_mask`/`fia_labels`, treats `mask > 0`
#'   as background (`weight = 1.0`) instead of foreground objects (default `FALSE`).
#' @param flat_field Optional 1-channel illumination flat-field `fia_image` (divides corrected image prior to adding `nominal`).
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
    filter_sd_zeros = FALSE,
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
#' @param filter_sd_zeros Logical; if `TRUE`, exclude `local_sd <= 0` pixels (e.g., dead/masked borders) when estimating background SD mode and MAD (default `FALSE`).
#' @param decay_radius Power-decay convolution half-weight radius `R` in pixels for weighted background interpolation (`1 / (1 + (r / R)^p)`, default `5.0`).
#' @param decay_power Power-decay convolution exponent `p` (default `3.5`).
#' @param opts Optional JSON/list overrides for rarely changed parameters such as `intensity_floor_frac` (default `0.001`; build with `fia_opts(fia_filter_tie_phase)`).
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
    filter_sd_zeros = FALSE,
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
