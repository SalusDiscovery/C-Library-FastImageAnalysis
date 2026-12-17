# Faithful Static Image Viewer (`fia_view()` + `fia_layer_*()`)
# Exact 1:1 aspect ratio, (0, 0) upper-left (x, y) axes, nearest-neighbor pixels, zlim/gamma/palette controls.

.fia_palette_colors <- function(palette = "gray", n = 256L) {
  p <- tolower(palette)
  if (p %in% c("gray", "grey", "grayscale")) return(grDevices::grey(seq(0, 1, length.out = n)))
  if (p == "red")   return(grDevices::rgb(seq(0, 1, length.out = n), 0, 0))
  if (p == "green") return(grDevices::rgb(0, seq(0, 1, length.out = n), 0))
  if (p == "blue")  return(grDevices::rgb(0, 0, seq(0, 1, length.out = n)))
  if (p == "viridis") {
    return(grDevices::colorRampPalette(c("#440154", "#3b528b", "#21918c", "#5ec962", "#fde725"))(n))
  }
  if (p == "magma") {
    return(grDevices::colorRampPalette(c("#000004", "#3b0f70", "#8c2981", "#de4968", "#fe9f6d", "#fcfdbf"))(n))
  }
  if (p == "turbo") {
    return(grDevices::colorRampPalette(c("#30123b", "#466be3", "#28bbec", "#32f298", "#a4fc3c", "#faba39", "#e4460a", "#7a0403"))(n))
  }
  grDevices::grey(seq(0, 1, length.out = n))
}

.fia_glasbey_hex <- function() {
  c("#e6194b", "#3cb44b", "#ffe119", "#0082c8", "#f58231", "#911eb4",
    "#46f0f0", "#f032e6", "#d2f53c", "#fabebe", "#008080", "#e6beff",
    "#aa6e28", "#fffac8", "#800000", "#aaffc3", "#808000", "#ffd8b1",
    "#000080", "#808080", "#ff6666", "#66ccff", "#ffb266", "#b266ff")
}

.fia_to_raster <- function(img, zlim = "auto", gamma = 1.0, palette = "gray", max_dim = 1600L) {
  if (inherits(img, "fia_file_ref")) img <- fia_load(img)

  if (inherits(img, "fia_mask")) {
    mat <- fia_image_to_matrix(img)
    col_mat <- matrix(ifelse(mat > 0, "#ffffff", "#000000"), nrow = nrow(mat), ncol = ncol(mat))
    return(list(raster = grDevices::as.raster(col_mat), width = ncol(mat), height = nrow(mat)))
  }

  if (inherits(img, "fia_labels")) {
    mat <- fia_image_to_matrix(img)
    pal <- .fia_glasbey_hex()
    idx <- ifelse(mat > 0, ((as.integer(mat) - 1L) %% length(pal)) + 1L, 0L)
    col_mat <- matrix(ifelse(idx > 0L, pal[pmax(1L, idx)], "#000000"), nrow = nrow(mat), ncol = ncol(mat))
    return(list(raster = grDevices::as.raster(col_mat), width = ncol(mat), height = nrow(mat)))
  }

  if (!inherits(img, "fia_image")) {
    stop("fia_view expects a fia_image, fia_mask, fia_labels, or fia_file_ref")
  }

  d <- dim(img)
  orig_w <- as.integer(d["width"])
  orig_h <- as.integer(d["height"])

  # Helper to optionally downsample via C++ area averaging for snappy plotting
  get_mat <- function(ch_img) {
    if (!is.null(max_dim) && max(orig_w, orig_h) > max_dim) {
      ds <- fia_downsample_to_max_dim(ch_img, as.integer(max_dim))$image
      on.exit(fia_release(ds), add = TRUE)
      return(fia_image_to_matrix(ds))
    }
    fia_image_to_matrix(ch_img)
  }

  if (length(img) >= 3L) {
    r <- get_mat(img[1]); g <- get_mat(img[2]); b <- get_mat(img[3])
    max_v <- max(r, g, b, na.rm = TRUE)
    div <- if (is.numeric(zlim) && length(zlim) == 2L) {
      lo <- zlim[1]; hi <- zlim[2]
      span <- max(hi - lo, 1e-9)
      r <- pmin(1, pmax(0, (r - lo) / span))
      g <- pmin(1, pmax(0, (g - lo) / span))
      b <- pmin(1, pmax(0, (b - lo) / span))
      1
    } else if (max_v > 1.001) 255 else 1
    if (div != 1) {
      r <- pmin(1, pmax(0, r / div))
      g <- pmin(1, pmax(0, g / div))
      b <- pmin(1, pmax(0, b / div))
    }
    if (gamma != 1.0) {
      r <- r ^ gamma; g <- g ^ gamma; b <- b ^ gamma
    }
    col_mat <- matrix(grDevices::rgb(r, g, b), nrow = nrow(r), ncol = ncol(r))
    return(list(raster = grDevices::as.raster(col_mat), width = orig_w, height = orig_h))
  }

  mat <- get_mat(img)
  vals <- mat[is.finite(mat)]
  if (length(vals) == 0L) vals <- c(0, 1)
  if (is.character(zlim)) {
    zmode <- tolower(zlim[1])
    if (zmode == "range") {
      lo <- min(vals); hi <- max(vals)
    } else if (zmode == "0_255") {
      lo <- 0; hi <- 255
    } else {
      # "auto": 1%..99% robust stretch for oddly dim or bright float images
      qs <- stats::quantile(vals, c(0.01, 0.99), names = FALSE)
      lo <- qs[1]; hi <- qs[2]
      if (hi <= lo) { lo <- min(vals); hi <- max(vals) }
    }
  } else if (is.numeric(zlim) && length(zlim) == 2L) {
    lo <- zlim[1]; hi <- zlim[2]
  } else {
    lo <- min(vals); hi <- max(vals)
  }

  span <- if (hi > lo + 1e-9) (hi - lo) else 1.0
  norm <- pmin(1, pmax(0, (mat - lo) / span))
  if (gamma != 1.0) norm <- norm ^ gamma
  pal <- .fia_palette_colors(palette, 256L)
  idx <- pmin(256L, pmax(1L, as.integer(floor(norm * 255)) + 1L))
  col_mat <- matrix(pal[idx], nrow = nrow(mat), ncol = ncol(mat))
  list(raster = grDevices::as.raster(col_mat), width = orig_w, height = orig_h)
}

#' Create a Composable Faithful Static Image View (`fia_view() + fia_layer_*()`)
#'
#' Displays images right-side up with `(0, 0)` at the upper-left corner, `+x` right, `+y` down,
#' exact 1:1 pixel aspect ratio, and nearest-neighbor pixels. Compose vector, mask, or label overlays
#' using `+`. Pass the resulting `fia_view` to `fia_inspect()` to open it interactively in RStudio's Viewer!
#'
#' @param img A `fia_image`, `fia_mask`, `fia_labels`, or `fia_file_ref`.
#' @param zlim `"auto"` (1-99 percentile contrast stretch), `"range"` (min-max), `"0_255"`, or numeric `c(lo, hi)`.
#' @param gamma Display gamma exponent (default `1.0`).
#' @param palette `"gray"`, `"viridis"`, `"magma"`, `"turbo"`, `"red"`, `"green"`, or `"blue"`.
#' @param max_dim Max display dimension in pixels (default `1600`; `NULL` disables downsampling).
#' @param interpolate Logical; `FALSE` (default) preserves crisp faithful pixels.
#' @param main Optional plot title.
#' @export
fia_view <- function(img, zlim = "auto", gamma = 1.0, palette = "gray",
                     max_dim = 1600L, interpolate = FALSE, main = NULL) {
  structure(
    list(
      img = img,
      zlim = zlim,
      gamma = gamma,
      palette = palette,
      max_dim = max_dim,
      interpolate = interpolate,
      main = main,
      layers = list()
    ),
    class = "fia_view"
  )
}

# ============================================================================
# Composable `+` Overlay Layers
# ============================================================================

.make_layer <- function(kind, data, color = "#22c55e", lwd = 2, lty = 1, alpha = 0.4, label = NULL, name = NULL) {
  structure(
    list(kind = kind, data = data, color = color, lwd = lwd, lty = lty,
         alpha = alpha, label = label, name = name %||% kind),
    class = "fia_layer"
  )
}

#' @export
fia_layer_edge <- function(edge, color = "#ef4444", lwd = 2, lty = 1, name = "edge") {
  .make_layer("edge", edge, color = color, lwd = lwd, lty = lty, name = name)
}

#' @export
fia_layer_corridor <- function(corridor, color = "#38bdf8", mid_color = "#facc15", lwd = 2, name = "corridor") {
  .make_layer("corridor", list(corridor = corridor, mid_color = mid_color), color = color, lwd = lwd, name = name)
}

#' @export
fia_layer_quad <- function(quad, color = "#22c55e", lwd = 2, lty = 1, name = "quad") {
  .make_layer("quad", quad, color = color, lwd = lwd, lty = lty, name = name)
}

#' @export
fia_layer_blob <- function(blob, color = "#06b6d4", lwd = 2, show_handles = FALSE, name = "blob") {
  .make_layer("blob", list(blob = blob, show_handles = show_handles), color = color, lwd = lwd, name = name)
}

#' @export
fia_layer_fiducial <- function(fid, color = "#facc15", lwd = 2, name = "fiducial") {
  .make_layer("fiducial", fid, color = color, lwd = lwd, name = name)
}

#' @export
fia_layer_rois <- function(rois, color = NULL, lwd = 2, show_labels = FALSE, name = "rois") {
  .make_layer("rois", list(rois = rois, show_labels = show_labels), color = color, lwd = lwd, name = name)
}

#' @export
fia_layer_mask <- function(mask, color = "#22c55e", alpha = 0.35, name = "mask") {
  .make_layer("mask", mask, color = color, alpha = alpha, name = name)
}

#' @export
fia_layer_labels <- function(labels, alpha = 0.35, show_ids = FALSE, name = "labels") {
  .make_layer("labels", list(labels = labels, show_ids = show_ids), alpha = alpha, name = name)
}

#' @export
fia_layer_regions <- function(regions, color = "#facc15", lwd = 1.5, name = "regions") {
  .make_layer("regions", regions, color = color, lwd = lwd, name = name)
}

#' @export
fia_layer_line <- function(p1, p2, color = "#facc15", lwd = 2, lty = 1, name = "line") {
  .make_layer("line", list(p1 = p1, p2 = p2), color = color, lwd = lwd, lty = lty, name = name)
}

#' @export
fia_layer_points <- function(pts, color = "#ef4444", pch = 16, cex = 0.9, name = "points") {
  .make_layer("points", list(pts = pts, pch = pch, cex = cex), color = color, name = name)
}

#' @export
fia_layer_rect <- function(x, y, width, height, color = "#22c55e", lwd = 2, lty = 1, name = "rect") {
  .make_layer("rect", list(x = x, y = y, width = width, height = height), color = color, lwd = lwd, lty = lty, name = name)
}

#' @export
`+.fia_view` <- function(e1, e2) {
  if (!inherits(e2, "fia_layer")) stop("Can only add fia_layer_*() objects to fia_view()")
  out <- e1
  out$layers[[length(out$layers) + 1L]] <- e2
  out
}

.draw_single_roi_base <- function(r, default_col = "#22c55e", lwd = 2, show_labels = FALSE) {
  col <- if (!is.null(default_col)) default_col else (r$color %||% "#22c55e")
  lty <- if (isTRUE(r$dashed)) 2 else 1
  k <- r$kind %||% "polygon"
  if (k == "point") {
    graphics::points(r$x, r$y, col = col, pch = 16, cex = 1.0)
  } else if (k == "rect") {
    rw <- if (r$width > 1) r$width - 1 else r$width
    rh <- if (r$height > 1) r$height - 1 else r$height
    graphics::rect(r$x, r$y + rh, r$x + rw, r$y, border = col, lwd = lwd, lty = lty)
  } else if (k == "circle") {
    th <- seq(0, 2 * pi, length.out = 96)
    graphics::lines(r$x + r$rx * cos(th), r$y + r$rx * sin(th), col = col, lwd = lwd, lty = lty)
  } else if (k == "ellipse") {
    th <- seq(0, 2 * pi, length.out = 96)
    rad <- (r$angle_deg %||% 0) * pi / 180
    ca <- cos(rad); sa <- sin(rad)
    u <- r$rx * cos(th); v <- (r$ry %||% r$rx) * sin(th)
    graphics::lines(r$x + u * ca - v * sa, r$y + u * sa + v * ca, col = col, lwd = lwd, lty = lty)
  } else if (k %in% c("line", "polyline") && !is.null(r$points) && nrow(r$points) >= 2L) {
    graphics::lines(r$points$x, r$points$y, col = col, lwd = lwd, lty = lty)
  } else if (k == "polygon" && !is.null(r$points) && nrow(r$points) >= 3L) {
    graphics::polygon(r$points$x, r$points$y, border = col, col = NA, lwd = lwd, lty = lty)
  }
  if (isTRUE(show_labels) && !is.null(r$label) && nzchar(r$label)) {
    lx <- if (!is.null(r$points) && nrow(r$points) > 0L) mean(r$points$x) else r$x
    ly <- if (!is.null(r$points) && nrow(r$points) > 0L) mean(r$points$y) else r$y
    graphics::text(lx, ly, labels = r$label, col = col, cex = 0.75)
  }
}

.draw_layer_base <- function(ly, img_w, img_h) {
  k <- ly$kind
  d <- ly$data
  if (k == "edge") {
    if (isTRUE(d$valid) || (!is.null(d$p0_img) && !is.null(d$p1_img))) {
      graphics::segments(d$p0_img[1], d$p0_img[2], d$p1_img[1], d$p1_img[2],
                         col = ly$color, lwd = ly$lwd, lty = ly$lty)
    }
  } else if (k == "corridor") {
    cc <- d$corridor
    if (!is.null(cc$left))  graphics::segments(cc$left$p0_img[1], cc$left$p0_img[2], cc$left$p1_img[1], cc$left$p1_img[2], col = ly$color, lwd = ly$lwd)
    if (!is.null(cc$right)) graphics::segments(cc$right$p0_img[1], cc$right$p0_img[2], cc$right$p1_img[1], cc$right$p1_img[2], col = ly$color, lwd = ly$lwd)
    if (!is.null(cc$mid_p0_img)) graphics::segments(cc$mid_p0_img[1], cc$mid_p0_img[2], cc$mid_p1_img[1], cc$mid_p1_img[2], col = d$mid_color, lwd = ly$lwd, lty = 2)
  } else if (k == "quad") {
    pts <- if (is.list(d) && !is.null(d$corners_img)) d$corners_img else d
    if (!is.null(pts) && nrow(pts) == 4L) {
      # Order perimeter: TL(1) -> TR(2) -> BR(4) -> BL(3)
      ord <- c(1L, 2L, 4L, 3L)
      graphics::polygon(pts$x[ord], pts$y[ord], border = ly$color, col = NA, lwd = ly$lwd, lty = ly$lty)
    }
  } else if (k == "blob") {
    b <- d$blob
    if (!is.null(b$contour_img) && nrow(b$contour_img) >= 3L) {
      graphics::polygon(b$contour_img$x, b$contour_img$y, border = ly$color, col = NA, lwd = ly$lwd)
    }
    if (isTRUE(d$show_handles) && !is.null(b$control_points_img) && nrow(b$control_points_img) > 0L) {
      graphics::points(b$control_points_img$x, b$control_points_img$y, col = "#facc15", pch = 16, cex = 0.7)
    }
  } else if (k == "fiducial") {
    info <- if (inherits(d, "fia_fiducial_model")) fia_fiducial_model_info(d) else d
    if (!is.null(info$corners_img) && nrow(info$corners_img) == 4L) {
      ord <- c(1L, 2L, 4L, 3L)
      graphics::polygon(info$corners_img$x[ord], info$corners_img$y[ord], border = ly$color, col = NA, lwd = ly$lwd)
      graphics::points(info$corners_img$x, info$corners_img$y, col = ly$color, pch = 3, cex = 1.2, lwd = 2)
    }
  } else if (k == "rois") {
    rr <- if (is.list(d) && !is.null(d$rois) && !inherits(d, "fia_roi")) d$rois else d
    sl <- is.list(d) && isTRUE(d$show_labels)
    if (inherits(rr, "fia_roi")) {
      .draw_single_roi_base(rr, ly$color, ly$lwd, show_labels = sl)
    } else if (is.list(rr)) {
      for (r in rr) .draw_single_roi_base(r, ly$color, ly$lwd, show_labels = sl)
    }
  } else if (k == "mask") {
    m <- if (inherits(d, "fia_file_ref")) fia_load(d) else d
    mat <- fia_image_to_matrix(m)
    col_fg <- grDevices::adjustcolor(ly$color, alpha.f = ly$alpha)
    cm <- matrix(ifelse(mat > 0, col_fg, "#00000000"), nrow = nrow(mat), ncol = ncol(mat))
    graphics::rasterImage(grDevices::as.raster(cm), -0.5, img_h - 0.5, img_w - 0.5, -0.5, interpolate = FALSE)
  } else if (k == "labels") {
    lbl <- if (inherits(d$labels, "fia_file_ref")) fia_load(d$labels) else d$labels
    mat <- fia_image_to_matrix(lbl)
    pal <- vapply(.fia_glasbey_hex(), function(hc) grDevices::adjustcolor(hc, alpha.f = ly$alpha), character(1))
    idx <- ifelse(mat > 0, ((as.integer(mat) - 1L) %% length(pal)) + 1L, 0L)
    cm <- matrix(ifelse(idx > 0L, pal[pmax(1L, idx)], "#00000000"), nrow = nrow(mat), ncol = ncol(mat))
    graphics::rasterImage(grDevices::as.raster(cm), -0.5, img_h - 0.5, img_w - 0.5, -0.5, interpolate = FALSE)
    if (isTRUE(d$show_ids)) {
      sh <- fia_measure_regions(NULL, lbl, features = fia_features() + fia_feat_shape(c("centroid_x", "centroid_y")))
      if (nrow(sh) > 0L) graphics::text(sh$centroid_x, sh$centroid_y, labels = sh$label_id, col = "#ffffff", cex = 0.7)
    }
  } else if (k == "regions") {
    if (data.table::is.data.table(d) || is.data.frame(d)) {
      if (all(c("bbox_x", "bbox_y", "bbox_w", "bbox_h") %in% names(d))) {
        rw <- ifelse(d$bbox_w > 1, d$bbox_w - 1, d$bbox_w)
        rh <- ifelse(d$bbox_h > 1, d$bbox_h - 1, d$bbox_h)
        graphics::rect(d$bbox_x, d$bbox_y + rh, d$bbox_x + rw, d$bbox_y, border = ly$color, lwd = ly$lwd)
      } else if (all(c("bbox_x", "bbox_y", "bbox_width", "bbox_height") %in% names(d))) {
        rw <- ifelse(d$bbox_width > 1, d$bbox_width - 1, d$bbox_width)
        rh <- ifelse(d$bbox_height > 1, d$bbox_height - 1, d$bbox_height)
        graphics::rect(d$bbox_x, d$bbox_y + rh, d$bbox_x + rw, d$bbox_y, border = ly$color, lwd = ly$lwd)
      }
      if (all(c("centroid_x", "centroid_y") %in% names(d))) {
        graphics::points(d$centroid_x, d$centroid_y, col = ly$color, pch = 3, cex = 0.8)
      }
    }
  } else if (k == "line") {
    graphics::segments(d$p1[1], d$p1[2], d$p2[1], d$p2[2], col = ly$color, lwd = ly$lwd, lty = ly$lty)
  } else if (k == "points") {
    pts <- d$pts
    if (is.data.frame(pts)) graphics::points(pts$x, pts$y, col = ly$color, pch = d$pch, cex = d$cex)
    else if (is.matrix(pts)) graphics::points(pts[, 1], pts[, 2], col = ly$color, pch = d$pch, cex = d$cex)
    else if (is.numeric(pts) && length(pts) >= 2L) graphics::points(pts[1], pts[2], col = ly$color, pch = d$pch, cex = d$cex)
  } else if (k == "rect") {
    rw <- if (d$width > 1) d$width - 1 else d$width
    rh <- if (d$height > 1) d$height - 1 else d$height
    graphics::rect(d$x, d$y + rh, d$x + rw, d$y, border = ly$color, lwd = ly$lwd, lty = ly$lty)
  }
}

#' @export
plot.fia_view <- function(x, ...) {
  r <- .fia_to_raster(x$img, zlim = x$zlim, gamma = x$gamma, palette = x$palette, max_dim = x$max_dim)
  w <- r$width
  h <- r$height
  op <- graphics::par(mar = c(3.5, 3.5, if (!is.null(x$main)) 2.8 else 1.2, 1.0))
  on.exit(graphics::par(op), add = TRUE)

  graphics::plot.new()
  # Pixel (x, y) is centered at (x, y), spanning [x - 0.5, x + 0.5] x [y - 0.5, y + 0.5],
  # with (0, 0) at UPPER-LEFT, +x right, and +y down!
  graphics::plot.window(xlim = c(-0.5, w - 0.5), ylim = c(h - 0.5, -0.5), asp = 1, xaxs = "i", yaxs = "i")
  # rasterImage expects ybottom (lower on screen = h - 0.5) and ytop (upper on screen = -0.5)
  graphics::rasterImage(r$raster, xleft = -0.5, ybottom = h - 0.5, xright = w - 0.5, ytop = -0.5,
                        interpolate = isTRUE(x$interpolate))
  for (ly in x$layers) .draw_layer_base(ly, w, h)
  graphics::axis(1)
  graphics::axis(2)
  graphics::box()
  if (!is.null(x$main)) graphics::title(main = x$main, line = 1.1)
  graphics::title(xlab = "x (px)", ylab = "y (px)", line = 2.2)
  invisible(x)
}

#' @export
print.fia_view <- function(x, ...) {
  plot.fia_view(x)
  invisible(x)
}

#' @export
plot.fia_image <- function(x, ...) plot(fia_view(x, ...))

#' @export
plot.fia_mask <- function(x, ...) plot(fia_view(x, ...))

#' @export
plot.fia_labels <- function(x, ...) plot(fia_view(x, ...))
