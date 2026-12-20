# Unified fia_image currency, C++ handle S3 methods, JSON helpers, orientation-safe I/O, and memory scopes

# ============================================================================
# Bundled Sample Images (`inst/extdata/`)
# ============================================================================

#' Path to a Bundled Sample Color PNG Image for Quick-Start Examples
#'
#' Returns the full file path to a compact, copyright-free sample color PNG bundled
#' inside `rfia`:
#' - `"cells"` (default): 320x240 multi-channel synthetic microscopy image with a ring
#'   (interior hole), two touching objects (for watershed splitting), dim/bright cells,
#'   speckle noise, and a border artifact.
#' - `"lfa"`: 360x140 synthetic color Lateral Flow Assay strip with Control and Test lines.
#'
#' @param name Either `"cells"` (default) or `"lfa"`.
#' @return Character file path suitable for `fia_read_image()`.
#' @export
fia_example_image <- function(name = c("cells", "lfa")) {
  name <- match.arg(name)
  fname <- paste0("sample_", name, ".png")
  p <- system.file("extdata", fname, package = "rfia")
  if (!nzchar(p) || !file.exists(p)) {
    stop("Bundled sample image '", fname, "' not found. Reinstall rfia.")
  }
  p
}

# ============================================================================
# Metadata & Channel Accessors
# ============================================================================

#' Get Metadata for Any rfia Image, Mask, Label Map, or File Reference
#' @export
fia_meta <- function(x) {
  attr(x, "meta") %||% list()
}

#' Get Channel Names of a fia_image
#' @export
fia_channels <- function(x) {
  if (!inherits(x, "fia_image")) stop("Expected a fia_image")
  names(x)
}

#' Combine 1-Channel fia_image Objects into a Named Multi-Channel fia_image
#'
#' @param ... Named (or unnamed) 1-channel `fia_image` objects, e.g., `fia_combine(r = r_img, g = g_img, b = b_img)`.
#' @export
fia_combine <- function(...) {
  imgs <- list(...)
  if (length(imgs) == 1L && is.list(imgs[[1]]) && !inherits(imgs[[1]], "fia_image")) {
    imgs <- imgs[[1]]
  }
  if (length(imgs) == 0L) stop("Provide at least one fia_image to combine")
  nms <- names(imgs)
  if (is.null(nms) || any(!nzchar(nms))) {
    default_nms <- if (length(imgs) == 3L) c("r", "g", "b") else if (length(imgs) == 4L) c("r", "g", "b", "a") else paste0("ch", seq_along(imgs))
    if (is.null(nms)) nms <- default_nms else nms[!nzchar(nms)] <- default_nms[!nzchar(nms)]
  }
  ptrs <- vector("list", length(imgs))
  w0 <- NULL; h0 <- NULL; dtype0 <- NULL; bd0 <- NULL; bd_same <- TRUE
  for (i in seq_along(imgs)) {
    im <- imgs[[i]]
    if (inherits(im, "fia_file_ref")) im <- fia_load(im)
    if (!inherits(im, "fia_image") || length(im) != 1L) {
      stop("Each input to fia_combine() must be a 1-channel fia_image (item ", i, ")")
    }
    m <- fia_meta(im)
    if (is.null(w0)) {
      w0 <- m$width; h0 <- m$height; dtype0 <- m$dtype; bd0 <- m$bit_depth
    } else {
      if (!identical(m$width, w0) || !identical(m$height, h0)) {
        stop("Dimension mismatch in fia_combine(): channel ", nms[i], " is ", m$width, "x", m$height, ", expected ", w0, "x", h0)
      }
      if (!identical(m$bit_depth, bd0)) bd_same <- FALSE
    }
    ptrs[[i]] <- unclass(im)[[1]]
  }
  names(ptrs) <- nms
  class(ptrs) <- "fia_image"
  meta_out <- list(width = w0, height = h0, dtype = dtype0 %||% "f32", file_path = "")
  if (bd_same && !is.null(bd0)) meta_out$bit_depth <- bd0
  attr(ptrs, "meta") <- meta_out
  ptrs
}

#' @export
dim.fia_image <- function(x) {
  m <- fia_meta(x)
  c(width = m$width %||% NA_integer_, height = m$height %||% NA_integer_, channels = length(x))
}

#' @export
`$.fia_image` <- function(x, name) {
  if (identical(name, "meta")) return(fia_meta(x))
  idx <- match(name, names(x))
  if (is.na(idx)) return(NULL)
  x[idx]
}

#' @export
`[.fia_image` <- function(x, i) {
  raw <- unclass(x)[i]
  class(raw) <- "fia_image"
  attr(raw, "meta") <- fia_meta(x)
  raw
}

#' @export
print.fia_image <- function(x, ...) {
  m <- fia_meta(x)
  chs <- paste(names(x), collapse = ", ")
  src <- if (!is.null(m$file_path) && nzchar(m$file_path)) paste0(" | source: ", basename(m$file_path)) else ""
  cat(sprintf("<fia_image> %d x %d | %d ch [%s] (%s)%s\n",
              m$width %||% 0L, m$height %||% 0L, length(x), chs, m$dtype %||% "f32", src))
  invisible(x)
}

#' @export
as.matrix.fia_image <- function(x, ...) {
  fia_image_to_matrix(x)
}

#' @export
dim.fia_mask <- function(x) {
  m <- fia_meta(x)
  c(width = m$width %||% NA_integer_, height = m$height %||% NA_integer_)
}

#' @export
print.fia_mask <- function(x, ...) {
  m <- fia_meta(x)
  cat(sprintf("<fia_mask> %d x %d (binary 0/1 uint8 on C++ heap)\n", m$width %||% 0L, m$height %||% 0L))
  invisible(x)
}

#' @export
as.matrix.fia_mask <- function(x, ...) {
  fia_image_to_matrix(x)
}

#' @export
dim.fia_labels <- function(x) {
  m <- fia_meta(x)
  c(width = m$width %||% NA_integer_, height = m$height %||% NA_integer_)
}

#' @export
print.fia_labels <- function(x, ...) {
  m <- fia_meta(x)
  cat(sprintf("<fia_labels> %d x %d | max_label: %d (int32 on C++ heap)\n",
              m$width %||% 0L, m$height %||% 0L, m$num_labels %||% 0L))
  invisible(x)
}

#' @export
as.matrix.fia_labels <- function(x, ...) {
  fia_image_to_matrix(x)
}

# Resolve integer (width, height) from explicit scalars OR polymorphic objects:
#   - fia_image / fia_mask / fia_labels / fia_file_ref
#   - dim(img) (`c(width = W, height = H, ...)`) or unnamed `c(W, H)`
#   - named list (`fia_meta(img)`, `list(width = W, height = H)`, `list(w = W, h = H)`)
#   - base R matrix / array (`[row = height, col = width]`)
.fia_resolve_wh <- function(width = NULL, height = NULL, dim = NULL, fn_name = "rfia") {
  extract_from_obj <- function(obj) {
    if (inherits(obj, "fia_image") || inherits(obj, "fia_mask") || inherits(obj, "fia_labels")) {
      m <- fia_meta(obj)
      return(list(width = as.integer(m$width), height = as.integer(m$height)))
    }
    if (inherits(obj, "fia_file_ref")) {
      m <- fia_meta(obj)
      w <- obj$width %||% m$width
      h <- obj$height %||% m$height
      if (!is.null(w) && !is.null(h) && is.finite(w) && is.finite(h)) {
        return(list(width = as.integer(w), height = as.integer(h)))
      }
      loaded <- fia_load(obj)
      on.exit(fia_release(loaded), add = TRUE)
      lm <- fia_meta(loaded)
      return(list(width = as.integer(lm$width), height = as.integer(lm$height)))
    }
    if (is.matrix(obj) || (is.array(obj) && length(base::dim(obj)) >= 2L)) {
      d <- base::dim(obj)
      return(list(width = as.integer(d[2L]), height = as.integer(d[1L])))
    }
    if (is.list(obj)) {
      w <- obj$width %||% obj$w %||% obj$out_w %||% obj$ncol
      h <- obj$height %||% obj$h %||% obj$out_h %||% obj$nrow
      if (!is.null(w) && !is.null(h)) {
        return(list(width = as.integer(w[1L]), height = as.integer(h[1L])))
      }
      if (length(obj) >= 2L && is.numeric(obj[[1L]]) && is.numeric(obj[[2L]])) {
        return(list(width = as.integer(obj[[1L]][1L]), height = as.integer(obj[[2L]][1L])))
      }
      stop(fn_name, "(): list passed for dimensions must contain `width` and `height` (or `w` and `h`).", call. = FALSE)
    }
    if (is.numeric(obj) && length(obj) >= 2L) {
      nms <- names(obj)
      if (!is.null(nms)) {
        if (all(c("width", "height") %in% nms)) {
          return(list(width = as.integer(obj[["width"]]), height = as.integer(obj[["height"]])))
        }
        if (all(c("w", "h") %in% nms)) {
          return(list(width = as.integer(obj[["w"]]), height = as.integer(obj[["h"]])))
        }
      }
      return(list(width = as.integer(obj[1L]), height = as.integer(obj[2L])))
    }
    stop(fn_name, "(): cannot extract (width, height) from object of class '",
         paste(class(obj), collapse = "/"),
         "'. Pass (width, height), an image/mask/labels, dim(img), c(width, height), or list(width=, height=).",
         call. = FALSE)
  }

  res <- NULL
  if (!is.null(dim)) {
    if (!is.null(width) || !is.null(height)) {
      stop(fn_name, "(): specify either `dim` OR `(width, height)`, not both.", call. = FALSE)
    }
    res <- extract_from_obj(dim)
  } else if (!is.null(width) && is.null(height)) {
    if (is.numeric(width) && length(width) == 1L && !is.matrix(width) && !is.array(width)) {
      stop(fn_name, "(): `height` is required when `width` is a single scalar number.", call. = FALSE)
    }
    res <- extract_from_obj(width)
  } else if (!is.null(width) && !is.null(height)) {
    if (!is.numeric(width) || length(width) != 1L || !is.numeric(height) || length(height) != 1L) {
      stop(fn_name, "(): when both `width` and `height` are given, each must be a single positive number.", call. = FALSE)
    }
    res <- list(width = as.integer(width), height = as.integer(height))
  } else {
    stop(fn_name, "(): supply dimensions via `(width, height)`, an image/mask/labels, `dim(img)`, or `list(width=, height=)`.", call. = FALSE)
  }

  if (is.na(res$width) || is.na(res$height) || res$width < 1L || res$height < 1L) {
    stop(fn_name, "(): resolved dimensions must be positive integers (got width=",
         res$width, ", height=", res$height, ").", call. = FALSE)
  }
  res
}

#' @export
print.fia_result <- function(x, ...) {
  cls <- class(x)[1L]
  raw <- unclass(x)
  nms <- names(raw)
  cat(sprintf("<%s> (named list -- access fields with $)\n", cls))
  for (nm in nms) {
    el <- raw[[nm]]
    tag <- .fia_infer_value_tag(el)
    preview <- if (is.atomic(el) && length(el) == 1L) {
      if (is.numeric(el)) format(signif(el, 5)) else as.character(el)
    } else if (is.atomic(el) && length(el) > 1L) {
      vals <- utils::head(el, 4L)
      if (is.numeric(vals)) vals <- signif(vals, 4)
      paste0("[", length(el), "] ", paste(vals, collapse = ", "), if (length(el) > 4L) ", ..." else "")
    } else if (data.table::is.data.table(el) || is.data.frame(el)) {
      sprintf("[%d x %d]", nrow(el), ncol(el))
    } else if (inherits(el, "fia_image") || inherits(el, "fia_mask") || inherits(el, "fia_labels")) {
      d <- dim(el)
      sprintf("[%dx%d]", d["width"], d["height"])
    } else if (is.list(el)) {
      sprintf("[%d items]", length(el))
    } else {
      ""
    }
    cat(sprintf("  $%-16s <%s>  %s\n", nm, tag, preview))
  }
  invisible(x)
}

#' @export
print.fia_handle <- function(x, ...) {
  cls <- class(x)[1]
  cat(sprintf("<%s> (C++ heap handle)\n", cls))
  invisible(x)
}

#' @export
`$.fia_grad_field` <- function(x, name) {
  if (name %in% c("gx", "gy", "smooth")) {
    return(fia_grad_field_component(x, name))
  }
  info <- fia_grad_field_info(x)
  info[[name]]
}

#' @export
`$.fia_fiducial_model` <- function(x, name) {
  info <- fia_fiducial_model_info(x)
  info[[name]]
}

#' @export
as.matrix.fia_homography <- function(x, ...) {
  fia_homography_matrix(x)
}

#' @export
print.fia_homography <- function(x, ...) {
  ow <- attr(x, "out_w")
  oh <- attr(x, "out_h")
  dim_txt <- if (!is.null(ow) && !is.null(oh)) sprintf(" (out: %dx%d)", ow, oh) else ""
  cat(sprintf("<fia_homography: matrix(3x3)<num>>%s\n", dim_txt))
  m <- unclass(x)
  attributes(m) <- list(dim = c(3L, 3L))
  print(m, ...)
  invisible(x)
}

.map_single_roi_homography <- function(r, H) {
  out <- r
  k <- r$kind %||% "polygon"
  if (k == "point") {
    p <- fia_homography_map(H, c(r$x, r$y))
    out$x <- unname(p[1]); out$y <- unname(p[2])
    return(out)
  }
  if (k %in% c("line", "polyline", "polygon") && !is.null(r$points) && nrow(r$points) > 0L) {
    out$points <- fia_homography_map(H, r$points)
    return(out)
  }
  if (k == "rect") {
    pts <- data.table::data.table(
      x = c(r$x, r$x + r$width, r$x + r$width, r$x),
      y = c(r$y, r$y, r$y + r$height, r$y + r$height)
    )
    out$kind <- "polygon"
    out$points <- fia_homography_map(H, pts)
    return(out)
  }
  if (k %in% c("circle", "ellipse")) {
    th <- seq(0, 2 * pi, length.out = 65L)[-65L]
    rad <- (r$angle_deg %||% 0) * pi / 180
    ca <- cos(rad); sa <- sin(rad)
    rx <- r$rx; ry <- if (k == "ellipse") (r$ry %||% rx) else rx
    u <- rx * cos(th); v <- ry * sin(th)
    pts <- data.table::data.table(x = r$x + u * ca - v * sa, y = r$y + u * sa + v * ca)
    out$kind <- "polygon"
    out$points <- fia_homography_map(H, pts)
    return(out)
  }
  out
}

#' Apply a 3x3 Projective Homography Matrix to an Image, Mask, Labels, Points, or ROIs
#'
#' Polymorphic homography transform supporting all `rfia` geometric currencies:
#' - `fia_image` (1-channel or multi-channel RGB): bilinearly warps every channel in C++.
#' - `fia_mask` / `fia_labels`: nearest-neighbor C++ warp preserving binary/integer IDs.
#' - Single point `c(x, y)<num>` or `list(x=, y=)`: maps point through `H`.
#' - Point table `dt(x<num>, y<num>)` or Nx2 numeric matrix: maps all rows in C++.
#' - `fia_roi` / `fia_roi_set`: projectively maps ROI vertices (converting rect/circle/ellipse to polygon).
#'
#' When `H` comes from `fia_homography_from_quad(quad, out_w, out_h)`, `H` maps
#' output-image pixels to raw-image pixels: pass `fia_apply_homography(img, H)` to warp
#' into the rectified image (`out_w`/`out_h` auto-inherited from `H`!), then pass
#' `fia_apply_homography(blob$contour_img, H)` to project rectified results straight back
#' into raw image coordinates! Use `solve(H)` for the inverse mapping.
#'
#' @param x A `fia_image`, `fia_mask`, `fia_labels`, `c(x, y)<num>`, `dt(x<num>, y<num>)`, `fia_roi`, or `fia_roi_set`.
#' @param H A 3x3 numeric matrix (`fia_homography`, `matrix(3x3)<num>`).
#' @param out_w,out_h Optional output dimensions when warping images/masks/labels
#'   (defaults to `attr(H, "out_w")`/`attr(H, "out_h")`, or `x`'s dimensions).
#' @param fill_value Out-of-bounds fill value when warping `fia_image` (default `0`).
#' @export
fia_apply_homography <- function(x, H, out_w = NULL, out_h = NULL, fill_value = 0) {
  if (inherits(x, "fia_file_ref")) x <- fia_load(x)

  if (inherits(x, "fia_image")) {
    d <- dim(x)
    ow <- as.integer(out_w %||% attr(H, "out_w") %||% d["width"])
    oh <- as.integer(out_h %||% attr(H, "out_h") %||% d["height"])
    nms <- names(x)
    if (length(x) == 1L) {
      w1 <- rfia_cpp_warp_image_homography(x, H, ow, oh, fill_value)
      names(w1) <- nms[1L]
      return(w1)
    }
    chs <- vector("list", length(x))
    for (i in seq_along(x)) {
      chs[[i]] <- rfia_cpp_warp_image_homography(x[i], H, ow, oh, fill_value)
    }
    names(chs) <- nms
    return(fia_combine(chs))
  }

  if (inherits(x, "fia_mask")) {
    d <- dim(x)
    ow <- as.integer(out_w %||% attr(H, "out_w") %||% d["width"])
    oh <- as.integer(out_h %||% attr(H, "out_h") %||% d["height"])
    return(rfia_cpp_warp_mask_homography(x, H, ow, oh))
  }

  if (inherits(x, "fia_labels")) {
    d <- dim(x)
    ow <- as.integer(out_w %||% attr(H, "out_w") %||% d["width"])
    oh <- as.integer(out_h %||% attr(H, "out_h") %||% d["height"])
    return(rfia_cpp_warp_labels_homography(x, H, ow, oh))
  }

  if (inherits(x, "fia_roi")) {
    return(.map_single_roi_homography(x, H))
  }

  if (inherits(x, "fia_roi_set")) {
    out <- lapply(x, .map_single_roi_homography, H = H)
    class(out) <- c("fia_roi_set", "list")
    return(out)
  }

  fia_homography_map(H, x)
}

# ============================================================================
# Orientation-Safe R / EBImage / png / jpeg / USBCamera Conversion
# Unified convention: (0, 0) upper-left, +x right (width), +y down (height)
# ============================================================================

#' Convert R Matrix, png/jpeg Array, EBImage::Image, or USBCamera Snapshot to fia_image
#'
#' Automatically handles coordinate layout differences so images are never rotated 90 degrees:
#' - `EBImage::Image` is indexed `[x, y, c]` -> transposed cleanly to `[row=y, col=x]` per channel
#' - `png::readPNG` / `jpeg::readJPEG` arrays are indexed `[row=y, col=x, c]`
#' - Plain numeric `matrix` is indexed `[row=y, col=x]`
#' - File path string delegates to `fia_read_image()`
#' - `USBCamera` snapshot list / raw bytes delegates to `fia_read_image_memory()`
#'
#' @param x Input object to convert.
#' @param scale Scale factor (default `"auto"`: multiplies `[0..1]` float arrays by 255 if `scale_01 = TRUE`).
#' @param scale_01 If TRUE and input is a `[0..1]` array (like `EBImage` or `png::readPNG`), scale to `[0..255]`.
#' @export
as_fia_image <- function(x, scale_01 = TRUE) {
  if (inherits(x, "fia_image")) return(x)
  if (inherits(x, "fia_file_ref")) return(fia_load(x))
  if (is.character(x) && length(x) == 1L) return(fia_read_image(x))
  if (is.raw(x)) return(fia_read_image_memory(x))
  if (is.list(x) && !is.null(x$raw_bytes)) return(fia_read_image_memory(x$raw_bytes))

  # EBImage::Image uses [x, y] or [x, y, c] -> transpose each plane to [row=y, col=x]
  if (inherits(x, "Image")) {
    arr <- as.array(x)
    d <- dim(arr)
    mul <- if (isTRUE(scale_01) && max(arr, na.rm = TRUE) <= 1.001) 255 else 1
    if (length(d) == 2L) {
      return(fia_image_from_matrix(t(arr) * mul, "m"))
    }
    nc <- d[3]
    chs <- vector("list", nc)
    for (c in seq_len(nc)) {
      chs[[c]] <- fia_image_from_matrix(t(arr[, , c]) * mul, "m")
    }
    names(chs) <- if (nc == 1L) "m" else if (nc == 3L) c("r", "g", "b") else if (nc == 4L) c("r", "g", "b", "a") else paste0("ch", seq_len(nc))
    return(fia_combine(chs))
  }

  # Standard R 3D array [row=y, col=x, c] (e.g., png::readPNG / jpeg::readJPEG)
  if (is.array(x) && length(dim(x)) == 3L) {
    d <- dim(x)
    mul <- if (isTRUE(scale_01) && max(x, na.rm = TRUE) <= 1.001) 255 else 1
    nc <- d[3]
    chs <- vector("list", nc)
    for (c in seq_len(nc)) {
      chs[[c]] <- fia_image_from_matrix(x[, , c] * mul, "m")
    }
    names(chs) <- if (nc == 1L) "m" else if (nc == 3L) c("r", "g", "b") else if (nc == 4L) c("r", "g", "b", "a") else paste0("ch", seq_len(nc))
    return(fia_combine(chs))
  }

  if (is.matrix(x)) {
    return(fia_image_from_matrix(x, "m"))
  }

  stop("Cannot convert object of class '", paste(class(x), collapse = "/"), "' to fia_image")
}

#' Convert a Binary Matrix, `fia_labels`, or `fia_file_ref` into a `fia_mask`
#'
#' @param x A 2D logical/integer/numeric matrix (`[row = y, col = x]`), `fia_mask`, `fia_labels`, or `fia_file_ref`.
#' @return A binary `fia_mask`.
#' @export
as_fia_mask <- function(x) {
  if (inherits(x, "fia_mask")) return(x)
  if (inherits(x, "fia_file_ref")) return(fia_load(x))
  if (inherits(x, "fia_labels")) return(fia_mask_to_binary(x, 0L))
  if (is.matrix(x)) {
    m <- if (is.logical(x)) matrix(as.numeric(x), nrow = nrow(x), ncol = ncol(x)) else matrix(as.numeric(x), nrow = nrow(x), ncol = ncol(x))
    return(rfia_cpp_mask_from_matrix(m))
  }
  stop("Cannot convert object of class '", paste(class(x), collapse = "/"), "' to fia_mask")
}

#' Convert an Integer Label Matrix, `fia_mask`, or `fia_file_ref` into a `fia_labels`
#'
#' @param x A 2D integer/numeric matrix (`[row = y, col = x]`), `fia_labels`, `fia_mask`, or `fia_file_ref`.
#' @return An integer `fia_labels`.
#' @export
as_fia_labels <- function(x) {
  if (inherits(x, "fia_labels")) return(x)
  if (inherits(x, "fia_file_ref")) return(fia_load(x))
  if (inherits(x, "fia_mask")) return(fia_mask_connected(x))
  if (is.matrix(x)) {
    m <- matrix(as.integer(round(x)), nrow = nrow(x), ncol = ncol(x))
    return(rfia_cpp_labels_from_matrix(m))
  }
  stop("Cannot convert object of class '", paste(class(x), collapse = "/"), "' to fia_labels")
}

#' Convert a fia_image, fia_mask, or fia_labels to an EBImage::Image (Right-Side Up)
#'
#' Exports into EBImage's `[x, y, c]` layout so `EBImage::display()` renders right-side up.
#' @export
as_ebimage <- function(x, normalize_255 = TRUE) {
  if (!requireNamespace("EBImage", quietly = TRUE)) {
    stop("Package 'EBImage' must be installed to use as_ebimage().")
  }
  if (inherits(x, "fia_file_ref")) x <- fia_load(x)
  if (inherits(x, "fia_mask") || inherits(x, "fia_labels")) {
    mat <- fia_image_to_matrix(x)
    return(EBImage::Image(t(mat), colormode = "Grayscale"))
  }
  if (!inherits(x, "fia_image")) stop("Expected a fia_image, fia_mask, or fia_labels")
  nc <- length(x)
  if (nc == 1L) {
    mat <- fia_image_to_matrix(x)
    div <- if (isTRUE(normalize_255) && max(mat, na.rm = TRUE) > 1.001) 255 else 1
    return(EBImage::Image(t(mat) / div, colormode = "Grayscale"))
  }
  m1 <- t(fia_image_to_matrix(x[1]))
  arr <- array(0, dim = c(nrow(m1), ncol(m1), min(nc, 3L)))
  arr[, , 1] <- m1
  for (c in 2:min(nc, 3L)) arr[, , c] <- t(fia_image_to_matrix(x[c]))
  div <- if (isTRUE(normalize_255) && max(arr, na.rm = TRUE) > 1.001) 255 else 1
  EBImage::Image(arr / div, colormode = "Color")
}

# ============================================================================
# Lazy Disk File Reference (`fia_file_ref`)
# ============================================================================

fia_make_file_ref <- function(path, obj_class, meta = list(), preview_path = NULL) {
  structure(
    list(path = path, obj_class = obj_class, meta = meta, preview_path = preview_path),
    class = "fia_file_ref"
  )
}

#' Load a Disk-Backed `fia_file_ref` Back into C++ Memory
#' @export
fia_load <- function(x) {
  if (!inherits(x, "fia_file_ref")) return(x)
  if (!file.exists(x$path)) stop("Referenced file no longer exists: ", x$path)
  if (identical(x$obj_class, "fia_mask")) return(fia_read_mask(x$path))
  if (identical(x$obj_class, "fia_labels")) return(fia_read_labels(x$path))
  fia_read_image(x$path)
}

#' @export
print.fia_file_ref <- function(x, ...) {
  m <- x$meta
  dims <- if (!is.null(m$width) && !is.null(m$height)) sprintf("%dx%d ", m$width, m$height) else ""
  cat(sprintf("<fia_file_ref:%s> %s-> %s\n", x$obj_class, dims, x$path))
  invisible(x)
}

# ============================================================================
# JSON Currency Helpers (Currency 5: list <-> JSON)
# ============================================================================

#' Serialize an R List, Config, ROI Set, Feature Spec, or Result to Compact JSON
#' @export
fia_to_json <- function(x, pretty = TRUE) {
  jsonlite::toJSON(x, auto_unbox = TRUE, pretty = pretty, digits = 6, na = "null")
}

#' Parse a JSON String (or .json File Path) into an R List / data.table
#' @export
fia_from_json <- function(x, simplifyVector = TRUE) {
  if (is.character(x) && length(x) == 1L && file.exists(x)) {
    return(jsonlite::fromJSON(x, simplifyVector = simplifyVector))
  }
  jsonlite::fromJSON(x, simplifyVector = simplifyVector)
}

#' Write Any Serializable rfia Object to a JSON File
#' @export
fia_write_json <- function(x, path, pretty = TRUE) {
  dir.create(dirname(path), showWarnings = FALSE, recursive = TRUE)
  writeLines(as.character(fia_to_json(x, pretty = pretty)), path)
  invisible(path)
}

#' Read a JSON File into an R List
#' @export
fia_read_json <- function(path) {
  jsonlite::fromJSON(path, simplifyVector = TRUE)
}

# ============================================================================
# Deterministic Memory Release & Scoped Cleanup
# ============================================================================

#' Deterministically Free C++ Memory Behind One or More rfia Handles (or Lists/Runs)
#'
#' @param ... One or more `fia_image`, `fia_mask`, `fia_labels`, `fia_grad_field`, `fia_run_result`, or `list` objects.
#' @return Invisibly returns the count of C++ handles freed.
#' @export
fia_release <- function(...) {
  objs <- list(...)
  freed <- 0L
  for (obj in objs) {
    freed <- freed + rfia_cpp_release_handle(obj)
  }
  invisible(freed)
}

#' Evaluate an Expression and Release Any Temporary C++ Handles Not Returned
#'
#' Runs `expr` inside a fresh local frame; upon exit, collects any C++ handles bound
#' to temporary local variables inside that frame that are not identical to (or inside)
#' the return value, freeing them deterministically without waiting for `gc()`.
#' @export
fia_with_scope <- function(expr) {
  env <- new.env(parent = parent.frame())
  res <- eval(substitute(expr), envir = env)
  # Collect pointers referenced in `res` so we don't release the return value!
  keep_addrs <- character(0)
  collect_ptrs <- function(obj) {
    if (is.null(obj)) return()
    if (typeof(obj) == "externalptr" && inherits(obj, "fia_handle")) {
      keep_addrs <<- c(keep_addrs, format(obj))
    } else if (is.list(obj)) {
      if (inherits(obj, "fia_run_result")) collect_ptrs(attr(obj, "inputs"))
      for (el in unclass(obj)) collect_ptrs(el)
    }
  }
  collect_ptrs(res)

  release_unkept <- function(obj) {
    if (is.null(obj)) return()
    if (typeof(obj) == "externalptr" && inherits(obj, "fia_handle")) {
      if (!(format(obj) %in% keep_addrs)) rfia_cpp_release_handle(obj)
    } else if (is.list(obj)) {
      if (inherits(obj, "fia_run_result")) release_unkept(attr(obj, "inputs"))
      for (el in unclass(obj)) release_unkept(el)
    }
  }
  for (nm in ls(env, all.names = TRUE)) {
    release_unkept(get(nm, envir = env))
  }
  res
}
