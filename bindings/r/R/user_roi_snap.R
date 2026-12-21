# Interactive C++17 Snap Backend for `fia_get_user_roi()`
# Handles snap knob defaults, channel extraction, live `/api/snap` execution,
# advanced `opts<json>` schema discovery, and exact reproducible R-call formatting.

.SNAP_POLARITIES <- c("start_any", "start_light", "start_dark")
.SNAP_CONSTRAINTS <- c("free_quad", "parallelogram", "rectangle")
.SNAP_BLOB_INITS <- c("seed", "circle", "box", "contour")

.normalize_snap_polarity <- function(val) {
  s <- tolower(gsub("[^a-z]", "", as.character(val)[1L]))
  if (s %in% c("startany", "any", "either", "both")) return("start_any")
  if (s %in% c("startlight", "light", "bright", "lighttodark")) return("start_light")
  if (s %in% c("startdark", "dark", "darktolight")) return("start_dark")
  stop("Invalid snap `polarity`: '", val, "'. Expected 'start_any', 'start_light', or 'start_dark'.")
}

.normalize_snap_constraint <- function(val) {
  s <- tolower(gsub("[^a-z]", "", as.character(val)[1L]))
  if (s %in% c("freequad", "quad", "free")) return("free_quad")
  if (s %in% c("parallelogram", "para")) return("parallelogram")
  if (s %in% c("rectangle", "rect")) return("rectangle")
  stop("Invalid snap `constraint`: '", val, "'. Expected 'free_quad', 'parallelogram', or 'rectangle'.")
}

.normalize_snap_blob_init <- function(val) {
  s <- tolower(trimws(as.character(val)[1L]))
  if (s %in% c("seed", "pt", "point")) return("seed")
  if (s %in% c("circle", "circ")) return("circle")
  if (s %in% c("box", "rect", "rectangle")) return("box")
  if (s %in% c("contour", "poly", "polygon")) return("contour")
  stop("Invalid snap `blob_init`: '", val, "'. Expected 'seed', 'circle', 'box', or 'contour'.")
}

.parse_snap_defaults <- function(dot_args, snap_channel = NULL, outward = NULL, polarity = NULL) {
  valid_keys <- c(
    "polarity", "outward", "max_radius", "handle_spacing", "grad_sigma",
    "search_dir", "max_offset", "max_angle_deg", "parallel", "nearest_edge",
    "constraint", "span_frac", "blob_init", "opts"
  )
  defs <- list(
    polarity = "start_any",
    outward = TRUE,
    max_radius = 150,
    handle_spacing = 12,
    grad_sigma = 1.1,
    search_dir = 1L,
    max_offset = 25,
    max_angle_deg = 10,
    parallel = FALSE,
    nearest_edge = TRUE,
    constraint = "free_quad",
    span_frac = 0.72,
    blob_init = "seed",
    opts = list()
  )
  if (!is.null(snap_channel) && nzchar(as.character(snap_channel)[1L])) {
    defs$channel <- as.character(snap_channel)[1L]
  }
  explicit_blob_init <- "blob_init" %in% names(dot_args) && !is.null(dot_args$blob_init)
  if (!is.null(outward)) defs$outward <- isTRUE(as.logical(outward)[1L])
  if (!is.null(polarity)) defs$polarity <- .normalize_snap_polarity(polarity)
  if (length(dot_args) > 0L) {
    nms <- names(dot_args)
    if (is.null(nms) || any(!nzchar(nms))) {
      stop("Extra snap default arguments passed via `...` to fia_get_user_roi() must be named (e.g., max_radius = 80).")
    }
    bad <- setdiff(nms, valid_keys)
    if (length(bad) > 0L) {
      stop("Unknown snap parameter(s) in fia_get_user_roi(): ", paste(bad, collapse = ", "),
           ". Valid snap defaults: ", paste(valid_keys, collapse = ", "))
    }
    for (k in nms) {
      v <- dot_args[[k]]
      if (is.null(v)) next
      if (k == "polarity") defs$polarity <- .normalize_snap_polarity(v)
      else if (k == "constraint") defs$constraint <- .normalize_snap_constraint(v)
      else if (k == "blob_init") defs$blob_init <- .normalize_snap_blob_init(v)
      else if (k %in% c("outward", "parallel", "nearest_edge")) defs[[k]] <- isTRUE(as.logical(v)[1L])
      else if (k == "search_dir") defs$search_dir <- if (as.numeric(v)[1L] < 0) -1L else 1L
      else if (k == "opts") {
        defs$opts <- if (is.character(v) && length(v) == 1L) {
          as.list(jsonlite::fromJSON(v, simplifyVector = TRUE))
        } else if (is.list(v)) {
          as.list(unclass(v))
        } else {
          stop("`opts` must be a named list, JSON string, or fia_opts() object")
        }
      } else {
        defs[[k]] <- as.numeric(v)[1L]
      }
    }
  }
  # Point seed cannot cinch inward; when outward = FALSE and blob_init wasn't explicitly set,
  # default blob_init to "circle" so inward cinching works immediately!
  if (isFALSE(defs$outward) && !explicit_blob_init && identical(defs$blob_init, "seed")) {
    defs$blob_init <- "circle"
  }
  defs
}

.fia_snap_channel_list <- function(img_obj) {
  if (inherits(img_obj, "fia_image")) {
    nms <- names(img_obj)
    if (length(nms) >= 3L && all(c("r", "g", "b") %in% nms)) {
      return(c("g", "r", "b", "luma", setdiff(nms, c("r", "g", "b"))))
    }
    if (length(nms) > 0L) return(nms)
    return("m")
  }
  "m"
}

.fia_extract_snap_channel <- function(img_obj, channel = NULL) {
  if (inherits(img_obj, "fia_mask")) {
    mat <- fia_image_to_matrix(img_obj) * 255.0
    return(list(img = as_fia_image(mat), owned = TRUE, ch_name = "m", is_multi = FALSE))
  }
  if (!inherits(img_obj, "fia_image")) {
    stop("Snapping requires a fia_image (or fia_mask) input")
  }
  nms <- names(img_obj)
  is_multi <- length(img_obj) > 1L
  if (!is_multi) {
    return(list(img = img_obj, owned = FALSE, ch_name = nms[1L] %||% "m", is_multi = FALSE))
  }
  ch <- if (!is.null(channel) && nzchar(channel)) as.character(channel)[1L] else {
    if ("g" %in% nms) "g" else nms[1L]
  }
  if (identical(ch, "luma") && all(c("r", "g", "b") %in% nms)) {
    return(list(img = fia_rgb_to_luma(img_obj), owned = TRUE, ch_name = "luma", is_multi = TRUE))
  }
  if (ch %in% nms) {
    return(list(img = img_obj[[ch]], owned = FALSE, ch_name = ch, is_multi = TRUE))
  }
  list(img = img_obj[[1L]], owned = FALSE, ch_name = nms[1L], is_multi = TRUE)
}

.fia_get_snap_opts_schemas <- function() {
  build_one <- function(fn_name, skip_keys) {
    cat_obj <- tryCatch(.fia_load_catalog(), error = function(e) NULL)
    if (is.null(cat_obj)) return(list())
    ent <- tryCatch(.fia_tool_entry(fn_name), error = function(e) NULL)
    if (is.null(ent)) return(list())
    cfg_struct <- NULL
    for (p in ent$params_detailed) {
      if (!is.null(p$config_struct) && nzchar(p$config_struct)) {
        cfg_struct <- p$config_struct; break
      }
    }
    if (is.null(cfg_struct)) return(list())
    sc <- cat_obj$struct_schemas[[cfg_struct]]
    if (is.null(sc) || is.null(sc$fields)) return(list())
    defs <- tryCatch(unclass(fia_opts(fn_name)), error = function(e) list())
    out <- list()
    for (f in sc$fields) {
      fnm <- as.character(f$name %||% "")
      if (!nzchar(fnm) || (fnm %in% skip_keys)) next
      ft <- as.character(f$type %||% "")
      # Expose atomic num/int/lgl/enum fields in the advanced UI drawer
      if (grepl("^vec<|^dt\\(|^list|^json", ft)) next
      choices <- character(0)
      if (grepl('"', ft, fixed = TRUE)) {
        m <- gregexpr('"([^"]+)"', ft, perl = TRUE)
        raw_c <- regmatches(ft, m)[[1L]]
        if (length(raw_c) > 0L) choices <- gsub('^"|"$', "", raw_c)
      }
      kind <- if (length(choices) > 0L) {
        "enum"
      } else if (ft == "lgl") {
        "lgl"
      } else if (ft == "int") {
        "int"
      } else if (ft == "num") {
        "num"
      } else {
        next
      }
      dval <- defs[[fnm]]
      if (is.null(dval)) next
      out[[length(out) + 1L]] <- list(
        name = fnm, kind = kind, default = dval,
        choices = as.list(choices), doc = as.character(f$doc %||% "")
      )
    }
    out
  }
  list(
    blob = build_one("fia_snap_blob_from_seed", c("outward", "shape", "polarity", "max_radius", "handle_spacing", "grad_sigma")),
    edge = build_one("fia_snap_single_edge", c("polarity", "max_offset", "max_angle_deg", "parallel", "nearest_edge"))
  )
}

.fmt_num <- function(x, digits = 2L) {
  v <- round(as.numeric(x), digits)
  trimws(formatC(v, format = "fg", digits = max(1L, digits + 4L)))
}

.fmt_r_scalar <- function(v) {
  if (is.logical(v)) return(if (isTRUE(v)) "TRUE" else "FALSE")
  if (is.character(v)) return(paste0('"', gsub('"', '\\"', v, fixed = TRUE), '"'))
  if (is.integer(v)) return(paste0(v, "L"))
  .fmt_num(v, 3L)
}

.format_snap_r_call <- function(mode, ch_info, guess, params, opts_overrides) {
  img_arg <- if (isTRUE(ch_info$is_multi)) {
    if (identical(ch_info$ch_name, "luma")) "fia_rgb_to_luma(input)" else paste0("input$", ch_info$ch_name)
  } else {
    "input"
  }
  args <- c(img_arg)
  fn <- "fia_snap_blob_from_seed"

  add_if_diff <- function(nm, val, def_val) {
    if (is.null(val)) return()
    if (is.logical(def_val)) {
      if (isTRUE(val) != isTRUE(def_val)) args <<- c(args, paste0(nm, " = ", if (isTRUE(val)) "TRUE" else "FALSE"))
    } else if (is.character(def_val)) {
      if (!identical(as.character(val), def_val)) args <<- c(args, paste0(nm, ' = "', val, '"'))
    } else if (is.integer(def_val)) {
      if (as.integer(round(as.numeric(val))) != def_val) args <<- c(args, paste0(nm, " = ", as.integer(round(as.numeric(val))), "L"))
    } else {
      if (abs(as.numeric(val) - def_val) > 1e-6) args <<- c(args, paste0(nm, " = ", .fmt_num(val, 3L)))
    }
  }

  if (mode == "blob_seed") {
    fn <- "fia_snap_blob_from_seed"
    args <- c(args, sprintf("seed = c(%s, %s)", .fmt_num(guess$x, 1L), .fmt_num(guess$y, 1L)))
    add_if_diff("polarity", params$polarity, "start_any")
    add_if_diff("max_radius", params$max_radius, 150)
    add_if_diff("handle_spacing", params$handle_spacing, 12)
    add_if_diff("grad_sigma", params$grad_sigma, 1.1)
  } else if (mode == "blob_circle") {
    fn <- "fia_snap_blob_from_circle"
    args <- c(args, sprintf("center = c(%s, %s)", .fmt_num(guess$x, 1L), .fmt_num(guess$y, 1L)),
              sprintf("radius = %s", .fmt_num(guess$rx, 1L)))
    add_if_diff("outward", params$outward, TRUE)
    add_if_diff("polarity", params$polarity, "start_any")
    add_if_diff("handle_spacing", params$handle_spacing, 12)
    add_if_diff("grad_sigma", params$grad_sigma, 1.1)
  } else if (mode == "blob_box") {
    fn <- "fia_snap_blob_from_box"
    args <- c(args, sprintf("roi = c(%dL, %dL, %dL, %dL)",
                            as.integer(round(guess$x)), as.integer(round(guess$y)),
                            max(2L, as.integer(round(guess$width))), max(2L, as.integer(round(guess$height)))))
    add_if_diff("outward", params$outward, TRUE)
    add_if_diff("polarity", params$polarity, "start_any")
    add_if_diff("handle_spacing", params$handle_spacing, 12)
    add_if_diff("grad_sigma", params$grad_sigma, 1.1)
  } else if (mode == "blob_contour") {
    fn <- "fia_snap_blob_from_contour"
    xs <- paste(vapply(guess$points, function(p) .fmt_num(p$x, 1L), character(1)), collapse = ", ")
    ys <- paste(vapply(guess$points, function(p) .fmt_num(p$y, 1L), character(1)), collapse = ", ")
    args <- c(args, sprintf("init_contour = data.table(x = c(%s), y = c(%s))", xs, ys))
    add_if_diff("outward", params$outward, TRUE)
    add_if_diff("polarity", params$polarity, "start_any")
    add_if_diff("handle_spacing", params$handle_spacing, 12)
    add_if_diff("grad_sigma", params$grad_sigma, 1.1)
  } else if (mode == "circle") {
    fn <- "fia_snap_circle"
    r_val <- as.numeric(guess$rx %||% 0)
    args <- c(args, sprintf("center = c(%s, %s)", .fmt_num(guess$x, 1L), .fmt_num(guess$y, 1L)))
    if (r_val > 1.5) args <- c(args, sprintf("radius = %s", .fmt_num(r_val, 1L)))
    add_if_diff("outward", params$outward, TRUE)
    add_if_diff("polarity", params$polarity, "start_any")
    if (isTRUE(params$outward)) add_if_diff("max_radius", params$max_radius, 150)
    add_if_diff("grad_sigma", params$grad_sigma, 1.1)
  } else if (mode == "edge") {
    fn <- "fia_snap_single_edge"
    p0 <- guess$points[[1L]]; p1 <- guess$points[[2L]]
    args <- c(args,
              sprintf("guess_p0 = c(%s, %s)", .fmt_num(p0$x, 1L), .fmt_num(p0$y, 1L)),
              sprintf("guess_p1 = c(%s, %s)", .fmt_num(p1$x, 1L), .fmt_num(p1$y, 1L)))
    add_if_diff("search_dir", params$search_dir, 1L)
    add_if_diff("polarity", params$polarity, "start_any")
    add_if_diff("max_offset", params$max_offset, 25)
    add_if_diff("max_angle_deg", params$max_angle_deg, 10)
    add_if_diff("nearest_edge", params$nearest_edge, TRUE)
  } else if (mode == "corridor") {
    fn <- "fia_snap_corridor_edges"
    p0 <- guess$points[[1L]]; p1 <- guess$points[[2L]]
    args <- c(args,
              sprintf("guess_p0 = c(%s, %s)", .fmt_num(p0$x, 1L), .fmt_num(p0$y, 1L)),
              sprintf("guess_p1 = c(%s, %s)", .fmt_num(p1$x, 1L), .fmt_num(p1$y, 1L)))
    add_if_diff("polarity", params$polarity, "start_any")
    add_if_diff("max_offset", params$max_offset, 25)
    add_if_diff("max_angle_deg", params$max_angle_deg, 10)
    add_if_diff("parallel", params$parallel, FALSE)
    add_if_diff("nearest_edge", params$nearest_edge, TRUE)
  } else if (mode == "quad") {
    con <- as.character(params$constraint %||% "free_quad")
    fn <- if (con == "rectangle") {
      "fia_snap_rectangle_edges"
    } else if (con == "parallelogram") {
      "fia_snap_parallelogram_edges"
    } else {
      "fia_snap_quad_edges"
    }
    if (!is.null(guess$points) && length(guess$points) == 4L) {
      xs <- paste(vapply(guess$points, function(p) .fmt_num(p$x, 1L), character(1)), collapse = ", ")
      ys <- paste(vapply(guess$points, function(p) .fmt_num(p$y, 1L), character(1)), collapse = ", ")
      args <- c(args, sprintf("guess = data.table(x = c(%s), y = c(%s))", xs, ys))
    } else {
      args <- c(args, sprintf("guess = c(%dL, %dL, %dL, %dL)",
                              as.integer(round(guess$x)), as.integer(round(guess$y)),
                              max(2L, as.integer(round(guess$width))), max(2L, as.integer(round(guess$height)))))
    }
    add_if_diff("polarity", params$polarity, "start_any")
    add_if_diff("max_offset", params$max_offset, 25)
    add_if_diff("max_angle_deg", params$max_angle_deg, 10)
    add_if_diff("span_frac", params$span_frac, 0.72)
  }

  if (is.list(opts_overrides) && length(opts_overrides) > 0L) {
    o_parts <- vapply(names(opts_overrides), function(k) paste0(k, " = ", .fmt_r_scalar(opts_overrides[[k]])), character(1))
    args <- c(args, paste0("opts = list(", paste(o_parts, collapse = ", "), ")"))
  }

  list(tool = fn, r_call = paste0(fn, "(", paste(args, collapse = ", "), ")"))
}

# Execute a single live C++ snap request (used both by POST /api/snap and unit tests!)
.fia_exec_snap_request <- function(img_obj, req) {
  t0 <- proc.time()[3]
  mode <- as.character(req$mode %||% "blob_seed")
  channel <- req$channel %||% NULL
  guess <- req$guess %||% list()
  params <- req$params %||% list()
  raw_opts <- req$opts %||% list()
  opts_clean <- if (is.list(raw_opts) && length(raw_opts) > 0L) raw_opts else NULL

  ch_info <- .fia_extract_snap_channel(img_obj, channel)
  on.exit(if (isTRUE(ch_info$owned)) fia_release(ch_info$img), add = TRUE)
  ch <- ch_info$img

  pol <- .normalize_snap_polarity(params$polarity %||% "start_any")
  outward <- isTRUE(if (is.null(params$outward)) TRUE else as.logical(params$outward))
  max_radius <- as.numeric(params$max_radius %||% 150)
  handle_spacing <- as.numeric(params$handle_spacing %||% 12)
  grad_sigma <- as.numeric(params$grad_sigma %||% 1.1)
  search_dir <- if (as.numeric(params$search_dir %||% 1) < 0) -1L else 1L
  max_offset <- as.numeric(params$max_offset %||% 25)
  max_angle_deg <- as.numeric(params$max_angle_deg %||% 10)
  parallel <- isTRUE(as.logical(params$parallel %||% FALSE))
  nearest_edge <- isTRUE(if (is.null(params$nearest_edge)) TRUE else as.logical(params$nearest_edge))
  constraint <- .normalize_snap_constraint(params$constraint %||% "free_quad")
  span_frac <- as.numeric(params$span_frac %||% 0.72)

  norm_params <- list(
    polarity = pol, outward = outward, max_radius = max_radius,
    handle_spacing = handle_spacing, grad_sigma = grad_sigma,
    search_dir = search_dir, max_offset = max_offset,
    max_angle_deg = max_angle_deg, parallel = parallel,
    nearest_edge = nearest_edge, constraint = constraint, span_frac = span_frac
  )

  pts_df_to_list <- function(df) {
    if (is.null(df) || nrow(df) == 0L) return(list())
    lapply(seq_len(nrow(df)), function(i) list(x = as.numeric(df$x[i]), y = as.numeric(df$y[i])))
  }

  roi_out <- NULL
  extras <- list()
  metrics <- list()
  valid <- FALSE

  if (mode == "blob_seed") {
    res <- fia_snap_blob_from_seed(ch, seed = c(as.numeric(guess$x), as.numeric(guess$y)),
                                   polarity = pol, max_radius = max_radius,
                                   handle_spacing = handle_spacing, grad_sigma = grad_sigma, opts = opts_clean)
    valid <- isTRUE(res$valid) && !is.null(res$contour_img) && nrow(res$contour_img) >= 3L
    metrics <- list(
      valid = valid, area = round(as.numeric(res$area %||% 0), 1),
      circularity = round(as.numeric(res$circularity %||% 0), 3),
      edge_strength = round(as.numeric(res$mean_edge_strength %||% 0), 2),
      uniformity = round(as.numeric(res$mean_uniformity %||% 0), 2)
    )
    if (valid) {
      roi_out <- list(kind = "polygon", role = "snap_blob", points = pts_df_to_list(res$contour_img))
    }
  } else if (mode == "blob_circle") {
    res <- fia_snap_blob_from_circle(ch, center = c(as.numeric(guess$x), as.numeric(guess$y)),
                                     radius = max(1, as.numeric(guess$rx %||% 10)),
                                     outward = outward, polarity = pol,
                                     handle_spacing = handle_spacing, grad_sigma = grad_sigma, opts = opts_clean)
    valid <- isTRUE(res$valid) && !is.null(res$contour_img) && nrow(res$contour_img) >= 3L
    metrics <- list(
      valid = valid, area = round(as.numeric(res$area %||% 0), 1),
      circularity = round(as.numeric(res$circularity %||% 0), 3),
      edge_strength = round(as.numeric(res$mean_edge_strength %||% 0), 2),
      uniformity = round(as.numeric(res$mean_uniformity %||% 0), 2)
    )
    if (valid) {
      roi_out <- list(kind = "polygon", role = "snap_blob", points = pts_df_to_list(res$contour_img))
    }
  } else if (mode == "blob_box") {
    box_vec <- c(as.integer(round(as.numeric(guess$x))), as.integer(round(as.numeric(guess$y))),
                 max(2L, as.integer(round(as.numeric(guess$width)))), max(2L, as.integer(round(as.numeric(guess$height)))))
    res <- fia_snap_blob_from_box(ch, roi = box_vec, outward = outward, polarity = pol,
                                  handle_spacing = handle_spacing, grad_sigma = grad_sigma, opts = opts_clean)
    valid <- isTRUE(res$valid) && !is.null(res$contour_img) && nrow(res$contour_img) >= 3L
    metrics <- list(
      valid = valid, area = round(as.numeric(res$area %||% 0), 1),
      circularity = round(as.numeric(res$circularity %||% 0), 3),
      edge_strength = round(as.numeric(res$mean_edge_strength %||% 0), 2),
      uniformity = round(as.numeric(res$mean_uniformity %||% 0), 2)
    )
    if (valid) {
      roi_out <- list(kind = "polygon", role = "snap_blob", points = pts_df_to_list(res$contour_img))
    }
  } else if (mode == "blob_contour") {
    xs <- vapply(guess$points, function(p) as.numeric(p$x), numeric(1))
    ys <- vapply(guess$points, function(p) as.numeric(p$y), numeric(1))
    init_dt <- data.table::data.table(x = xs, y = ys)
    res <- fia_snap_blob_from_contour(ch, init_contour = init_dt, outward = outward, polarity = pol,
                                      handle_spacing = handle_spacing, grad_sigma = grad_sigma, opts = opts_clean)
    valid <- isTRUE(res$valid) && !is.null(res$contour_img) && nrow(res$contour_img) >= 3L
    metrics <- list(
      valid = valid, area = round(as.numeric(res$area %||% 0), 1),
      circularity = round(as.numeric(res$circularity %||% 0), 3),
      edge_strength = round(as.numeric(res$mean_edge_strength %||% 0), 2),
      uniformity = round(as.numeric(res$mean_uniformity %||% 0), 2)
    )
    if (valid) {
      roi_out <- list(kind = "polygon", role = "snap_blob", points = pts_df_to_list(res$contour_img))
    }
  } else if (mode == "circle") {
    r_init <- as.numeric(guess$rx %||% 0)
    if (r_init < 1.5) r_init <- 0
    res <- fia_snap_circle(ch, center = c(as.numeric(guess$x), as.numeric(guess$y)),
                           radius = r_init, outward = outward, polarity = pol,
                           max_radius = max_radius, grad_sigma = grad_sigma, opts = opts_clean)
    valid <- isTRUE(res$valid) && is.finite(res$circle_radius) && res$circle_radius > 0.5
    metrics <- list(
      valid = valid,
      radius = round(as.numeric(res$circle_radius %||% 0), 2),
      rmse = round(as.numeric(res$circle_rmse %||% 0), 3),
      inliers = round(as.numeric(res$inlier_fraction %||% 0) * 100, 1)
    )
    if (valid) {
      roi_out <- list(
        kind = "circle", role = "snap_circle",
        x = as.numeric(res$circle_center_img[1L]),
        y = as.numeric(res$circle_center_img[2L]),
        rx = as.numeric(res$circle_radius),
        ry = as.numeric(res$circle_radius),
        points = list()
      )
    }
  } else if (mode == "edge") {
    p0 <- c(as.numeric(guess$points[[1L]]$x), as.numeric(guess$points[[1L]]$y))
    p1 <- c(as.numeric(guess$points[[2L]]$x), as.numeric(guess$points[[2L]]$y))
    res <- fia_snap_single_edge(ch, guess_p0 = p0, guess_p1 = p1,
                                search_dir = search_dir, polarity = pol,
                                max_offset = max_offset, max_angle_deg = max_angle_deg,
                                nearest_edge = nearest_edge, opts = opts_clean)
    valid <- isTRUE(res$valid) && length(res$p0_img) == 2L && length(res$p1_img) == 2L
    metrics <- list(
      valid = valid,
      offset = round(as.numeric(res$offset %||% 0), 2),
      angle_deg = round(as.numeric(res$angle_deg %||% 0), 2),
      edge_strength = round(as.numeric(res$edge_strength %||% 0), 2),
      uniformity = round(as.numeric(res$uniformity %||% 0), 2)
    )
    if (valid) {
      roi_out <- list(
        kind = "line", role = "snap_edge",
        points = list(
          list(x = as.numeric(res$p0_img[1L]), y = as.numeric(res$p0_img[2L])),
          list(x = as.numeric(res$p1_img[1L]), y = as.numeric(res$p1_img[2L]))
        )
      )
    }
  } else if (mode == "corridor") {
    p0 <- c(as.numeric(guess$points[[1L]]$x), as.numeric(guess$points[[1L]]$y))
    p1 <- c(as.numeric(guess$points[[2L]]$x), as.numeric(guess$points[[2L]]$y))
    res <- fia_snap_corridor_edges(ch, guess_p0 = p0, guess_p1 = p1,
                                   polarity = pol, max_offset = max_offset,
                                   max_angle_deg = max_angle_deg, parallel = parallel,
                                   nearest_edge = nearest_edge, opts = opts_clean)
    valid <- isTRUE(res$valid) && !is.null(res$left$p0_img) && !is.null(res$right$p0_img)
    metrics <- list(
      valid = valid,
      width = round(as.numeric(res$width %||% 0), 2),
      angle_deg = round(as.numeric(res$mid_angle_deg %||% 0), 2)
    )
    if (valid) {
      # Closed non-self-intersecting 4-corner corridor polygon: L0 -> L1 -> R1 -> R0
      roi_out <- list(
        kind = "polygon", role = "corridor",
        points = list(
          list(x = as.numeric(res$left$p0_img[1L]),  y = as.numeric(res$left$p0_img[2L])),
          list(x = as.numeric(res$left$p1_img[1L]),  y = as.numeric(res$left$p1_img[2L])),
          list(x = as.numeric(res$right$p1_img[1L]), y = as.numeric(res$right$p1_img[2L])),
          list(x = as.numeric(res$right$p0_img[1L]), y = as.numeric(res$right$p0_img[2L]))
        )
      )
      if (!is.null(res$mid_p0_img) && !is.null(res$mid_p1_img)) {
        extras[[length(extras) + 1L]] <- list(
          kind = "line", color = "#facc15", dashed = TRUE,
          points = list(
            list(x = as.numeric(res$mid_p0_img[1L]), y = as.numeric(res$mid_p0_img[2L])),
            list(x = as.numeric(res$mid_p1_img[1L]), y = as.numeric(res$mid_p1_img[2L]))
          )
        )
      }
    }
  } else if (mode == "quad") {
    guess_arg <- if (!is.null(guess$points) && length(guess$points) == 4L) {
      data.table::data.table(
        x = vapply(guess$points, function(p) as.numeric(p$x), numeric(1)),
        y = vapply(guess$points, function(p) as.numeric(p$y), numeric(1))
      )
    } else {
      c(as.integer(round(as.numeric(guess$x))), as.integer(round(as.numeric(guess$y))),
        max(2L, as.integer(round(as.numeric(guess$width)))), max(2L, as.integer(round(as.numeric(guess$height)))))
    }
    res <- fia_snap_four_side_edges(ch, guess = guess_arg, constraint = constraint,
                                    polarity = pol, max_offset = max_offset,
                                    max_angle_deg = max_angle_deg, opts = opts_clean,
                                    span_frac = span_frac)
    valid <- isTRUE(res$valid) && !is.null(res$corners_img) && nrow(res$corners_img) == 4L
    metrics <- list(
      valid = valid,
      length = round(as.numeric(res$length_axis1 %||% 0), 1),
      width = round(as.numeric(res$width_axis2 %||% 0), 1),
      angle_deg = round(as.numeric(res$angle_axis1_deg %||% 0), 2)
    )
    if (valid) {
      # Keep exact [TL, TR, BL, BR] order so fia_homography_from_quad(r$points) works directly!
      roi_out <- list(kind = "quad", role = "quad", points = pts_df_to_list(res$corners_img))
    }
  } else {
    stop("Unsupported snap mode: ", mode)
  }

  elapsed_ms <- round((proc.time()[3] - t0) * 1000, 2)
  call_info <- .format_snap_r_call(mode, ch_info, guess, norm_params, opts_clean)
  snap_meta <- list(
    tool = call_info$tool,
    mode = mode,
    channel = ch_info$ch_name,
    guess = guess,
    params = norm_params,
    opts = opts_clean %||% list(),
    r_call = call_info$r_call,
    metrics = metrics,
    elapsed_ms = elapsed_ms,
    extras = extras
  )

  list(
    ok = TRUE,
    valid = valid,
    elapsed_ms = elapsed_ms,
    roi = roi_out,
    extras = extras,
    metrics = metrics,
    r_call = call_info$r_call,
    snap = snap_meta
  )
}
