# Native C++17 Grayscale & Multi-Channel Pixelwise Image Math (`fia_math_*`)

.fia_ensure_image <- function(x, fn_name = "fia_math_*") {
  if (inherits(x, "fia_file_ref")) x <- fia_load(x)
  if (!inherits(x, "fia_image")) {
    stop(fn_name, "() expects a `fia_image` object (got '",
         paste(class(x), collapse = "/"), "').", call. = FALSE)
  }
  x
}

.fia_math_binary_dispatch <- function(img, b, op, param2 = 0.0) {
  fn_name <- paste0("fia_math_", op)
  img <- .fia_ensure_image(img, fn_name)
  if (inherits(b, "fia_file_ref")) b <- fia_load(b)
  nms <- names(img)
  nc <- length(img)

  if (inherits(b, "fia_image")) {
    nb <- length(b)
    if (nb != 1L && nb != nc) {
      stop(fn_name, "(): channel count mismatch (", nc, " vs ", nb,
           "). Second image must be 1-channel or match the channel count of `img`.", call. = FALSE)
    }
    if (nc == 1L) {
      out <- rfia_cpp_math_binary_image(img, b, op, as.numeric(param2))
      names(out) <- nms[1L]
      return(out)
    }
    chs <- vector("list", nc)
    for (i in seq_len(nc)) {
      bi <- if (nb == 1L) b else b[i]
      chs[[i]] <- rfia_cpp_math_binary_image(img[i], bi, op, as.numeric(param2))
    }
    names(chs) <- nms
    return(fia_combine(chs))
  }

  if (!is.numeric(b) || (length(b) != 1L && length(b) != nc)) {
    stop(fn_name, "(): second argument `b` must be a numeric scalar, a per-channel numeric vector of length ",
         nc, ", or a `fia_image`.", call. = FALSE)
  }
  if (nc == 1L) {
    out <- rfia_cpp_math_binary_scalar(img, op, as.numeric(b[1L]), as.numeric(param2))
    names(out) <- nms[1L]
    return(out)
  }
  chs <- vector("list", nc)
  for (i in seq_len(nc)) {
    val_i <- if (length(b) == 1L) b[1L] else b[i]
    chs[[i]] <- rfia_cpp_math_binary_scalar(img[i], op, as.numeric(val_i), as.numeric(param2))
  }
  names(chs) <- nms
  fia_combine(chs)
}

.fia_math_unary_dispatch <- function(img, op, param1 = 0.0, param2 = 0.0, param3 = 0.0) {
  fn_name <- paste0("fia_math_", op)
  img <- .fia_ensure_image(img, fn_name)
  nms <- names(img)
  nc <- length(img)
  if (nc == 1L) {
    out <- rfia_cpp_math_unary(img, op, as.numeric(param1), as.numeric(param2), as.numeric(param3))
    names(out) <- nms[1L]
    return(out)
  }
  chs <- vector("list", nc)
  for (i in seq_len(nc)) {
    chs[[i]] <- rfia_cpp_math_unary(img[i], op, as.numeric(param1), as.numeric(param2), as.numeric(param3))
  }
  names(chs) <- nms
  fia_combine(chs)
}

# ============================================================================
# Binary Image Math (Scalar OR Pixelwise Image Operand)
# ============================================================================

#' Pixelwise Image Addition (`img + b`)
#'
#' Adds a numeric scalar (or per-channel vector) or another `fia_image` to `img`.
#' Works on both 1-channel and multi-channel RGB `fia_image` objects.
#'
#' @param img A `fia_image` (1-channel or multi-channel).
#' @param b Numeric scalar (or per-channel vector) or a `fia_image`.
#' @return A float32 `fia_image` with the same dimensions and channel names as `img`.
#' @export
fia_math_add <- function(img, b) {
  .fia_math_binary_dispatch(img, b, "add")
}

#' Pixelwise Image Subtraction (`img - b`)
#'
#' Subtracts a numeric scalar (or per-channel vector) or another `fia_image` from `img`.
#'
#' @param img A `fia_image` (1-channel or multi-channel).
#' @param b Numeric scalar (or per-channel vector) or a `fia_image`.
#' @return A float32 `fia_image`.
#' @export
fia_math_subtract <- function(img, b) {
  .fia_math_binary_dispatch(img, b, "subtract")
}

#' Pixelwise Image Multiplication (`img * b`)
#'
#' Multiplies `img` by a numeric scalar (or per-channel vector) or another `fia_image`.
#'
#' @param img A `fia_image` (1-channel or multi-channel).
#' @param b Numeric scalar (or per-channel vector) or a `fia_image`.
#' @return A float32 `fia_image`.
#' @export
fia_math_multiply <- function(img, b) {
  .fia_math_binary_dispatch(img, b, "multiply")
}

#' Pixelwise Safe Image Division (`img / b`)
#'
#' Divides `img` by a numeric scalar or another `fia_image`, substituting `div_zero`
#' wherever the divisor equals `0`.
#'
#' @param img A `fia_image` (1-channel or multi-channel).
#' @param b Numeric scalar (or per-channel vector) or a `fia_image`.
#' @param div_zero Numeric replacement value where `b == 0` (default `0`).
#' @return A float32 `fia_image`.
#' @export
fia_math_divide <- function(img, b, div_zero = 0) {
  .fia_math_binary_dispatch(img, b, "divide", param2 = div_zero)
}

#' Pixelwise Minimum (`min(img, b)`)
#'
#' Computes pixelwise minimum against a numeric scalar (upper cap) or another `fia_image`.
#'
#' @param img A `fia_image` (1-channel or multi-channel).
#' @param b Numeric scalar (or per-channel vector) or a `fia_image`.
#' @return A float32 `fia_image`.
#' @export
fia_math_min <- function(img, b) {
  .fia_math_binary_dispatch(img, b, "min")
}

#' Pixelwise Maximum (`max(img, b)`)
#'
#' Computes pixelwise maximum against a numeric scalar (lower floor) or another `fia_image`.
#'
#' @param img A `fia_image` (1-channel or multi-channel).
#' @param b Numeric scalar (or per-channel vector) or a `fia_image`.
#' @return A float32 `fia_image`.
#' @export
fia_math_max <- function(img, b) {
  .fia_math_binary_dispatch(img, b, "max")
}

#' Pixelwise Average (`0.5 * (img + b)`)
#'
#' Averages `img` with a numeric scalar or another `fia_image`.
#'
#' @param img A `fia_image` (1-channel or multi-channel).
#' @param b Numeric scalar (or per-channel vector) or a `fia_image`.
#' @return A float32 `fia_image`.
#' @export
fia_math_average <- function(img, b) {
  .fia_math_binary_dispatch(img, b, "average")
}

#' Pixelwise Absolute Difference (`|img - b|`)
#'
#' Computes the absolute difference between `img` and a numeric scalar or another `fia_image`.
#'
#' @param img A `fia_image` (1-channel or multi-channel).
#' @param b Numeric scalar (or per-channel vector) or a `fia_image`.
#' @return A float32 `fia_image`.
#' @export
fia_math_difference <- function(img, b) {
  .fia_math_binary_dispatch(img, b, "difference")
}

#' Clamp Image Pixel Values to `[lo, hi]`
#'
#' @param img A `fia_image` (1-channel or multi-channel).
#' @param lo Lower bound.
#' @param hi Upper bound.
#' @return A float32 `fia_image` with pixels clamped to `[lo, hi]`.
#' @export
fia_math_clamp <- function(img, lo, hi) {
  img <- .fia_ensure_image(img, "fia_math_clamp")
  nms <- names(img)
  nc <- length(img)
  if (nc == 1L) {
    out <- rfia_cpp_math_binary_scalar(img, "clamp", as.numeric(lo), as.numeric(hi))
    names(out) <- nms[1L]
    return(out)
  }
  chs <- lapply(seq_len(nc), function(i) rfia_cpp_math_binary_scalar(img[i], "clamp", as.numeric(lo), as.numeric(hi)))
  names(chs) <- nms
  fia_combine(chs)
}

# ============================================================================
# Unary / Single-Parameter Image Math
# ============================================================================

#' Pixelwise Absolute Value (`|img|`)
#'
#' @param img A `fia_image` (1-channel or multi-channel).
#' @return A float32 `fia_image`.
#' @export
fia_math_abs <- function(img) {
  .fia_math_unary_dispatch(img, "abs")
}

#' Pixelwise Gamma Transform with Automatic Type-Aware Default Range
#'
#' Applies `lo + clamp((img - lo) / (hi - lo), 0, 1)^gamma * (hi - lo)`.
#' When `min_val` or `max_val` is `NULL`:
#' - For 8-bit images (`dtype` `"u8"` / `"rgb8"` / `"rgba8"` or loaded from an 8-bit PNG/JPEG/TIFF
#'   with `bit_depth == 8`), defaults to the 8-bit type range `[0, 255]`.
#' - For 16-bit images (`bit_depth == 16`), defaults to the 16-bit type range `[0, 65535]`.
#' - For float32 images (e.g. 32-bit TIFFs, matrices, filtered/computed images), defaults to
#'   the actual finite `[min(img), max(img)]` of the image.
#'
#' @param img A `fia_image` (1-channel or multi-channel).
#' @param gamma Positive numeric gamma exponent (e.g., `0.5` brightens midtones, `2.0` darkens midtones).
#' @param min_val Optional numeric lower range bound (`NULL` uses image-type default or `min(img)`).
#' @param max_val Optional numeric upper range bound (`NULL` uses image-type default or `max(img)`).
#' @return A float32 `fia_image`.
#' @export
fia_math_gamma <- function(img, gamma, min_val = NULL, max_val = NULL) {
  img <- .fia_ensure_image(img, "fia_math_gamma")
  meta <- fia_meta(img)
  dt <- tolower(as.character(meta$dtype %||% "f32"))
  bd <- as.integer(meta$bit_depth %||% 0L)
  is_u8_handle <- length(img) >= 1L && inherits(unclass(img)[[1L]], "fia_channel_u8")

  type_lo <- NA_real_
  type_hi <- NA_real_
  if (is_u8_handle || dt %in% c("u8", "rgb8", "rgba8") || identical(bd, 8L)) {
    type_lo <- 0.0
    type_hi <- 255.0
  } else if (dt %in% c("u16", "rgb16") || identical(bd, 16L)) {
    type_lo <- 0.0
    type_hi <- 65535.0
  } else if (is.null(min_val) || is.null(max_val)) {
    # Float32 image: compute actual finite [min, max] across channels (preserves color ratios for multi-ch)
    lo_acc <- Inf
    hi_acc <- -Inf
    for (i in seq_len(length(img))) {
      mm <- rfia_cpp_image_minmax(img[i])
      if (is.finite(mm["min"]) && mm["min"] < lo_acc) lo_acc <- mm["min"]
      if (is.finite(mm["max"]) && mm["max"] > hi_acc) hi_acc <- mm["max"]
    }
    if (is.finite(lo_acc)) type_lo <- lo_acc
    if (is.finite(hi_acc)) type_hi <- hi_acc
  }

  lo <- if (is.null(min_val)) type_lo else as.numeric(min_val)
  hi <- if (is.null(max_val)) type_hi else as.numeric(max_val)
  .fia_math_unary_dispatch(img, "gamma", param1 = as.numeric(gamma), param2 = lo, param3 = hi)
}

#' Affine Intensity Adjustment (`[old_min, old_max] -> [new_min, new_max]`) with Optional Gamma
#'
#' Remaps image intensities linearly from `[old_min, old_max]` to `[new_min, new_max]`,
#' optionally applying a gamma curve on `[new_min, new_max]` and/or clipping outputs to
#' `[new_min, new_max]` (C++17 port of JEX `AdjustImageIntensities` / `FunctionUtility.imAdjust`).
#' When `old_min` or `old_max` is `NULL`, defaults to the image type range (`[0, 255]` for 8-bit,
#' `[0, 65535]` for 16-bit) or the actual finite `[min(img), max(img)]` for float32 images.
#'
#' @param img A `fia_image` (1-channel or multi-channel).
#' @param old_min Optional lower input bound (`NULL` uses image-type default or `min(img)`).
#' @param old_max Optional upper input bound (`NULL` uses image-type default or `max(img)`).
#' @param new_min Target lower output bound (default `0`).
#' @param new_max Target upper output bound (default `255`).
#' @param gamma Optional gamma exponent applied on `[new_min, new_max]` (default `1.0`, no curve).
#' @param clip Logical; if `TRUE`, clips outputs to `[new_min, new_max]` (default `FALSE`).
#' @return A float32 `fia_image`.
#' @export
fia_math_adjust <- function(img, old_min = NULL, old_max = NULL,
                            new_min = 0, new_max = 255, gamma = 1.0, clip = FALSE) {
  img <- .fia_ensure_image(img, "fia_math_adjust")
  meta <- fia_meta(img)
  dt <- tolower(as.character(meta$dtype %||% "f32"))
  bd <- as.integer(meta$bit_depth %||% 0L)
  is_u8_handle <- length(img) >= 1L && inherits(unclass(img)[[1L]], "fia_channel_u8")

  type_lo <- NA_real_
  type_hi <- NA_real_
  if (is_u8_handle || dt %in% c("u8", "rgb8", "rgba8") || identical(bd, 8L)) {
    type_lo <- 0.0
    type_hi <- 255.0
  } else if (dt %in% c("u16", "rgb16") || identical(bd, 16L)) {
    type_lo <- 0.0
    type_hi <- 65535.0
  } else if (is.null(old_min) || is.null(old_max)) {
    lo_acc <- Inf
    hi_acc <- -Inf
    for (i in seq_len(length(img))) {
      mm <- rfia_cpp_image_minmax(img[i])
      if (is.finite(mm["min"]) && mm["min"] < lo_acc) lo_acc <- mm["min"]
      if (is.finite(mm["max"]) && mm["max"] > hi_acc) hi_acc <- mm["max"]
    }
    if (is.finite(lo_acc)) type_lo <- lo_acc
    if (is.finite(hi_acc)) type_hi <- hi_acc
  }

  lo <- if (is.null(old_min)) type_lo else as.numeric(old_min)
  hi <- if (is.null(old_max)) type_hi else as.numeric(old_max)
  nms <- names(img)
  nc <- length(img)
  if (nc == 1L) {
    out <- rfia_cpp_math_adjust(img, lo, hi, as.numeric(new_min), as.numeric(new_max),
                                as.numeric(gamma), isTRUE(clip))
    names(out) <- nms[1L]
    return(out)
  }
  chs <- lapply(seq_len(nc), function(i) {
    rfia_cpp_math_adjust(img[i], lo, hi, as.numeric(new_min), as.numeric(new_max),
                         as.numeric(gamma), isTRUE(clip))
  })
  names(chs) <- nms
  fia_combine(chs)
}

#' Pixelwise Exponential (`exp(img)`)
#'
#' @param img A `fia_image` (1-channel or multi-channel).
#' @return A float32 `fia_image`.
#' @export
fia_math_exp <- function(img) {
  .fia_math_unary_dispatch(img, "exp")
}

#' Pixelwise Natural Logarithm (`log(max(img, eps))`)
#'
#' @param img A `fia_image` (1-channel or multi-channel).
#' @param eps Optional positive floor clamped before `log()` to avoid `-Inf` on zeros (default `0`).
#' @return A float32 `fia_image`.
#' @export
fia_math_log <- function(img, eps = 0) {
  .fia_math_unary_dispatch(img, "log", param1 = as.numeric(eps))
}

#' Pixelwise Square (`img^2`)
#'
#' @param img A `fia_image` (1-channel or multi-channel).
#' @return A float32 `fia_image`.
#' @export
fia_math_square <- function(img) {
  .fia_math_unary_dispatch(img, "square")
}

#' Pixelwise Square Root (`sqrt(max(img, 0))`)
#'
#' Negative pixels are clamped to `0` before taking the square root so no `NaN` values are produced.
#'
#' @param img A `fia_image` (1-channel or multi-channel).
#' @return A float32 `fia_image`.
#' @export
fia_math_sqrt <- function(img) {
  .fia_math_unary_dispatch(img, "sqrt")
}

#' Pixelwise Safe Reciprocal (`1 / img`)
#'
#' Substitutes `div_zero` wherever `img == 0`.
#'
#' @param img A `fia_image` (1-channel or multi-channel).
#' @param div_zero Numeric replacement value where `img == 0` (default `0`).
#' @return A float32 `fia_image`.
#' @export
fia_math_reciprocal <- function(img, div_zero = 0) {
  .fia_math_unary_dispatch(img, "reciprocal", param1 = as.numeric(div_zero))
}

#' Pixelwise Power (`img^exponent`)
#'
#' @param img A `fia_image` (1-channel or multi-channel).
#' @param exponent Numeric power exponent.
#' @return A float32 `fia_image`.
#' @export
fia_math_pow <- function(img, exponent) {
  .fia_math_unary_dispatch(img, "pow", param1 = as.numeric(exponent))
}

# ============================================================================
# Masked / Whole-Image Pixel Assignment
# ============================================================================

#' Set Pixel Values Everywhere or Inside/Outside a Mask, Label Map, or ROI
#'
#' Sets pixels of `img` to a scalar `value` (or per-channel vector like `c(255, 0, 0)`, or
#' corresponding pixels copied from another `fia_image`). When `mask = NULL` (default),
#' assigns across the entire image. When `mask` is a `fia_mask`, `fia_labels`, `fia_roi`,
#' or `fia_roi_set`, modifies only foreground pixels (or background pixels when `invert = TRUE`).
#'
#' @param img A `fia_image` (1-channel or multi-channel).
#' @param value Numeric scalar, per-channel numeric vector of length `length(img)`, or a `fia_image`.
#' @param mask Optional `fia_mask`, `fia_labels`, `fia_roi`, `fia_roi_set`, or `NULL` (default: whole image).
#' @param invert Logical; if `TRUE`, modifies pixels OUTSIDE `mask` instead of inside (default `FALSE`).
#' @return A new float32 `fia_image` (never mutates `img` in place).
#' @export
fia_math_set <- function(img, value, mask = NULL, invert = FALSE) {
  img <- .fia_ensure_image(img, "fia_math_set")
  if (inherits(value, "fia_file_ref")) value <- fia_load(value)
  if (inherits(mask, "fia_file_ref")) mask <- fia_load(mask)

  temp_mask <- FALSE
  if (!is.null(mask)) {
    if (inherits(mask, "fia_roi") || inherits(mask, "fia_roi_set")) {
      mask <- fia_rois_to_mask(mask, dim = img)
      temp_mask <- TRUE
    } else if (!inherits(mask, "fia_mask") && !inherits(mask, "fia_labels")) {
      stop("fia_math_set(): `mask` must be NULL, fia_mask, fia_labels, fia_roi, or fia_roi_set.", call. = FALSE)
    }
  }
  on.exit(if (temp_mask && !is.null(mask)) fia_release(mask), add = TRUE)

  nms <- names(img)
  nc <- length(img)
  inv <- isTRUE(invert)

  if (inherits(value, "fia_image")) {
    nv <- length(value)
    if (nv != 1L && nv != nc) {
      stop("fia_math_set(): channel count mismatch (", nc, " vs ", nv, ").", call. = FALSE)
    }
    if (nc == 1L) {
      out <- rfia_cpp_math_set_image(img, value, mask, inv)
      names(out) <- nms[1L]
      return(out)
    }
    chs <- lapply(seq_len(nc), function(i) {
      vi <- if (nv == 1L) value else value[i]
      rfia_cpp_math_set_image(img[i], vi, mask, inv)
    })
    names(chs) <- nms
    return(fia_combine(chs))
  }

  if (!is.numeric(value) || (length(value) != 1L && length(value) != nc)) {
    stop("fia_math_set(): `value` must be a numeric scalar, a per-channel vector of length ",
         nc, ", or a `fia_image`.", call. = FALSE)
  }
  if (nc == 1L) {
    out <- rfia_cpp_math_set_scalar(img, as.numeric(value[1L]), mask, inv)
    names(out) <- nms[1L]
    return(out)
  }
  chs <- lapply(seq_len(nc), function(i) {
    vi <- if (length(value) == 1L) value[1L] else value[i]
    rfia_cpp_math_set_scalar(img[i], as.numeric(vi), mask, inv)
  })
  names(chs) <- nms
  fia_combine(chs)
}
