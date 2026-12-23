# Vector ROI constructors (Currency 3), Composable + Feature Specs, and Parallel Region Measurement (data.table)

# ============================================================================
# Vector ROI Constructors (Unified (0, 0) upper-left (x, y) Coordinates)
# ============================================================================

.make_roi <- function(kind, id = 0L, label = "", role = "", color = "#22c55e", dashed = FALSE,
                      x = 0, y = 0, width = 0, height = 0, rx = 0, ry = 0, angle_deg = 0,
                      points = data.table::data.table(x = numeric(0), y = numeric(0))) {
  if (!data.table::is.data.table(points)) {
    if (is.matrix(points)) {
      points <- data.table::data.table(x = as.numeric(points[, 1]), y = as.numeric(points[, 2]))
    } else if (is.list(points) && all(c("x", "y") %in% names(points))) {
      points <- data.table::data.table(x = as.numeric(points$x), y = as.numeric(points$y))
    }
  }
  structure(
    list(id = as.integer(id), kind = kind, label = as.character(label), role = as.character(role),
         color = as.character(color), dashed = isTRUE(dashed),
         x = as.numeric(x), y = as.numeric(y), width = as.numeric(width), height = as.numeric(height),
         rx = as.numeric(rx), ry = as.numeric(ry), angle_deg = as.numeric(angle_deg),
         points = points),
    class = c("fia_roi", "list")
  )
}

#' @export
fia_roi_point <- function(x, y, id = 0L, label = "", role = "", color = "#ef4444") {
  .make_roi("point", id = id, label = label, role = role, color = color, x = x, y = y)
}

#' @export
fia_roi_line <- function(p1, p2, id = 0L, label = "", role = "", color = "#38bdf8", dashed = FALSE) {
  pts <- data.table::data.table(x = c(as.numeric(p1[1]), as.numeric(p2[1])),
                                y = c(as.numeric(p1[2]), as.numeric(p2[2])))
  .make_roi("line", id = id, label = label, role = role, color = color, dashed = dashed, points = pts)
}

#' @export
fia_roi_polyline <- function(points, id = 0L, label = "", role = "", color = "#facc15", dashed = FALSE) {
  .make_roi("polyline", id = id, label = label, role = role, color = color, dashed = dashed, points = points)
}

#' @export
fia_roi_polygon <- function(points, id = 0L, label = "", role = "", color = "#22c55e", dashed = FALSE) {
  .make_roi("polygon", id = id, label = label, role = role, color = color, dashed = dashed, points = points)
}

#' @export
fia_roi_rect <- function(x, y, width, height, id = 0L, label = "", role = "", color = "#22c55e", dashed = FALSE) {
  .make_roi("rect", id = id, label = label, role = role, color = color, dashed = dashed,
            x = x, y = y, width = width, height = height)
}

#' @export
fia_roi_circle <- function(cx, cy, radius, id = 0L, label = "", role = "", color = "#38bdf8", dashed = FALSE) {
  .make_roi("circle", id = id, label = label, role = role, color = color, dashed = dashed,
            x = cx, y = cy, rx = radius, ry = radius)
}

#' @export
fia_roi_ellipse <- function(cx, cy, rx, ry, angle_deg = 0, id = 0L, label = "", role = "",
                            color = "#a855f7", dashed = FALSE) {
  .make_roi("ellipse", id = id, label = label, role = role, color = color, dashed = dashed,
            x = cx, y = cy, rx = rx, ry = ry, angle_deg = angle_deg)
}

#' Group Multiple `fia_roi` Objects into a `fia_roi_set`
#' @export
fia_roi_set <- function(...) {
  items <- list(...)
  if (length(items) == 1L && is.list(items[[1]]) && !inherits(items[[1]], "fia_roi")) {
    items <- items[[1]]
  }
  structure(items, class = c("fia_roi_set", "list"))
}

#' @export
print.fia_roi <- function(x, ...) {
  snap_info <- attr(x, "snap")
  snap_str <- if (is.list(snap_info) && !is.null(snap_info$tool)) paste0(" [", snap_info$tool, "]") else ""
  cat(sprintf("<fia_roi:%s> id=%d label='%s' role='%s'%s\n", x$kind, x$id, x$label, x$role, snap_str))
  if (is.list(snap_info) && !is.null(snap_info$r_call) && nzchar(snap_info$r_call)) {
    cat(sprintf("  snap call: %s\n", snap_info$r_call))
  }
  invisible(x)
}

#' @export
`[.fia_roi_set` <- function(x, i) {
  sub <- unclass(x)[i]
  structure(sub, class = c("fia_roi_set", "list"))
}

#' @export
print.fia_roi_set <- function(x, ...) {
  kinds <- table(vapply(x, function(r) r$kind %||% "unknown", character(1)))
  ks <- paste(sprintf("%s=%d", names(kinds), as.integer(kinds)), collapse = ", ")
  nms <- names(x)
  nm_str <- ""
  if (!is.null(nms) && any(nzchar(nms))) {
    show_nms <- if (length(nms) > 6L) c(nms[1:6], "...") else nms
    nm_str <- paste0(" [", paste(show_nms, collapse = ", "), "]")
  }
  cat(sprintf("<fia_roi_set> %d ROIs (%s)%s\n", length(x), ks, nm_str))
  invisible(x)
}

.fia_combine_roi_ops <- function(op, e1, e2) {
  if (identical(op, "+")) {
    to_list <- function(x) {
      if (inherits(x, "fia_roi")) {
        nm <- if (nzchar(x$label %||% "")) x$label else ""
        res <- list(x)
        if (nzchar(nm)) names(res) <- nm
        return(res)
      }
      if (inherits(x, "fia_roi_set")) return(unclass(x))
      stop("Can only combine `fia_roi` and `fia_roi_set` objects with `+`.")
    }
    a <- to_list(e1); b <- to_list(e2)
    comb <- c(a, b)
    for (i in seq_along(comb)) comb[[i]]$id <- as.integer(i)
    return(fia_roi_set(comb))
  }
  if (identical(op, "*")) {
    stop(
      "Cannot multiply an already-evaluated `fia_roi` / `fia_roi_set`.\n",
      "To compose multiple interactive ROI slots into a single window with `+` and `*`, omit `img` when building the spec and pass `img` once:\n",
      "  spec <- fia_get_user_roi('tube', type = 'snap.circle', outward = FALSE, polarity = 'start_dark') +\n",
      "    6 * fia_get_user_roi('beads', type = 'snap.blob', outward = TRUE, polarity = 'start_dark')\n",
      "  rois <- fia_get_user_roi(img, spec)",
      call. = FALSE
    )
  }
  stop("Unsupported operator '", op, "' for `fia_roi` / `fia_roi_set`.")
}

#' @export
Ops.fia_roi <- function(e1, e2) .fia_combine_roi_ops(.Generic, e1, e2)

#' @export
Ops.fia_roi_set <- function(e1, e2) .fia_combine_roi_ops(.Generic, e1, e2)

# ============================================================================
# Polymorphic ROI Rasterization (`fia_rois_to_mask()` / `fia_rois_to_labels()`)
# ============================================================================

#' Rasterize One or More Vector ROIs into a Binary `fia_mask`
#'
#' Rasterizes a `fia_roi` (or the binary union of all ROIs in a `fia_roi_set`)
#' onto a binary `0`/`1` `fia_mask`. Target dimensions can be supplied flexibly:
#' - An image, mask, or label map directly: `fia_rois_to_mask(rois, img)`
#' - `dim(img)` or `c(width, height)`: `fia_rois_to_mask(rois, dim(img))`
#' - A named list (`fia_meta(img)` or `list(width = W, height = H)`): `fia_rois_to_mask(rois, fia_meta(img))`
#' - Explicit `width` and `height` integers: `fia_rois_to_mask(rois, 640, 480)`
#' - Named `dim = ...`: `fia_rois_to_mask(rois, dim = img)`
#'
#' @param rois A `fia_roi` or `fia_roi_set` (when given a `fia_roi_set`, returns the binary union mask).
#' @param width Target width in pixels, OR an image (`fia_image`/`fia_mask`/`fia_labels`),
#'   `dim(img)` / `c(width, height)` vector, or `list(width = ..., height = ...)`.
#' @param height Target height in pixels (required only when `width` is a single number).
#' @param dim Optional alternative named argument accepting an image/mask/labels, `dim(img)`,
#'   `c(width, height)`, or `list(width = ..., height = ...)`.
#' @return A binary `fia_mask` of size `width x height`.
#' @export
fia_rois_to_mask <- function(rois, width = NULL, height = NULL, dim = NULL) {
  wh <- .fia_resolve_wh(width = width, height = height, dim = dim, fn_name = "fia_rois_to_mask")
  if (inherits(rois, "fia_roi_set")) {
    lbl <- rfia_cpp_rois_to_labels(rois, wh$width, wh$height)
    on.exit(fia_release(lbl), add = TRUE)
    return(fia_mask_to_binary(lbl, 0L))
  }
  rfia_cpp_roi_to_mask(rois, wh$width, wh$height)
}

#' Rasterize Vector ROIs into an Integer `fia_labels` Label Map
#'
#' Rasterizes a `fia_roi_set` (or single `fia_roi`) onto a `fia_labels` map
#' (using each ROI's `id` if `> 0`, else 1-based index; later ROIs overwrite earlier on overlap).
#' Target dimensions can be supplied flexibly:
#' - An image, mask, or label map directly: `fia_rois_to_labels(rois, img)`
#' - `dim(img)` or `c(width, height)`: `fia_rois_to_labels(rois, dim(img))`
#' - A named list (`fia_meta(img)` or `list(width = W, height = H)`): `fia_rois_to_labels(rois, fia_meta(img))`
#' - Explicit `width` and `height` integers: `fia_rois_to_labels(rois, 640, 480)`
#' - Named `dim = ...`: `fia_rois_to_labels(rois, dim = img)`
#'
#' @param rois A `fia_roi_set` or single `fia_roi`.
#' @param width Target width in pixels, OR an image (`fia_image`/`fia_mask`/`fia_labels`),
#'   `dim(img)` / `c(width, height)` vector, or `list(width = ..., height = ...)`.
#' @param height Target height in pixels (required only when `width` is a single number).
#' @param dim Optional alternative named argument accepting an image/mask/labels, `dim(img)`,
#'   `c(width, height)`, or `list(width = ..., height = ...)`.
#' @return A `fia_labels` label image of size `width x height`.
#' @export
fia_rois_to_labels <- function(rois, width = NULL, height = NULL, dim = NULL) {
  wh <- .fia_resolve_wh(width = width, height = height, dim = dim, fn_name = "fia_rois_to_labels")
  rfia_cpp_rois_to_labels(rois, wh$width, wh$height)
}

# ============================================================================
# ROI JSON Serialization (`fia_write_roi()` / `fia_read_roi()`)
# ============================================================================

.fia_roi_to_plain <- function(r) {
  pts <- if (!is.null(r$points) && nrow(r$points) > 0L) {
    lapply(seq_len(nrow(r$points)), function(i) {
      list(x = as.numeric(r$points$x[i]), y = as.numeric(r$points$y[i]))
    })
  } else {
    list()
  }
  out <- list(
    id = as.integer(r$id %||% 0L),
    kind = as.character(r$kind %||% "polygon"),
    label = as.character(r$label %||% ""),
    role = as.character(r$role %||% ""),
    color = as.character(r$color %||% "#22c55e"),
    dashed = isTRUE(r$dashed),
    x = as.numeric(r$x %||% 0),
    y = as.numeric(r$y %||% 0),
    width = as.numeric(r$width %||% 0),
    height = as.numeric(r$height %||% 0),
    rx = as.numeric(r$rx %||% 0),
    ry = as.numeric(r$ry %||% 0),
    angle_deg = as.numeric(r$angle_deg %||% 0),
    points = pts
  )
  snap_info <- attr(r, "snap")
  if (is.list(snap_info) && length(snap_info) > 0L) {
    out$snap <- snap_info
  }
  out
}

.fia_roi_from_plain <- function(p) {
  pts <- data.table::data.table(x = numeric(0), y = numeric(0))
  if (!is.null(p$points) && length(p$points) > 0L) {
    if (is.data.frame(p$points) && all(c("x", "y") %in% names(p$points))) {
      pts <- data.table::data.table(x = as.numeric(p$points$x), y = as.numeric(p$points$y))
    } else if (is.list(p$points)) {
      xs <- vapply(p$points, function(pt) as.numeric(pt$x %||% pt[[1L]] %||% 0), numeric(1))
      ys <- vapply(p$points, function(pt) as.numeric(pt$y %||% pt[[2L]] %||% 0), numeric(1))
      pts <- data.table::data.table(x = xs, y = ys)
    }
  }
  res <- .make_roi(
    kind = as.character(p$kind %||% "polygon"),
    id = as.integer(p$id %||% 0L),
    label = as.character(p$label %||% ""),
    role = as.character(p$role %||% ""),
    color = as.character(p$color %||% "#22c55e"),
    dashed = isTRUE(p$dashed),
    x = as.numeric(p$x %||% 0),
    y = as.numeric(p$y %||% 0),
    width = as.numeric(p$width %||% 0),
    height = as.numeric(p$height %||% 0),
    rx = as.numeric(p$rx %||% 0),
    ry = as.numeric(p$ry %||% 0),
    angle_deg = as.numeric(p$angle_deg %||% 0),
    points = pts
  )
  if (is.list(p$snap) && length(p$snap) > 0L) {
    attr(res, "snap") <- p$snap
  }
  res
}

#' Save a `fia_roi` or `fia_roi_set` to a JSON File
#'
#' Writes a vector ROI or ROI set in lossless `rfia_roi_v1` JSON format so it
#' can be reloaded across R sessions or reused automatically by `fia_get_user_roi()`.
#'
#' @param roi A `fia_roi` or `fia_roi_set` object.
#' @param path Output `.json` file path (parent directories are created automatically).
#' @return Invisibly returns `path`.
#' @export
fia_write_roi <- function(roi, path) {
  if (!inherits(roi, "fia_roi") && !inherits(roi, "fia_roi_set")) {
    stop("`roi` must be a `fia_roi` or `fia_roi_set`")
  }
  is_set <- inherits(roi, "fia_roi_set")
  item_names <- if (is_set) names(roi) else NULL
  items <- if (is_set) lapply(unname(unclass(roi)), .fia_roi_to_plain) else list(.fia_roi_to_plain(roi))
  payload <- list(
    schema = "rfia_roi_v1",
    is_set = is_set,
    saved_at = format(Sys.time(), "%Y-%m-%dT%H:%M:%S%z"),
    items = items
  )
  if (!is.null(item_names) && length(item_names) == length(items) && any(nzchar(item_names))) {
    payload$item_names <- as.list(as.character(item_names))
  }
  dir.create(dirname(path), showWarnings = FALSE, recursive = TRUE)
  txt <- jsonlite::toJSON(payload, auto_unbox = TRUE, pretty = TRUE, digits = NA, null = "null")
  writeLines(as.character(txt), path, useBytes = TRUE)
  invisible(path)
}

#' Load a `fia_roi` or `fia_roi_set` from a JSON File
#'
#' Reads an `rfia_roi_v1` JSON file created by `fia_write_roi()` or `fia_get_user_roi()`
#' and reconstructs the exact `fia_roi` or `fia_roi_set` object (including `data.table`
#' `$points` coordinates).
#'
#' @param path Path to a `.roi.json` file.
#' @return A `fia_roi` or `fia_roi_set`.
#' @export
fia_read_roi <- function(path) {
  if (!is.character(path) || length(path) != 1L || !file.exists(path)) {
    stop("ROI file not found: ", path)
  }
  raw <- jsonlite::fromJSON(path, simplifyVector = FALSE)
  if (!is.list(raw)) stop("Invalid ROI JSON file: ", path)
  if (is.list(raw$items)) {
    rois <- lapply(raw$items, .fia_roi_from_plain)
    if (!is.null(raw$item_names) && length(raw$item_names) == length(rois)) {
      names(rois) <- as.character(unlist(raw$item_names, use.names = FALSE))
    }
    if (isTRUE(raw$is_set) || length(rois) != 1L) {
      return(fia_roi_set(rois))
    }
    return(rois[[1L]])
  }
  if (!is.null(raw$kind)) {
    return(.fia_roi_from_plain(raw))
  }
  stop("Unrecognized ROI JSON schema in: ", path)
}

# ============================================================================
# Composable `+` Region Feature Specification (`fia_features()`)
# ============================================================================

#' Create an Empty Composable Region Feature Specification
#'
#' Compose feature groups with `+`:
#' `fia_features() + fia_feat_shape() + fia_feat_intensity(c("mean", "sd", "median")) + fia_feat_moments()`
#' @export
fia_features <- function() {
  structure(
    list(
      shape = character(0),
      intensity = character(0),
      moments = FALSE,
      quantile_means = list(),
      custom = list()
    ),
    class = "fia_features"
  )
}

#' Add Shape Features to a `fia_features()` Specification
#' @export
fia_feat_shape <- function(cols = c("area", "perimeter", "centroid_x", "centroid_y",
                                    "bbox_x", "bbox_y", "bbox_w", "bbox_h",
                                    "major_axis", "minor_axis", "angle_deg",
                                    "eccentricity", "circularity", "solidity",
                                    "extent", "equiv_diameter")) {
  structure(list(type = "shape", cols = cols), class = "fia_feature_term")
}

#' Add Intensity & Quantile Features to a `fia_features()` Specification
#' @export
fia_feat_intensity <- function(cols = c("mean", "sd", "median", "mad", "min_val", "max_val", "sum",
                                        "q05", "q10", "q25", "q75", "q90", "q95")) {
  # Friendly aliases min/max -> min_val/max_val
  cols <- sub("^min$", "min_val", cols)
  cols <- sub("^max$", "max_val", cols)
  structure(list(type = "intensity", cols = cols), class = "fia_feature_term")
}

#' Add Intensity-Weighted Centroid Moments to a `fia_features()` Specification
#' @export
fia_feat_moments <- function() {
  structure(list(type = "moments"), class = "fia_feature_term")
}

#' Add a Native C++17 Quantile-Range Mean Feature (e.g., Interquartile Mean) to `fia_features()`
#'
#' Computes the mean of sorted pixel values inside each region between inclusive lower
#' quantile `lo` and upper quantile `hi` (in `[0, 1]`), matching JEX `MeasureMaxima_v2` /
#' `StatisticsUtility.quantileMean()`. Runs multi-threaded in C++17 inside `fia_measure_regions()`.
#' Multiple ranges can be chained with `+` (e.g., `+ fia_feat_quantile_mean(0.25, 0.75) +
#' fia_feat_quantile_mean(0.75, 1.0, name = "top25_mean")`).
#'
#' @param lo Lower inclusive quantile in `[0, 1]` (default `0.25`).
#' @param hi Upper inclusive quantile in `[0, 1]` (default `0.75`).
#' @param name Optional output column name (default auto-formats e.g. `"qmean_25_75"`).
#' @export
fia_feat_quantile_mean <- function(lo = 0.25, hi = 0.75, name = NULL) {
  lo <- as.numeric(lo)[1L]
  hi <- as.numeric(hi)[1L]
  if (!is.finite(lo) || !is.finite(hi)) stop("`lo` and `hi` must be finite numbers in [0, 1].", call. = FALSE)
  if (lo < 0 || hi > 1) {
    stop("`lo` and `hi` must be quantiles in [0, 1] (e.g., lo = 0.25, hi = 0.75).", call. = FALSE)
  }
  if (lo > hi) stop("`lo` must be <= `hi`.", call. = FALSE)
  fmt_q <- function(q) {
    s <- formatC(q * 100, format = "fg", digits = 4)
    gsub("\\.", "p", trimws(s))
  }
  if (is.null(name) || !nzchar(as.character(name)[1L])) {
    name <- paste0("qmean_", fmt_q(lo), "_", fmt_q(hi))
  } else {
    name <- as.character(name)[1L]
  }
  structure(list(type = "quantile_mean", name = name, lo = lo, hi = hi), class = "fia_feature_term")
}

#' Add a Custom Per-Region R Function `fn(pixels)` to a `fia_features()` Specification
#' @export
fia_feat_custom <- function(name, fn) {
  if (!is.character(name) || length(name) != 1L || !nzchar(name)) stop("name must be a non-empty string")
  if (!is.function(fn)) stop("fn must be a function taking a numeric vector of masked pixel values")
  structure(list(type = "custom", name = name, fn = fn), class = "fia_feature_term")
}

#' Default Balanced Region Feature Specification
#' @export
fia_features_default <- function() {
  fia_features() + fia_feat_shape() + fia_feat_intensity() + fia_feat_moments()
}

#' @export
`+.fia_features` <- function(e1, e2) {
  if (!inherits(e2, "fia_feature_term")) {
    stop("Can only add fia_feat_*() terms to fia_features()")
  }
  out <- e1
  if (e2$type == "shape") {
    out$shape <- unique(c(out$shape, e2$cols))
  } else if (e2$type == "intensity") {
    out$intensity <- unique(c(out$intensity, e2$cols))
  } else if (e2$type == "moments") {
    out$moments <- TRUE
  } else if (e2$type == "quantile_mean") {
    if (is.null(out$quantile_means)) out$quantile_means <- list()
    out$quantile_means[[e2$name]] <- list(lo = e2$lo, hi = e2$hi)
  } else if (e2$type == "custom") {
    out$custom[[e2$name]] <- e2$fn
  }
  out
}

#' @export
print.fia_features <- function(x, ...) {
  cat("<fia_features>\n")
  if (length(x$shape)) cat("  shape    :", paste(x$shape, collapse = ", "), "\n")
  if (length(x$intensity)) cat("  intensity:", paste(x$intensity, collapse = ", "), "\n")
  if (isTRUE(x$moments)) cat("  moments  : weighted_cx, weighted_cy\n")
  if (length(x$quantile_means)) {
    qtxt <- vapply(names(x$quantile_means), function(nm) {
      q <- x$quantile_means[[nm]]
      sprintf("%s [%.3g..%.3g]", nm, q$lo, q$hi)
    }, character(1))
    cat("  qmeans   :", paste(qtxt, collapse = ", "), "\n")
  }
  if (length(x$custom)) cat("  custom   :", paste(names(x$custom), collapse = ", "), "\n")
  invisible(x)
}

# ============================================================================
# Region Feature Extraction (C++ std::thread Parallel -> data.table)
# ============================================================================

#' Measure Region Shape & Intensity Features into a `data.table`
#'
#' Accepts a single-channel `fia_image`, a multi-channel `fia_image` (measuring EVERY channel
#' automatically with `<ch>_` column prefixes!), a named list of images, or `NULL` (shape only).
#' Regions can be a `fia_labels`, a `fia_mask`, a `fia_roi` / `fia_roi_set`, or `NULL` (whole image).
#'
#' @param img A `fia_image` (1+ channels), named list of `fia_image`s, or `NULL` (shape only).
#' @param region A `fia_labels`, `fia_mask`, `fia_roi`, `fia_roi_set`, or `NULL` (whole image).
#' @param features A `fia_features()` specification (default: `fia_features_default()`).
#' @param threads C++ worker threads (`0` = auto up to 4 when >= 64 labels; `1` = single-threaded).
#' @return A `data.table` with one row per `label_id`.
#' @export
fia_measure_regions <- function(img = NULL, region = NULL, features = fia_features_default(), threads = 0L) {
  if (inherits(img, "fia_file_ref")) img <- fia_load(img)
  if (inherits(region, "fia_file_ref")) region <- fia_load(region)

  # Normalize image input into a named list of 1-channel fia_image objects
  ch_list <- list()
  if (!is.null(img)) {
    if (inherits(img, "fia_image")) {
      if (length(img) == 1L) {
        ch_list <- list(img)
        names(ch_list) <- ""
      } else {
        ch_list <- lapply(seq_along(img), function(i) img[i])
        names(ch_list) <- names(img)
      }
    } else if (is.list(img)) {
      ch_list <- img
      if (is.null(names(ch_list))) names(ch_list) <- paste0("ch", seq_along(ch_list))
    } else {
      stop("img must be a fia_image, a named list of fia_image objects, or NULL")
    }
  }

  # Normalize region -> fia_labels (or NULL for whole image)
  labels_obj <- NULL
  temp_labels <- FALSE
  if (!is.null(region)) {
    if (inherits(region, "fia_labels")) {
      labels_obj <- region
    } else if (inherits(region, "fia_mask")) {
      labels_obj <- fia_mask_labels_from_matrix(matrix(as.integer(fia_image_to_matrix(region) > 0),
                                                       nrow = dim(region)["height"], ncol = dim(region)["width"]))
      temp_labels <- TRUE
    } else if (inherits(region, "fia_roi") || inherits(region, "fia_roi_set")) {
      if (length(ch_list) == 0L) stop("Provide an image when measuring vector ROIs so dimensions are known")
      d <- dim(ch_list[[1]])
      labels_obj <- fia_rois_to_labels(region, as.integer(d["width"]), as.integer(d["height"]))
      temp_labels <- TRUE
    } else {
      stop("region must be fia_labels, fia_mask, fia_roi, fia_roi_set, or NULL")
    }
  }
  on.exit(if (temp_labels && !is.null(labels_obj)) fia_release(labels_obj), add = TRUE)

  want_shape <- length(features$shape) > 0L
  want_int <- (length(features$intensity) > 0L || isTRUE(features$moments)) && length(ch_list) > 0L
  want_q <- any(features$intensity %in% c("median", "mad", "q05", "q10", "q25", "q75", "q90", "q95"))
  want_mom <- isTRUE(features$moments)

  cfg_base <- list(
    compute_shape = want_shape,
    compute_intensity = want_int,
    compute_quantiles = want_q,
    compute_moments = want_mom,
    threads = as.integer(threads)
  )

  # Shape-only mode (no image provided)
  if (length(ch_list) == 0L) {
    if (is.null(labels_obj)) stop("Provide either an image or a region")
    raw_dt <- rfia_cpp_measure_regions(NULL, labels_obj, cfg_base)
    keep_cols <- intersect(c("label_id", features$shape), names(raw_dt))
    return(raw_dt[, ..keep_cols])
  }

  # Measure first channel (with shape if requested), then additional channels (intensity only!)
  res_dt <- NULL
  int_cols <- unique(c(features$intensity, if (want_mom) c("weighted_cx", "weighted_cy") else character(0)))

  for (idx in seq_along(ch_list)) {
    ch_name <- names(ch_list)[idx]
    ch_img <- ch_list[[idx]]
    cfg <- cfg_base
    cfg$compute_shape <- (idx == 1L) && want_shape

    raw_dt <- if (is.null(labels_obj)) {
      rfia_cpp_measure_whole_image(ch_img, cfg)
    } else {
      rfia_cpp_measure_regions(ch_img, labels_obj, cfg)
    }

    # Build clean column subset
    if (idx == 1L) {
      base_cols <- intersect(c("label_id", if (want_shape) features$shape else character(0)), names(raw_dt))
      res_dt <- raw_dt[, ..base_cols]
    }
    if (length(int_cols) > 0L) {
      ic <- intersect(int_cols, names(raw_dt))
      sub_dt <- raw_dt[, ..ic]
      if (nzchar(ch_name)) {
        data.table::setnames(sub_dt, ic, paste0(ch_name, "_", ic))
      }
      res_dt <- cbind(res_dt, sub_dt)
    }

    # Native C++17 parallel quantile-range means (if any)
    if (length(features$quantile_means) > 0L) {
      qnms <- names(features$quantile_means)
      lo_v <- vapply(features$quantile_means, function(q) q$lo, numeric(1))
      hi_v <- vapply(features$quantile_means, function(q) q$hi, numeric(1))
      qm_mat <- rfia_cpp_measure_quantile_means(ch_img, labels_obj, lo_v, hi_v, as.integer(threads))
      for (qi in seq_along(qnms)) {
        col_nm <- if (nzchar(ch_name)) paste0(ch_name, "_", qnms[qi]) else qnms[qi]
        res_dt[, (col_nm) := as.numeric(qm_mat[, qi])]
      }
    }

    # Custom R per-ROI functions (if any)
    if (length(features$custom) > 0L) {
      lids <- res_dt$label_id
      for (fn_name in names(features$custom)) {
        fn <- features$custom[[fn_name]]
        vals <- vapply(lids, function(id) {
          px <- if (is.null(labels_obj)) as.numeric(fia_image_to_matrix(ch_img)) else fia_mask_pixels(ch_img, labels_obj, as.integer(id))
          as.numeric(fn(px))[1]
        }, numeric(1))
        col_nm <- if (nzchar(ch_name)) paste0(ch_name, "_", fn_name) else fn_name
        res_dt[, (col_nm) := vals]
      }
    }
  }

  res_dt[]
}

# ============================================================================
# Standalone Quick Measurement Helpers (Accept LabelImage, Mask, ROI, or NULL)
# ============================================================================

#' Compute Mean Intensity over Whole Image, Mask, Label Image, or Vector ROIs
#' @export
fia_measure_mean <- function(img, region = NULL) {
  dt <- fia_measure_regions(img, region, features = fia_features() + fia_feat_intensity("mean"))
  if (is.null(region) || inherits(region, "fia_mask")) return(dt$mean[1])
  dt
}

#' Compute Median Intensity over Whole Image, Mask, Label Image, or Vector ROIs
#' @export
fia_measure_median <- function(img, region = NULL) {
  dt <- fia_measure_regions(img, region, features = fia_features() + fia_feat_intensity("median"))
  if (is.null(region) || inherits(region, "fia_mask")) return(dt$median[1])
  dt
}

#' Compute Sum Intensity over Whole Image, Mask, Label Image, or Vector ROIs
#' @export
fia_measure_sum <- function(img, region = NULL) {
  dt <- fia_measure_regions(img, region, features = fia_features() + fia_feat_intensity("sum"))
  if (is.null(region) || inherits(region, "fia_mask")) return(dt$sum[1])
  dt
}

.fia_resolve_region_mask <- function(region, img, arg_name = "region", fn_name = "fia_measure_focus") {
  if (is.null(region)) return(list(obj = NULL, temp = FALSE))
  if (inherits(region, "fia_mask") || inherits(region, "fia_labels")) {
    return(list(obj = region, temp = FALSE))
  }
  if (inherits(region, "fia_sector_wells_result")) {
    return(list(obj = region$well_labels, temp = FALSE))
  }
  if (inherits(region, "fia_wall_evidence_result")) {
    return(list(obj = region$ext_mask, temp = FALSE))
  }
  if (inherits(region, "fia_blob_snap_result")) {
    d <- dim(img)
    w <- as.integer(d[1L]); h <- as.integer(d[2L])
    if (!isTRUE(region$valid)) {
      return(list(obj = fia_mask_from_matrix(matrix(0L, nrow = h, ncol = w)), temp = TRUE))
    }
    roi <- if (!is.null(region$circle_radius) && is.finite(region$circle_radius) &&
               region$circle_radius > 0 && length(region$circle_center_img) >= 2L) {
      fia_roi_circle(region$circle_center_img[1L], region$circle_center_img[2L], region$circle_radius)
    } else if (!is.null(region$contour_img) && nrow(region$contour_img) >= 3L) {
      fia_roi_polygon(region$contour_img)
    } else {
      return(list(obj = fia_mask_from_matrix(matrix(0L, nrow = h, ncol = w)), temp = TRUE))
    }
    m <- fia_rois_to_mask(roi, width = w, height = h)
    return(list(obj = m, temp = TRUE))
  }
  if (inherits(region, "fia_roi") || inherits(region, "fia_roi_set")) {
    d <- dim(img)
    m <- fia_rois_to_mask(region, width = as.integer(d[1L]), height = as.integer(d[2L]))
    return(list(obj = m, temp = TRUE))
  }
  stop(fn_name, "(): `", arg_name,
       "` must be NULL, fia_mask, fia_labels, fia_roi, fia_roi_set, or fia_blob_snap_result.",
       call. = FALSE)
}

#' Exposure-Invariant Optical Focus Quality Metric
#'
#' Measures edge sharpness in physical inverse-pixel units (`1/px`) inside `region` (or
#' automatically across non-background foreground pixels when `region = NULL`). Normalizes
#' noise-floored Scharr gradient magnitudes by interior contrast (`I_99 - I_05`) and computes
#' their RMS deviation around the lowest gradient mode, making it invariant to positive affine
#' exposure changes (`I -> a*I + b`) and assay brightening.
#'
#' @param img Single-channel `fia_image` (or `fia_file_ref`).
#' @param region Optional `fia_mask`, `fia_labels` (e.g., `wells$well_labels`), `fia_roi`,
#'   `fia_roi_set`, `fia_blob_snap_result` (e.g., from `fia_snap_circle()`),
#'   `fia_sector_wells_result`, or `NULL` (default: automatically evaluates non-background
#'   foreground pixels outside the lowest 5% rolling-ball background). To strictly exclude the
#'   outer wall perimeter after `fia_snap_circle()`, pass `fia_roi_circle(..., 0.88 * tube$circle_radius)`
#'   or `wells`.
#' @param noise_region Optional `fia_mask`, `fia_labels`, `fia_roi`, `fia_roi_set`,
#'   `fia_wall_evidence_result` (`$ext_mask`), or `NULL` (default: auto-locates background via
#'   the lowest 5% of a sliding-paraboloid rolling-ball subtraction and estimates noise with a
#'   quantization-safe Lorentzian estimator).
#' @param noise_radius Noise Filter Radius (px) (`0..10`, default `1.5`, where Gaussian
#'   `sigma = 0.4 * noise_radius = 0.6 px`). Suppresses single-pixel camera noise while keeping
#'   fine edges intact. Set to `0` only on noise-free images; increase to `2.5..5` px on
#'   heavily grainy images (larger radii blur fine details and lower the measured focus score).
#' @param min_snr Low SNR Flag Thresh (`0..20`, default `2.5`). Minimum top-edge gradient SNR
#'   below which `low_signal` is flagged `TRUE`. Raise (e.g. `4..5`) to flag dim early frames
#'   more strictly; set to `0` to disable SNR flagging.
#' @return A `fia_focus_result` (`fia_result`) named list with fields:
#' \describe{
#'   \item{`focus`}{Mode-centered contrast-normalized bandpass gradient RMS (`1/px`; higher = sharper).}
#'   \item{`snr`}{Foreground top-edge gradient SNR relative to background noise floor.}
#'   \item{`low_signal`}{`TRUE` when `snr < min_snr` or fewer than 32 pixels were evaluated.}
#' }
#' @examples
#' \dontrun{
#' # Auto mode (no ROIs required)
#' qc <- fia_measure_focus(img$g)
#'
#' # Tube well interior with exterior noise reference
#' qc_wells <- fia_measure_focus(g, region = wells$well_labels, noise_region = wall_ev$ext_mask)
#' }
#' @export
fia_measure_focus <- function(img,
                              region = NULL,
                              noise_region = NULL,
                              noise_radius = 1.5,
                              min_snr = 2.5) {
  if (inherits(img, "fia_file_ref")) img <- fia_load(img)
  if (inherits(region, "fia_file_ref")) region <- fia_load(region)
  if (inherits(noise_region, "fia_file_ref")) noise_region <- fia_load(noise_region)

  reg_res <- .fia_resolve_region_mask(region, img, "region", "fia_measure_focus")
  on.exit(if (isTRUE(reg_res$temp) && !is.null(reg_res$obj)) fia_release(reg_res$obj), add = TRUE)

  ns_res <- .fia_resolve_region_mask(noise_region, img, "noise_region", "fia_measure_focus")
  on.exit(if (isTRUE(ns_res$temp) && !is.null(ns_res$obj)) fia_release(ns_res$obj), add = TRUE)

  rfia_cpp_measure_focus(
    img,
    region       = reg_res$obj,
    noise_region = ns_res$obj,
    noise_radius = as.numeric(noise_radius)[1L],
    min_snr      = as.numeric(min_snr)[1L]
  )
}
