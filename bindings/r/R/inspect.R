# Unified 3-Level Non-Blocking HTML5 Canvas Interactive Viewer (`fia_inspect()`)
# Supports:
#   Level 0: n-D data.table (auto dimension filters + row stepper + adjacent ROI/overlay columns)
#   Level 1: Workflow run (`fia_run_result`) step indexer (`0: input` -> step N) with scalar param chips
#   Level 2: Datatype tabs [Images | Tables | JSON / Lists | ROIs / Overlays | Vectors] with sub-indexers,
#            RGB/float32/mask/label rendering, real-time Min/Max/Gamma/Colormap sliders, histogram,
#            crisp nearest-neighbor zoom/pan, live (x, y, raw_value) HUD, and toggleable overlays!

.base64_encode <- function(raw_vec) {
  if (length(raw_vec) == 0L) return("")
  if (requireNamespace("jsonlite", quietly = TRUE)) {
    return(jsonlite::base64_enc(raw_vec))
  }
  stop("jsonlite is required for base64 encoding in fia_inspect()")
}

# Serialize any supported image/mask/labels into a compact JSON payload for the Canvas viewer
.serialize_image_entry <- function(name, obj, max_dim = 1024L) {
  if (inherits(obj, "fia_file_ref")) obj <- fia_load(obj)
  if (is.character(obj) && length(obj) == 1L && file.exists(obj)) {
    obj <- fia_read_image(obj)
    on.exit(fia_release(obj), add = TRUE)
  }

  entries <- list()

  if (inherits(obj, "fia_image")) {
    n_ch <- length(obj)
    nms <- names(obj)
    if (is.null(nms) || length(nms) != n_ch) {
      nms <- if (n_ch == 1L) "m" else paste0("ch", seq_len(n_ch))
    }
    if (n_ch >= 3L) {
      # Emit RGB composite first, followed by every named channel!
      pk_rgb <- rfia_cpp_pack_for_viewer(obj, as.integer(max_dim))
      entries[[length(entries) + 1L]] <- list(
        name = paste0(name, " (RGB)"),
        channel = "rgb",
        kind = pk_rgb$kind,
        width = pk_rgb$width,
        height = pk_rgb$height,
        orig_width = pk_rgb$orig_width,
        orig_height = pk_rgb$orig_height,
        min = 0,
        max = 255,
        b64 = .base64_encode(pk_rgb$bytes)
      )
    }
    for (ci in seq_len(n_ch)) {
      cname <- if (nzchar(nms[ci])) nms[ci] else paste0("ch", ci)
      pk <- rfia_cpp_pack_for_viewer(obj[ci], as.integer(max_dim))
      entries[[length(entries) + 1L]] <- list(
        name = paste0(name, "$", cname),
        channel = cname,
        kind = pk$kind,
        width = pk$width,
        height = pk$height,
        orig_width = pk$orig_width,
        orig_height = pk$orig_height,
        min = pk$min %||% 0,
        max = pk$max %||% 255,
        b64 = .base64_encode(pk$bytes)
      )
    }
    return(entries)
  }

  pk <- rfia_cpp_pack_for_viewer(obj, as.integer(max_dim))
  entries[[1L]] <- list(
    name = name,
    kind = pk$kind,
    width = pk$width,
    height = pk$height,
    orig_width = pk$orig_width,
    orig_height = pk$orig_height,
    num_labels = pk$num_labels %||% 0L,
    min = pk$min %||% 0,
    max = pk$max %||% 255,
    b64 = .base64_encode(pk$bytes)
  )
  entries
}

# Convert any overlay object (fia_roi, fia_roi_set, blob, quad, edge, corridor, fiducial, regions, layer)
# into a flat list of viewer-ready vector overlay primitives!
.extract_overlay_primitives <- function(name, obj) {
  prims <- list()
  if (is.null(obj)) return(prims)

  add_p <- function(kind, coords, color = "#22c55e", label = "", dashed = FALSE, x = 0, y = 0,
                    width = 0, height = 0, rx = 0, ry = 0, angle_deg = 0) {
    prims[[length(prims) + 1L]] <<- list(
      kind = kind, coords = coords, color = color, label = label, dashed = dashed,
      x = x, y = y, width = width, height = height, rx = rx, ry = ry, angle_deg = angle_deg
    )
  }

  if (inherits(obj, "fia_layer")) {
    k <- obj$kind; d <- obj$data; col <- obj$color %||% "#22c55e"
    if (k == "edge" && !is.null(d$p0_img)) {
      add_p("line", list(c(d$p0_img[1], d$p0_img[2]), c(d$p1_img[1], d$p1_img[2])), color = col)
    } else if (k == "corridor") {
      cc <- d$corridor
      if (!is.null(cc$left)) add_p("line", list(c(cc$left$p0_img[1], cc$left$p0_img[2]), c(cc$left$p1_img[1], cc$left$p1_img[2])), color = col)
      if (!is.null(cc$right)) add_p("line", list(c(cc$right$p0_img[1], cc$right$p0_img[2]), c(cc$right$p1_img[1], cc$right$p1_img[2])), color = col)
      if (!is.null(cc$mid_p0_img)) add_p("line", list(c(cc$mid_p0_img[1], cc$mid_p0_img[2]), c(cc$mid_p1_img[1], cc$mid_p1_img[2])), color = d$mid_color %||% "#facc15", dashed = TRUE)
    } else if (k == "quad") {
      pts <- if (is.list(d) && !is.null(d$corners_img)) d$corners_img else d
      if (!is.null(pts) && nrow(pts) == 4L) {
        ord <- c(1L, 2L, 4L, 3L)
        add_p("polygon", lapply(ord, function(i) c(pts$x[i], pts$y[i])), color = col)
      }
    } else if (k == "blob" && !is.null(d$blob$contour_img) && nrow(d$blob$contour_img) >= 3L) {
      pts <- d$blob$contour_img
      add_p("polygon", lapply(seq_len(nrow(pts)), function(i) c(pts$x[i], pts$y[i])), color = col)
    } else if (k == "fiducial") {
      info <- if (inherits(d, "fia_fiducial_model")) fia_fiducial_model_info(d) else d
      if (!is.null(info$corners_img) && nrow(info$corners_img) == 4L) {
        ord <- c(1L, 2L, 4L, 3L)
        add_p("polygon", lapply(ord, function(i) c(info$corners_img$x[i], info$corners_img$y[i])), color = col)
      }
    } else if (k == "rois") {
      rr <- if (is.list(d) && !is.null(d$rois) && !inherits(d, "fia_roi")) d$rois else d
      return(.extract_overlay_primitives(name, rr))
    } else if (k == "line") {
      add_p("line", list(c(d$p1[1], d$p1[2]), c(d$p2[1], d$p2[2])), color = col)
    } else if (k == "rect") {
      add_p("rect", list(), color = col, x = d$x, y = d$y, width = d$width, height = d$height)
    } else if (k == "points") {
      pts <- d$pts
      if (is.data.frame(pts)) {
        for (i in seq_len(nrow(pts))) add_p("point", list(), color = col, x = pts$x[i], y = pts$y[i])
      }
    }
    return(prims)
  }

  if (inherits(obj, "fia_roi")) {
    pts <- if (!is.null(obj$points) && nrow(obj$points) > 0L) {
      lapply(seq_len(nrow(obj$points)), function(i) c(obj$points$x[i], obj$points$y[i]))
    } else list()
    add_p(obj$kind %||% "polygon", pts, color = obj$color %||% "#22c55e",
          label = obj$label %||% "", dashed = isTRUE(obj$dashed),
          x = obj$x %||% 0, y = obj$y %||% 0, width = obj$width %||% 0, height = obj$height %||% 0,
          rx = obj$rx %||% 0, ry = obj$ry %||% 0, angle_deg = obj$angle_deg %||% 0)
    return(prims)
  }

  if (inherits(obj, "fia_roi_set")) {
    for (r in obj) prims <- c(prims, .extract_overlay_primitives(name, r))
    return(prims)
  }

  if (inherits(obj, "fia_blob_snap_result") && !is.null(obj$contour_img) && nrow(obj$contour_img) >= 3L) {
    pts <- obj$contour_img
    add_p("polygon", lapply(seq_len(nrow(pts)), function(i) c(pts$x[i], pts$y[i])), color = "#06b6d4", label = name)
    return(prims)
  }

  if (inherits(obj, "fia_four_side_edge_result") && !is.null(obj$corners_img) && nrow(obj$corners_img) == 4L) {
    pts <- obj$corners_img
    ord <- c(1L, 2L, 4L, 3L)
    add_p("polygon", lapply(ord, function(i) c(pts$x[i], pts$y[i])), color = "#22c55e", label = name)
    return(prims)
  }

  if (inherits(obj, "fia_single_edge_result") && isTRUE(obj$valid)) {
    add_p("line", list(c(obj$p0_img[1], obj$p0_img[2]), c(obj$p1_img[1], obj$p1_img[2])), color = "#ef4444", label = name)
    return(prims)
  }

  if (inherits(obj, "fia_corridor_edge_result")) {
    if (!is.null(obj$left) && isTRUE(obj$left$valid) && !is.null(obj$left$p0_img)) {
      add_p("line", list(c(obj$left$p0_img[1], obj$left$p0_img[2]), c(obj$left$p1_img[1], obj$left$p1_img[2])), color = "#22c55e", label = paste0(name, ":L"))
    }
    if (!is.null(obj$right) && isTRUE(obj$right$valid) && !is.null(obj$right$p0_img)) {
      add_p("line", list(c(obj$right$p0_img[1], obj$right$p0_img[2]), c(obj$right$p1_img[1], obj$right$p1_img[2])), color = "#22c55e", label = paste0(name, ":R"))
    }
    if (!is.null(obj$mid_p0_img) && !is.null(obj$mid_p1_img)) {
      add_p("line", list(c(obj$mid_p0_img[1], obj$mid_p0_img[2]), c(obj$mid_p1_img[1], obj$mid_p1_img[2])), color = "#facc15", label = name, dashed = TRUE)
    }
    return(prims)
  }

  if (inherits(obj, "fia_result_packet") && !is.null(obj$overlays)) {
    return(.extract_overlay_primitives(name, obj$overlays))
  }

  if (inherits(obj, "fia_radial_divider_result") && !is.null(obj$divider_rois)) {
    return(.extract_overlay_primitives(name, obj$divider_rois))
  }

  if (inherits(obj, "fia_sector_wells_result")) {
    if (!is.null(obj$well_rois)) prims <- c(prims, .extract_overlay_primitives(name, obj$well_rois))
    if (!is.null(obj$divider_rois)) prims <- c(prims, .extract_overlay_primitives(name, obj$divider_rois))
    return(prims)
  }

  if (inherits(obj, "fia_well_beads_result")) {
    if (!is.null(obj$bead_rois)) prims <- c(prims, .extract_overlay_primitives(name, obj$bead_rois))
    if (!is.null(obj$seed_rois)) prims <- c(prims, .extract_overlay_primitives(name, obj$seed_rois))
    return(prims)
  }

  prims
}

# Classify any step output (single item or multi-item list) into the 5 datatype tabs!
.classify_step_payload <- function(step_id, obj, max_dim = 1024L, max_table_rows = 200L) {
  images <- list()
  tables <- list()
  jsons <- list()
  overlays <- list()
  vectors <- list()

  ingest_one <- function(nm, val) {
    if (is.null(val)) return()
    if (inherits(val, "fia_image") || inherits(val, "fia_mask") ||
        inherits(val, "fia_labels") || inherits(val, "fia_file_ref")) {
      imgs <- .serialize_image_entry(nm, val, max_dim = max_dim)
      images <<- c(images, imgs)
      return()
    }
    if (inherits(val, "fia_grad_field")) {
      images <<- c(images, .serialize_image_entry(paste0(nm, "$smooth"), val$smooth, max_dim = max_dim))
      images <<- c(images, .serialize_image_entry(paste0(nm, "$gx"), val$gx, max_dim = max_dim))
      images <<- c(images, .serialize_image_entry(paste0(nm, "$gy"), val$gy, max_dim = max_dim))
      return()
    }
    if (inherits(val, "fia_fiducial_model")) {
      info <- fia_fiducial_model_info(val)
      info$homography <- NULL
      jsons[[length(jsons) + 1L]] <<- list(name = nm, value = info)
      ov <- .extract_overlay_primitives(nm, info)
      if (length(ov) > 0L) overlays[[length(overlays) + 1L]] <<- list(name = nm, primitives = ov)
      return()
    }
    if (data.table::is.data.table(val) || is.data.frame(val)) {
      nr <- nrow(val)
      sub <- utils::head(as.data.frame(val), max_table_rows)
      # Drop list-columns from HTML table preview safely
      keep_c <- !vapply(sub, is.list, logical(1))
      sub <- sub[, keep_c, drop = FALSE]
      tables[[length(tables) + 1L]] <<- list(
        name = nm, nrow = nr, ncol = ncol(sub),
        cols = names(sub),
        rows = lapply(seq_len(nrow(sub)), function(r) unname(as.list(sub[r, , drop = FALSE])))
      )
      # Also populate Vectors tab for long columnar tables (e.g. LineProfileResult, BaselineALSResult)
      if (nr > 8L) {
        for (cn in names(val)) {
          col <- val[[cn]]
          if (is.numeric(col) && is.null(dim(col))) {
            vv <- as.numeric(col)
            if (length(vv) > 512L) vv <- vv[round(seq(1, length(vv), length.out = 512L))]
            vectors[[length(vectors) + 1L]] <<- list(name = paste0(nm, "$", cn), values = vv, orig_len = nr)
          }
        }
      }
      # Surface LineProfileResult scan segment (x, y, signal) as a selectable line overlay!
      if (nr >= 2L && all(c("x", "y", "signal") %in% names(val)) &&
          is.numeric(val$x) && is.numeric(val$y)) {
        x0 <- as.numeric(val$x[1L]); y0 <- as.numeric(val$y[1L])
        x1 <- as.numeric(val$x[nr]); y1 <- as.numeric(val$y[nr])
        if (all(is.finite(c(x0, y0, x1, y1)))) {
          overlays[[length(overlays) + 1L]] <<- list(
            name = nm,
            primitives = list(list(
              kind = "line",
              coords = list(c(x0, y0), c(x1, y1)),
              color = "#38bdf8", label = nm, dashed = TRUE,
              x = 0, y = 0, width = 0, height = 0, rx = 0, ry = 0, angle_deg = 0
            ))
          )
        }
      }
      # Surface any table-level metadata (e.g. band_samples, iterations via fia_meta())
      meta <- fia_meta(val)
      if (length(meta) > 0L) {
        jsons[[length(jsons) + 1L]] <<- list(name = paste0("fia_meta(", nm, ")"), value = meta)
      }
      return()
    }
    if (inherits(val, "fia_roi") || inherits(val, "fia_roi_set")) {
      ov <- .extract_overlay_primitives(nm, val)
      if (length(ov) > 0L) overlays[[length(overlays) + 1L]] <<- list(name = nm, primitives = ov)
      jsons[[length(jsons) + 1L]] <<- list(name = nm, value = unclass(val))
      return()
    }
    if (is.numeric(val) && is.null(dim(val)) && length(val) > 4L) {
      # Downsample very long 1D vectors to 512 points for snappy SVG chart
      vv <- as.numeric(val)
      if (length(vv) > 512L) vv <- vv[round(seq(1, length(vv), length.out = 512L))]
      vectors[[length(vectors) + 1L]] <<- list(name = nm, values = vv, orig_len = length(val))
      return()
    }
    if (is.list(val)) {
      ov <- .extract_overlay_primitives(nm, val)
      if (length(ov) > 0L) overlays[[length(overlays) + 1L]] <<- list(name = nm, primitives = ov)
      # If this is a plain list holding multiple images/tables/lists, expand its children cleanly!
      if (!inherits(val, "fia_result_packet") && !inherits(val, "fia_blob_snap_result") &&
          !inherits(val, "fia_four_side_edge_result") && !inherits(val, "fia_single_edge_result") &&
          !inherits(val, "fia_line_profile_result") && !inherits(val, "fia_baseline_als_result")) {
        has_img_child <- any(vapply(val, function(z) inherits(z, "fia_image") || inherits(z, "fia_mask") ||
                                      inherits(z, "fia_labels") || inherits(z, "fia_file_ref"), logical(1)))
        if (has_img_child) {
          cnms <- names(val) %||% paste0("item", seq_along(val))
          for (i in seq_along(val)) ingest_one(paste0(nm, "$", cnms[i]), val[[i]])
          return()
        }
      }
      # Extract any 1D numeric vectors inside result structs (e.g. ALS baseline/corrected, line profile signal)
      if (!is.null(names(val))) {
        for (kn in names(val)) {
          kv <- val[[kn]]
          if (is.numeric(kv) && is.null(dim(kv)) && length(kv) > 8L) {
            vv <- as.numeric(kv)
            if (length(vv) > 512L) vv <- vv[round(seq(1, length(vv), length.out = 512L))]
            vectors[[length(vectors) + 1L]] <<- list(name = paste0(nm, "$", kn), values = vv, orig_len = length(kv))
          }
        }
      }
      # Sanitize external pointers before JSON
      clean_list <- function(z) {
        if (typeof(z) == "externalptr") return(paste0("<", class(z)[1], ">"))
        if (is.list(z) && !is.data.frame(z)) return(lapply(z, clean_list))
        z
      }
      jsons[[length(jsons) + 1L]] <<- list(name = nm, value = clean_list(val))
      return()
    }
    # Scalar number / string / boolean
    jsons[[length(jsons) + 1L]] <<- list(name = nm, value = val)
  }

  ingest_one(step_id, obj)
  list(images = images, tables = tables, jsons = jsons, overlays = overlays, vectors = vectors)
}

.build_run_record <- function(run, row_label = "Run 1", dims = list(), extra_overlays = list(), max_dim = 1024L) {
  wf <- attr(run, "workflow")
  inps <- attr(run, "inputs") %||% list()
  tms <- attr(run, "timings_ms") %||% numeric(0)
  steps_out <- list()

  # Step 0: Input(s)
  if (length(inps) > 0L) {
    p0 <- list(images = list(), tables = list(), jsons = list(), overlays = extra_overlays, vectors = list())
    for (nm in names(inps)) {
      sub <- .classify_step_payload(nm, inps[[nm]], max_dim = max_dim)
      p0$images <- c(p0$images, sub$images)
      p0$tables <- c(p0$tables, sub$tables)
      p0$jsons <- c(p0$jsons, sub$jsons)
      p0$overlays <- c(p0$overlays, sub$overlays)
      p0$vectors <- c(p0$vectors, sub$vectors)
    }
    steps_out[[1L]] <- list(
      index = 0L, id = "input", expr = "Workflow Input", params = list(), elapsed_ms = 0,
      payload = p0
    )
  }

  # Steps 1..N
  wf_steps <- if (!is.null(wf)) unclass(wf)$steps else list()
  for (i in seq_along(run)) {
    sid <- names(run)[i]
    st_meta <- if (i <= length(wf_steps)) wf_steps[[i]] else list(expr_text = sid, scalar_params = list())
    pl <- .classify_step_payload(sid, run[[sid]], max_dim = max_dim)
    if (length(extra_overlays) > 0L) pl$overlays <- c(pl$overlays, extra_overlays)
    steps_out[[length(steps_out) + 1L]] <- list(
      index = i,
      id = sid,
      expr = st_meta$expr_text %||% sid,
      params = st_meta$scalar_params %||% list(),
      elapsed_ms = round(as.numeric(tms[sid] %||% 0), 2),
      payload = pl
    )
  }

  list(label = row_label, dims = dims, steps = steps_out)
}

.render_inspect_html <- function(viewer_data, title = "rfia Inspector") {
  data_json <- as.character(jsonlite::toJSON(viewer_data, auto_unbox = TRUE, null = "null", na = "null"))
  # Prevent accidental </script> injection inside embedded JSON
  data_json <- gsub("</", "<\\/", data_json, fixed = TRUE)

  paste0('<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="utf-8" />
<meta name="viewport" content="width=device-width,initial-scale=1" />
<title>', title, '</title>
<style>
  * { box-sizing: border-box; }
  body { margin: 0; font-family: -apple-system, BlinkMacSystemFont, "Segoe UI", Roboto, sans-serif;
         background: #0f172a; color: #e2e8f0; display: flex; flex-direction: column; height: 100vh; overflow: hidden; }
  .bar { background: #1e293b; border-bottom: 1px solid #334155; padding: 6px 10px;
         display: flex; flex-wrap: wrap; align-items: center; gap: 8px; font-size: 12px; }
  .bar-dim { background: #172033; gap: 6px; padding: 5px 10px; }
  .row-nav { display: inline-flex; align-items: center; gap: 6px; flex-shrink: 0; }
  .row-info { font-weight: 600; color: #e2e8f0; max-width: 360px; overflow: hidden; text-overflow: ellipsis;
              white-space: nowrap; font-size: 12px; }
  .dim-sep { width: 1px; height: 18px; background: #334155; margin: 0 2px; flex-shrink: 0; }
  .flt-chips { display: inline-flex; flex-wrap: wrap; align-items: center; gap: 5px; }
  .flt-chip { display: inline-flex; align-items: center; gap: 4px; background: #0f172a;
              border: 1px solid #334155; border-radius: 5px; padding: 2px 5px; font-size: 11.5px; }
  .flt-chip.active { border-color: #38bdf8; }
  .flt-lbl { color: #93c5fd; font-family: ui-monospace, SFMono-Regular, Menlo, monospace; font-size: 11px; }
  .flt-chip select { border: none; background: transparent; padding: 1px 2px; font-size: 11.5px; max-width: 170px; }
  .flt-add { font-size: 11.5px; padding: 2px 6px; color: #94a3b8; border-style: dashed; }
  .flt-add:hover { color: #e2e8f0; border-color: #38bdf8; }
  .bar-step { background: #1e293b; flex-direction: column; align-items: stretch; gap: 6px; }
  .step-row { display: flex; flex-wrap: wrap; align-items: center; gap: 6px; }
  .step-call { display: flex; flex-wrap: wrap; align-items: center; gap: 8px; padding-top: 5px; border-top: 1px solid #334155; }
  .bar-tabs { background: #0f172a; border-bottom: 1px solid #334155; padding: 4px 10px; gap: 4px; }
  .btn { background: #334155; color: #f8fafc; border: 1px solid #475569; border-radius: 4px;
         padding: 3px 8px; cursor: pointer; font-size: 12px; }
  .btn:hover:not(:disabled) { background: #475569; }
  .btn:disabled { opacity: 0.42; cursor: not-allowed; }
  .btn.active { background: #2563eb; border-color: #3b82f6; }
  .btn-run { font-weight: 600; transition: all 0.15s ease; }
  .btn-run.dirty { background: #10b981; color: #052e16; border-color: #34d399;
                   box-shadow: 0 0 0 2px rgba(16,185,129,0.28); }
  .btn-run.dirty:hover:not(:disabled) { background: #34d399; color: #022c22; }
  .pill { background: #1e293b; color: #cbd5e1; border: 1px solid #475569; border-radius: 12px;
          padding: 2px 9px; cursor: pointer; font-size: 11px; position: relative; }
  .pill.active { background: #0284c7; color: #fff; border-color: #38bdf8; }
  .pill.step-dirty::after { content: ""; position: absolute; top: -2px; right: -2px; width: 7px; height: 7px;
                            border-radius: 50%; background: #f59e0b; border: 1px solid #0f172a; }
  .bar-live { background: #131c2e; border-bottom: 1px solid #334155; padding: 5px 10px;
              display: none; align-items: center; gap: 8px; flex-wrap: wrap; font-size: 12px; }
  .live-status { font-family: ui-monospace, SFMono-Regular, Menlo, monospace; font-size: 11.5px; color: #94a3b8; }
  .live-status.ok { color: #34d399; }
  .live-status.busy { color: #fbbf24; }
  .live-status.err { color: #fb7185; font-weight: 600; }
  .param-side { width: 270px; background: #162033; border-left: 1px solid #334155; padding: 10px;
                overflow-y: auto; display: none; flex-direction: column; gap: 10px; font-size: 12px; flex-shrink: 0; }
  .param-side.vis { display: flex; }
  .seg { display: inline-flex; background: #0f172a; border: 1px solid #334155; border-radius: 5px; overflow: hidden; }
  .seg button { background: transparent; color: #94a3b8; border: none; padding: 3px 8px; font-size: 11px; cursor: pointer; }
  .seg button.active { background: #0284c7; color: #fff; font-weight: 600; }
  .param-grp { display: flex; flex-direction: column; gap: 6px; padding-bottom: 8px; border-bottom: 1px solid #24324a; }
  .param-grp-hdr { font-family: ui-monospace, SFMono-Regular, Menlo, monospace; font-size: 11px; color: #38bdf8;
                   font-weight: 700; cursor: pointer; display: flex; justify-content: space-between; align-items: center; }
  .param-item { display: flex; flex-direction: column; gap: 4px; background: #0f172a; border: 1px solid #24324a;
                border-radius: 6px; padding: 6px 8px; }
  .param-item.pending { border-color: #f59e0b; box-shadow: inset 2px 0 0 #f59e0b; }
  .param-item.tuned:not(.pending) { border-color: #0284c7; }
  .param-item.invalid { border-color: #ef4444 !important; box-shadow: inset 2px 0 0 #ef4444 !important; }
  .param-item.invalid input[type="number"] { border-color: #ef4444; color: #fca5a5; }
  .param-hint { font-size: 9.5px; color: #64748b; font-family: ui-monospace, monospace; margin-left: auto; margin-right: 4px; }
  .param-err { font-size: 10px; color: #f87171; line-height: 1.25; }
  .param-head { display: flex; align-items: center; justify-content: space-between; gap: 6px; }
  .param-lbl { font-family: ui-monospace, SFMono-Regular, Menlo, monospace; font-size: 11.5px; color: #e2e8f0;
               display: flex; align-items: center; gap: 5px; }
  .pdot { width: 6px; height: 6px; border-radius: 50%; display: inline-block; background: #f59e0b; }
  .pdot.tuned { background: #38bdf8; }
  .param-rev { background: transparent; border: none; color: #94a3b8; cursor: pointer; font-size: 12px; padding: 0 3px; }
  .param-rev:hover { color: #fff; }
  .param-item.is-default { opacity: 0.88; border-style: dashed; }
  .param-def-toggle { background: #0f172a; color: #94a3b8; border: 1px dashed #334155; border-radius: 5px;
                      padding: 4px 7px; font-size: 11px; cursor: pointer; text-align: left; width: 100%; }
  .param-def-toggle:hover { color: #e2e8f0; border-color: #475569; background: #1e293b; }
  .param-def-box { display: flex; flex-direction: column; gap: 6px; padding-left: 4px; border-left: 2px solid #334155; }
  .param-lbl.has-tip { cursor: help; border-bottom: 1px dotted #475569; }
  .param-tip-q { display: inline-flex; align-items: center; justify-content: center; width: 13px; height: 13px;
                 border-radius: 50%; background: #1e293b; border: 1px solid #475569; color: #94a3b8;
                 font-size: 9px; font-weight: 700; margin-left: 4px; cursor: help; flex-shrink: 0; }
  .param-tip-q:hover { color: #e2e8f0; border-color: #38bdf8; }
  .fia-tip-pop { position: fixed; z-index: 9999; max-width: 280px; background: #0f172a; color: #e2e8f0;
                 border: 1px solid #38bdf8; border-radius: 6px; padding: 7px 9px; font-size: 11.5px;
                 line-height: 1.4; box-shadow: 0 8px 24px rgba(0,0,0,0.55); pointer-events: none;
                 opacity: 0; transition: opacity 0.12s; }
  .fia-tip-pop.show { opacity: 1; }
  .fia-tip-pop .tip-hdr { font-weight: 700; color: #7dd3fc; margin-bottom: 2px; font-family: ui-monospace, SFMono-Regular, Menlo, monospace; font-size: 11px; }
  .fia-tip-pop .tip-rng { color: #94a3b8; font-size: 10.5px; margin-top: 3px; }
  input[type="text"] { background: #1e293b; color: #e2e8f0; border: 1px solid #475569; border-radius: 4px; padding: 3px 6px; font-size: 12px; width: 100%; }
  .toast-msg { position: fixed; bottom: 14px; right: 14px; background: #10b981; color: #052e16; font-weight: 700;
               padding: 6px 12px; border-radius: 6px; font-size: 12px; opacity: 0; pointer-events: none; transition: opacity 0.18s; z-index: 99; }
  .toast-msg.show { opacity: 1; }
  .chip { background: #0f172a; border: 1px solid #334155; border-radius: 4px; padding: 1px 6px;
          font-family: ui-monospace, SFMono-Regular, Menlo, monospace; font-size: 11px; color: #93c5fd; }
  .expr { font-family: ui-monospace, SFMono-Regular, Menlo, monospace; font-size: 11.5px; color: #cbd5e1; }
  select, input[type="number"] { background: #0f172a; color: #e2e8f0; border: 1px solid #475569;
                                 border-radius: 4px; padding: 2px 5px; font-size: 12px; }
  input[type="range"] { accent-color: #38bdf8; }
  .main { flex: 1; display: flex; overflow: hidden; min-height: 0; }
  .canvas-wrap { flex: 1; position: relative; overflow: hidden; background: #020617; cursor: grab; min-height: 120px; }
  .canvas-wrap:active { cursor: grabbing; }
  #viewCanvas { position: absolute; left: 0; top: 0; image-rendering: pixelated; }
  .hud { position: absolute; left: 8px; bottom: 8px; background: rgba(15,23,42,0.86);
         border: 1px solid #334155; border-radius: 5px; padding: 4px 8px; font-size: 11px;
         font-family: ui-monospace, SFMono-Regular, Menlo, monospace; pointer-events: none; }
  .side { width: 255px; background: #1e293b; border-left: 1px solid #334155; padding: 10px;
          overflow-y: auto; display: flex; flex-direction: column; gap: 10px; font-size: 12px; }
  .sec-title { font-size: 11px; font-weight: 700; text-transform: uppercase; letter-spacing: 0.05em; color: #94a3b8; }
  .row-ctrl { display: flex; align-items: center; justify-content: space-between; gap: 6px; }
  .pane { flex: 1; width: 100%; min-height: 0; overflow: auto; padding: 12px; display: none; }
  .pane.active { display: flex; flex-direction: column; gap: 10px; }
  #pane-images.active { display: flex; flex-direction: row; padding: 0; gap: 0; overflow: hidden; }
  table.dt { border-collapse: collapse; font-size: 12px; width: 100%; background: #1e293b; }
  table.dt th, table.dt td { border: 1px solid #334155; padding: 4px 7px; text-align: left; white-space: nowrap; }
  table.dt th { background: #0f172a; position: sticky; top: 0; color: #93c5fd; }
  pre.json { background: #020617; border: 1px solid #334155; border-radius: 6px; padding: 10px;
             font-size: 12px; overflow: auto; color: #a5f3fc; margin: 0; }
  #histCanvas { width: 100%; height: 54px; background: #0f172a; border: 1px solid #334155; border-radius: 4px; }
  .ov-slot { display: flex; flex-direction: column; gap: 4px; }
  .ov-row { display: flex; align-items: center; gap: 4px; }
  .ov-row select { flex: 1; min-width: 0; font-size: 11.5px; padding: 2px 4px; }
  .ov-dot { width: 10px; height: 10px; border-radius: 50%; flex-shrink: 0; border: 1px solid rgba(255,255,255,0.3); }
  .ov-dot-rainbow { background: conic-gradient(#e6194b, #ffe119, #3cb44b, #0082c8, #911eb4, #e6194b); }
  .ov-icon-btn { background: #0f172a; color: #cbd5e1; border: 1px solid #475569; border-radius: 4px;
                 padding: 1px 5px; font-size: 11px; cursor: pointer; flex-shrink: 0; line-height: 1.4; }
  .ov-icon-btn:hover { background: #334155; color: #fff; }
  .ov-icon-btn.active { background: #0284c7; color: #fff; border-color: #38bdf8; }
  .ov-icon-btn.del:hover { background: #be123c; color: #fff; border-color: #fb7185; }
  .ov-tray { padding: 6px 7px; background: #0f172a; border: 1px solid #334155; border-radius: 5px;
             display: flex; flex-direction: column; gap: 5px; font-size: 11px; }
  .ov-tray-row { display: flex; align-items: center; justify-content: space-between; gap: 6px; }
  .ov-color-in { width: 28px; height: 20px; padding: 0; border: 1px solid #475569; border-radius: 3px;
                 background: transparent; cursor: pointer; }
  .ov-badge { font-size: 10.5px; color: #94a3b8; background: #1e293b; border: 1px solid #334155;
              border-radius: 4px; padding: 1px 6px; }
  .backdrop-tag { font-size: 11px; color: #94a3b8; font-style: italic; margin-left: 4px; }
</style>
</head>
<body>
<div id="dimBar" class="bar bar-dim" style="display:none;"></div>
<div id="liveBar" class="bar-live">
  <button id="btnRunUpdates" class="btn btn-run" disabled title="Click or press Cmd/Ctrl+Enter (or Enter inside a parameter box) to re-run modified steps">&#9654; Run (Cmd+Enter)</button>
  <button id="btnResetParams" class="btn" disabled title="Revert all tuned parameters to original workflow values">Reset</button>
  <button id="btnCopyWf" class="btn" title="Copy updated fia_workflow() R code to clipboard">Copy Workflow</button>
  <button id="btnToggleParams" class="btn active" title="Show/hide workflow parameter widgets">Params</button>
  <span id="liveStatus" class="live-status">&#9679; Ready</span>
</div>
<div id="stepBar" class="bar bar-step" style="display:none;"></div>
<div id="tabBar" class="bar bar-tabs"></div>

<div class="main">
  <div id="pane-images" class="pane">
    <div style="flex:1; display:flex; flex-direction:column; min-width:0;">
      <div id="imgSubBar" class="bar" style="background:#0f172a; padding:4px 8px;"></div>
      <div id="canvasWrap" class="canvas-wrap">
        <canvas id="viewCanvas"></canvas>
        <div id="hud" class="hud">(x, y) —</div>
      </div>
    </div>
    <div class="side">', .fia_display_window_html(include_zoom = TRUE), '
      <div class="row-ctrl">
        <span class="sec-title">Overlays</span>
        <button class="ov-icon-btn" id="btnClearOverlays" style="display:none;" title="Remove all active overlays">Clear</button>
      </div>
      <div id="overlayList" style="display:flex; flex-direction:column; gap:5px;"></div>
    </div>
  </div>

  <div id="pane-tables" class="pane"></div>
  <div id="pane-jsons" class="pane"></div>
  <div id="pane-overlays" class="pane"></div>
  <div id="pane-vectors" class="pane"></div>

  <div id="paramSide" class="param-side">
    <div class="row-ctrl" style="flex-wrap:wrap;">
      <span class="sec-title">Parameters</span>
      <div style="display:flex; align-items:center; gap:5px;">
        <button id="btnShowAllDefaults" class="ov-icon-btn" style="display:none;" title="Expand or collapse all unsupplied default parameters">+ Defaults</button>
        <div class="seg" id="paramScopeSeg">
          <button data-scope="step">This Step</button>
          <button data-scope="all" class="active">All Steps</button>
        </div>
      </div>
    </div>
    <div id="paramList" style="display:flex; flex-direction:column; gap:8px;"></div>
  </div>
</div>
<div id="toastMsg" class="toast-msg">Copied!</div>
<div id="fiaParamTip" class="fia-tip-pop"></div>

<script>
const DATA = ', data_json, ';
', .fia_display_window_js(), '
', .fia_window_lifecycle_js(), '
const OV_PALETTE = ["#38bdf8", "#facc15", "#22c55e", "#f472b6", "#fb923c", "#a78bfa", "#ef4444"];

const state = {
  filteredRows: DATA.records.map((_, i) => i),
  dimFilters: {},
  activeFilterCols: Array.isArray(DATA.init_filter_cols) ? [...DATA.init_filter_cols] : [],
  rowPos: 0,
  stepIdx: 0,
  tab: "images",
  imgIdx: 0,
  zoom: 1, panX: 0, panY: 0,
  needsFit: true,
  vmin: 0, vmax: 255, dataMin: 0, dataMax: 255, gamma: 1.0, cmap: "gray",
  overlayStack: [],
  overlayPaletteIdx: 0,
  overlaySeededRec: null,
  decodedCache: {},
  loadedRowOrder: [],
  loadingRowIdx: -1,
  loadReqId: 0,
  imgObj: null,
  offscreen: document.createElement("canvas")
};
const MAX_CACHED_LAZY_ROWS = 4;
const RUN_SHORTCUT = /Mac|iPhone|iPad/i.test(navigator.platform || "") ? "Cmd+Enter" : "Ctrl+Enter";

function hexToRgb(hex) {
  const m = /^#?([0-9a-f]{2})([0-9a-f]{2})([0-9a-f]{2})$/i.exec(hex || "#38bdf8");
  return m ? [parseInt(m[1], 16), parseInt(m[2], 16), parseInt(m[3], 16)] : [56, 189, 248];
}

function getActiveImages() {
  const rec = currentRecord();
  const st = currentStep();
  const pl = st.payload;
  if (pl.images && pl.images.length > 0) {
    return { images: pl.images, isBackdrop: false, backdropLabel: "" };
  }
  if (pl.overlays && pl.overlays.length > 0) {
    for (const s of rec.steps) {
      if (s.payload && s.payload.images && s.payload.images.length > 0) {
        return { images: s.payload.images, isBackdrop: true, backdropLabel: s.index + ": " + s.id };
      }
    }
  }
  return { images: [], isBackdrop: false, backdropLabel: "" };
}

function getWorkflowOverlayCatalog() {
  const rec = currentRecord();
  const multi = rec.steps.length > 1;
  const items = [];
  const byKey = new Map();
  for (const st of rec.steps) {
    const pl = st.payload || {};
    const pref = multi ? (st.index + ": ") : "";
    for (const ov of (pl.overlays || [])) {
      const key = "roi::" + st.index + ":" + ov.name;
      if (byKey.has(key)) continue;
      let defCol = null;
      if (ov.primitives && ov.primitives.length > 0 && ov.primitives[0].color) {
        defCol = ov.primitives[0].color;
      }
      const item = {
        key, ovType: "roi", stepIndex: st.index, stepId: st.id, name: ov.name,
        label: pref + ov.name + " (" + ov.primitives.length + ")",
        shortLabel: "ROI \\u00B7 " + pref + ov.name + " (" + ov.primitives.length + ")",
        primitives: ov.primitives, defaultColor: defCol
      };
      items.push(item);
      byKey.set(key, item);
    }
    for (const im of (pl.images || [])) {
      if (im.kind === "labels") {
        const key = "labels::" + st.index + ":" + im.name;
        if (byKey.has(key)) continue;
        const cntTxt = im.num_labels ? (" (" + im.num_labels + " objs)") : "";
        const item = {
          key, ovType: "labels", stepIndex: st.index, stepId: st.id, name: im.name,
          label: pref + im.name + cntTxt,
          shortLabel: "Label \\u00B7 " + pref + im.name + cntTxt,
          imageEntry: im
        };
        items.push(item);
        byKey.set(key, item);
      } else if (im.kind === "mask") {
        const key = "mask::" + st.index + ":" + im.name;
        if (byKey.has(key)) continue;
        const item = {
          key, ovType: "mask", stepIndex: st.index, stepId: st.id, name: im.name,
          label: pref + im.name,
          shortLabel: "Mask \\u00B7 " + pref + im.name,
          imageEntry: im
        };
        items.push(item);
        byKey.set(key, item);
      }
    }
  }
  return { items, byKey };
}

function makeOverlaySlot(catItem) {
  const palCol = OV_PALETTE[state.overlayPaletteIdx++ % OV_PALETTE.length];
  if (catItem.ovType === "labels") {
    return { key: catItem.key, color: "#38bdf8", colorCustomized: false, alpha: 0.45, showIds: false, expanded: false };
  }
  if (catItem.ovType === "mask") {
    return { key: catItem.key, color: palCol, colorCustomized: true, alpha: 0.45, showIds: false, expanded: false };
  }
  return {
    key: catItem.key,
    color: catItem.defaultColor || palCol,
    colorCustomized: false,
    alpha: 0.95,
    showIds: false,
    expanded: false
  };
}

function seedDefaultOverlaysIfNeeded() {
  const rec = currentRecord();
  if (!rec || rec.lazy || !rec.steps || rec.steps.length === 0) return;
  const recIdx = currentRowIndex();
  if (state.overlaySeededRec === recIdx) return;
  state.overlaySeededRec = recIdx;
  const cat = getWorkflowOverlayCatalog();
  if (rec.steps.length === 1) {
    state.overlayStack = cat.items.filter(it => it.ovType === "roi").map(it => makeOverlaySlot(it));
  } else {
    state.overlayStack = state.overlayStack.filter(s => cat.byKey.has(s.key));
  }
}

function getRasterOverlayCanvas(catItem, colorHex) {
  const im = catItem.imageEntry;
  const arr = getDecoded(im);
  const w = im.width, h = im.height;
  if (catItem.ovType === "mask") {
    if (im._ovCanvas && im._ovColor === colorHex) return im._ovCanvas;
    const cv = im._ovCanvas || document.createElement("canvas");
    cv.width = w; cv.height = h;
    const octx = cv.getContext("2d");
    const imgData = octx.createImageData(w, h);
    const d = imgData.data;
    const [r, g, b] = hexToRgb(colorHex);
    const n = w * h;
    for (let i = 0; i < n; i++) {
      if (arr[i] !== 0) {
        d[i*4] = r; d[i*4+1] = g; d[i*4+2] = b; d[i*4+3] = 255;
      }
    }
    octx.putImageData(imgData, 0, 0);
    im._ovCanvas = cv;
    im._ovColor = colorHex;
    return cv;
  }
  if (im._ovCanvas) return im._ovCanvas;
  const cv = document.createElement("canvas");
  cv.width = w; cv.height = h;
  const octx = cv.getContext("2d");
  const imgData = octx.createImageData(w, h);
  const d = imgData.data;
  const sums = new Map();
  for (let y = 0; y < h; y++) {
    const rowOff = y * w;
    for (let x = 0; x < w; x++) {
      const i = rowOff + x;
      const id = arr[i];
      if (id > 0) {
        const col = GLASBEY[(id - 1) % GLASBEY.length];
        d[i*4] = col[0]; d[i*4+1] = col[1]; d[i*4+2] = col[2]; d[i*4+3] = 255;
        let acc = sums.get(id);
        if (!acc) { acc = [0, 0, 0]; sums.set(id, acc); }
        acc[0] += x; acc[1] += y; acc[2] += 1;
      }
    }
  }
  octx.putImageData(imgData, 0, 0);
  const sx = im.orig_width / Math.max(1, w);
  const sy = im.orig_height / Math.max(1, h);
  const centroids = [];
  for (const [id, acc] of sums.entries()) {
    centroids.push({ id, cx: (acc[0] / acc[2] + 0.5) * sx, cy: (acc[1] / acc[2] + 0.5) * sy });
  }
  im._ovCanvas = cv;
  im._ovCentroids = centroids;
  return cv;
}

function buildOverlaySelect(catalog, selectedKey, usedKeys, isTrailing) {
  const sel = document.createElement("select");
  const optNone = document.createElement("option");
  optNone.value = "";
  optNone.textContent = isTrailing ? (state.overlayStack.length > 0 ? "+ Add overlay (None)" : "None") : "None";
  if (!selectedKey) optNone.selected = true;
  sel.appendChild(optNone);

  const groups = [
    ["roi", "ROIs & Vectors"],
    ["labels", "Labels"],
    ["mask", "Masks"]
  ];
  for (const [ovType, gLabel] of groups) {
    const gItems = catalog.items.filter(it => it.ovType === ovType);
    if (gItems.length === 0) continue;
    const og = document.createElement("optgroup");
    og.label = gLabel;
    for (const it of gItems) {
      const o = document.createElement("option");
      o.value = it.key;
      const inOther = usedKeys.has(it.key) && it.key !== selectedKey;
      o.textContent = it.shortLabel + (inOther ? " (active)" : "");
      if (it.key === selectedKey) o.selected = true;
      if (inOther) o.disabled = true;
      og.appendChild(o);
    }
    sel.appendChild(og);
  }
  return sel;
}

function renderOverlayStack() {
  seedDefaultOverlaysIfNeeded();
  const ovBox = document.getElementById("overlayList");
  const clearBtn = document.getElementById("btnClearOverlays");
  if (!ovBox) return;
  ovBox.innerHTML = "";

  const catalog = getWorkflowOverlayCatalog();
  state.overlayStack = state.overlayStack.filter(s => catalog.byKey.has(s.key));
  if (clearBtn) {
    clearBtn.style.display = state.overlayStack.length > 0 ? "inline-block" : "none";
  }

  if (catalog.items.length === 0) {
    const emptyMsg = document.createElement("span");
    emptyMsg.style.color = "#64748b";
    emptyMsg.textContent = "No overlays";
    ovBox.appendChild(emptyMsg);
    return;
  }

  const usedKeys = new Set(state.overlayStack.map(s => s.key));

  state.overlayStack.forEach((slot, idx) => {
    const catItem = catalog.byKey.get(slot.key);
    const wrapDiv = document.createElement("div");
    wrapDiv.className = "ov-slot";

    const row = document.createElement("div");
    row.className = "ov-row";

    const dot = document.createElement("span");
    dot.className = "ov-dot" + (catItem.ovType === "labels" ? " ov-dot-rainbow" : "");
    if (catItem.ovType !== "labels") dot.style.background = slot.color;
    row.appendChild(dot);

    const sel = buildOverlaySelect(catalog, slot.key, usedKeys, false);
    sel.onchange = () => {
      const nv = sel.value;
      if (!nv) {
        state.overlayStack.splice(idx, 1);
      } else {
        const nextCat = catalog.byKey.get(nv);
        if (nextCat) {
          const prevType = catItem.ovType;
          slot.key = nv;
          if (nextCat.ovType !== prevType) {
            const fresh = makeOverlaySlot(nextCat);
            slot.color = fresh.color;
            slot.colorCustomized = fresh.colorCustomized;
            slot.alpha = fresh.alpha;
            slot.showIds = false;
          } else if (nextCat.ovType === "roi" && !slot.colorCustomized && nextCat.defaultColor) {
            slot.color = nextCat.defaultColor;
          }
        }
      }
      renderOverlayStack();
      drawCanvas();
    };
    row.appendChild(sel);

    const optBtn = document.createElement("button");
    optBtn.className = "ov-icon-btn" + (slot.expanded ? " active" : "");
    optBtn.textContent = "...";
    optBtn.title = "Color & opacity settings";
    optBtn.onclick = () => {
      slot.expanded = !slot.expanded;
      renderOverlayStack();
    };
    row.appendChild(optBtn);

    const delBtn = document.createElement("button");
    delBtn.className = "ov-icon-btn del";
    delBtn.innerHTML = "&times;";
    delBtn.title = "Remove overlay";
    delBtn.onclick = () => {
      state.overlayStack.splice(idx, 1);
      renderOverlayStack();
      drawCanvas();
    };
    row.appendChild(delBtn);

    wrapDiv.appendChild(row);

    if (slot.expanded) {
      const tray = document.createElement("div");
      tray.className = "ov-tray";

      if (catItem.ovType === "labels") {
        const r1 = document.createElement("div");
        r1.className = "ov-tray-row";
        const badge = document.createElement("span");
        badge.className = "ov-badge";
        badge.textContent = "Auto Glasbey";
        r1.appendChild(badge);
        const idLbl = document.createElement("label");
        idLbl.style.display = "flex"; idLbl.style.alignItems = "center"; idLbl.style.gap = "4px"; idLbl.style.cursor = "pointer";
        const idCb = document.createElement("input");
        idCb.type = "checkbox";
        idCb.checked = !!slot.showIds;
        idCb.onchange = () => { slot.showIds = idCb.checked; drawCanvas(); };
        idLbl.appendChild(idCb);
        idLbl.appendChild(document.createTextNode("IDs"));
        r1.appendChild(idLbl);
        tray.appendChild(r1);
      } else {
        const r1 = document.createElement("div");
        r1.className = "ov-tray-row";
        const cLbl = document.createElement("span");
        cLbl.textContent = "Color";
        const cIn = document.createElement("input");
        cIn.type = "color";
        cIn.className = "ov-color-in";
        cIn.value = /^#[0-9a-f]{6}$/i.test(slot.color) ? slot.color : "#38bdf8";
        cIn.oninput = () => {
          slot.color = cIn.value;
          slot.colorCustomized = true;
          dot.style.background = slot.color;
          drawCanvas();
        };
        r1.appendChild(cLbl);
        r1.appendChild(cIn);
        tray.appendChild(r1);
      }

      const r2 = document.createElement("div");
      r2.className = "ov-tray-row";
      const opLbl = document.createElement("span");
      opLbl.textContent = "Opacity";
      const opSl = document.createElement("input");
      opSl.type = "range"; opSl.min = "0"; opSl.max = "100"; opSl.step = "1";
      opSl.value = String(Math.round(slot.alpha * 100));
      opSl.style.flex = "1";
      const opVal = document.createElement("span");
      opVal.style.minWidth = "30px"; opVal.style.textAlign = "right";
      opVal.textContent = Math.round(slot.alpha * 100) + "%";
      opSl.oninput = () => {
        slot.alpha = Number(opSl.value) / 100;
        opVal.textContent = opSl.value + "%";
        drawCanvas();
      };
      r2.appendChild(opLbl);
      r2.appendChild(opSl);
      r2.appendChild(opVal);
      tray.appendChild(r2);

      wrapDiv.appendChild(tray);
    }

    ovBox.appendChild(wrapDiv);
  });

  // Always show one trailing "None" dropdown (no ... and no X!)
  const addRow = document.createElement("div");
  addRow.className = "ov-row";
  const addSel = buildOverlaySelect(catalog, "", usedKeys, true);
  addSel.onchange = () => {
    const nv = addSel.value;
    if (!nv) return;
    const nextCat = catalog.byKey.get(nv);
    if (nextCat) {
      state.overlayStack.push(makeOverlaySlot(nextCat));
      renderOverlayStack();
      drawCanvas();
    }
  };
  addRow.appendChild(addSel);
  ovBox.appendChild(addRow);
}

const EMPTY_STEP = {
  index: 0, id: "loading", expr: "Loading row...", params: {}, elapsed_ms: 0,
  payload: { images: [], tables: [], jsons: [], overlays: [], vectors: [] }
};
function currentRowIndex() {
  return state.filteredRows[state.rowPos] ?? 0;
}
function currentRecord() {
  const idx = currentRowIndex();
  return DATA.records[idx] || { label: "", dims: {}, steps: [] };
}
function currentStep() {
  const rec = currentRecord();
  if (!rec.steps || rec.steps.length === 0) return EMPTY_STEP;
  if (state.stepIdx >= rec.steps.length) state.stepIdx = 0;
  return rec.steps[state.stepIdx];
}
function isRecordLoaded(rec) {
  return !!(rec && !rec.lazy && Array.isArray(rec.steps) && rec.steps.length > 0);
}
function recordLoadedLRU(recIdx) {
  state.loadedRowOrder = state.loadedRowOrder.filter(i => i !== recIdx);
  state.loadedRowOrder.push(recIdx);
  while (state.loadedRowOrder.length > MAX_CACHED_LAZY_ROWS) {
    const evict = state.loadedRowOrder.shift();
    if (evict !== recIdx && DATA.records[evict]) {
      DATA.records[evict].steps = [];
      DATA.records[evict].lazy = true;
    }
  }
}
function invalidateOtherRows(keepIdx) {
  if (!LIVE.lazy) return;
  for (let i = 0; i < DATA.records.length; i++) {
    if (i !== keepIdx && DATA.records[i]) {
      DATA.records[i].steps = [];
      DATA.records[i].lazy = true;
    }
  }
  state.loadedRowOrder = [keepIdx];
}
async function ensureRowLoaded(recIdx, preserveView = false) {
  const rec = DATA.records[recIdx];
  if (!rec || isRecordLoaded(rec) || !LIVE.lazy) return;
  const myReq = ++state.loadReqId;
  state.loadingRowIdx = recIdx;
  const info = document.getElementById("rowInfo");
  if (info) info.textContent = formatRowInfo(rec) + " (loading...)";
  if (LIVE.enabled) setLiveStatus("\\u27F3 Loading row " + (recIdx + 1) + "...", "busy");
  const hud = document.getElementById("hud");
  if (hud) hud.textContent = "Loading row " + (recIdx + 1) + " / " + DATA.records.length + "...";
  try {
    const resp = await fetch("/api/record?row=" + recIdx, {
      method: "GET",
      headers: { "X-FIA-Token": LIVE.token }
    });
    const res = await resp.json();
    if (myReq !== state.loadReqId) return;
    state.loadingRowIdx = -1;
    if (!res.ok || !res.record) {
      if (LIVE.enabled) setLiveStatus("\\u2716 " + (res.error || "Failed to load row"), "err");
      if (hud) hud.textContent = "Error loading row: " + (res.error || "unknown error");
      return;
    }
    DATA.records[recIdx] = Object.assign({}, rec, res.record, { lazy: false });
    state.decodedCache = {};
    recordLoadedLRU(recIdx);
    if (LIVE.enabled) setLiveStatus("\\u25CF Ready", "");
    renderAll(preserveView);
  } catch (err) {
    if (myReq !== state.loadReqId) return;
    state.loadingRowIdx = -1;
    if (LIVE.enabled) setLiveStatus("\\u2716 Server unreachable while loading row", "err");
    if (hud) hud.textContent = "Server unreachable while loading row";
  }
}

function formatRowInfo(rec) {
  const base = "Row " + (state.rowPos + 1) + " / " + state.filteredRows.length;
  const lbl = rec && rec.label ? String(rec.label) : "";
  if (!lbl || lbl === ("Row " + (currentRowIndex() + 1))) return base;
  return base + " \\u00B7 " + lbl;
}

function formatDimsTooltip(rec) {
  if (!rec || !rec.dims) return "";
  return Object.entries(rec.dims).map(([k, v]) => k + " = " + String(v ?? "")).join("\\n");
}

function sortDimValues(vals) {
  const allNum = vals.length > 0 && vals.every(v => v !== "" && Number.isFinite(Number(v)));
  if (allNum) return [...vals].sort((a, b) => Number(a) - Number(b));
  return [...vals].sort((a, b) => String(a).localeCompare(String(b), undefined, { numeric: true, sensitivity: "base" }));
}

function buildDimBar() {
  const bar = document.getElementById("dimBar");
  if (DATA.records.length <= 1) { bar.style.display = "none"; return; }
  bar.style.display = "flex";
  bar.innerHTML = "";

  // Compact row stepper first (always visible on the left!)
  const nav = document.createElement("div");
  nav.className = "row-nav";
  const prevBtn = document.createElement("button"); prevBtn.className = "btn"; prevBtn.textContent = "\\u25C0"; prevBtn.title = "Previous row";
  const info = document.createElement("span"); info.id = "rowInfo"; info.className = "row-info";
  const nextBtn = document.createElement("button"); nextBtn.className = "btn"; nextBtn.textContent = "\\u25B6"; nextBtn.title = "Next row";
  prevBtn.onclick = () => { state.rowPos = (state.rowPos - 1 + state.filteredRows.length) % state.filteredRows.length; renderAll(); };
  nextBtn.onclick = () => { state.rowPos = (state.rowPos + 1) % state.filteredRows.length; renderAll(); };
  nav.appendChild(prevBtn); nav.appendChild(info); nav.appendChild(nextBtn);
  bar.appendChild(nav);

  const dimCols = DATA.dim_cols || [];
  if (dimCols.length === 0) return;

  const sep = document.createElement("span"); sep.className = "dim-sep";
  bar.appendChild(sep);

  // Render only user-added active filters as compact removable chips
  const chips = document.createElement("div");
  chips.className = "flt-chips";
  state.activeFilterCols = state.activeFilterCols.filter(c => dimCols.includes(c));

  for (const col of state.activeFilterCols) {
    const vals = sortDimValues([...new Set(DATA.records.map(r => String((r.dims && r.dims[col]) ?? "")))]);
    const chip = document.createElement("span");
    chip.className = "flt-chip" + (state.dimFilters[col] !== undefined ? " active" : "");

    const lbl = document.createElement("span"); lbl.className = "flt-lbl"; lbl.textContent = col + ":";
    const sel = document.createElement("select");
    const optAll = document.createElement("option"); optAll.value = "__ALL__"; optAll.textContent = "All (" + vals.length + ")";
    sel.appendChild(optAll);
    for (const v of vals) {
      const o = document.createElement("option"); o.value = v; o.textContent = v;
      if (state.dimFilters[col] === v) o.selected = true;
      sel.appendChild(o);
    }
    sel.onchange = () => {
      if (sel.value === "__ALL__") delete state.dimFilters[col];
      else state.dimFilters[col] = sel.value;
      chip.classList.toggle("active", state.dimFilters[col] !== undefined);
      applyDimFilter();
    };

    const rmBtn = document.createElement("button");
    rmBtn.className = "ov-icon-btn del";
    rmBtn.innerHTML = "&times;";
    rmBtn.title = "Remove " + col + " filter";
    rmBtn.onclick = () => {
      state.activeFilterCols = state.activeFilterCols.filter(c => c !== col);
      delete state.dimFilters[col];
      buildDimBar();
      applyDimFilter();
    };

    chip.appendChild(lbl); chip.appendChild(sel); chip.appendChild(rmBtn);
    chips.appendChild(chip);
  }
  bar.appendChild(chips);

  // "+ Add filter" picker for remaining columns (primary columns first, step.field outputs grouped below)
  const availCols = dimCols.filter(c => !state.activeFilterCols.includes(c));
  if (availCols.length > 0) {
    const addSel = document.createElement("select");
    addSel.className = "flt-add";
    addSel.title = "Add a column filter";
    const ph = document.createElement("option");
    ph.value = "";
    ph.textContent = "+ Add filter (" + availCols.length + ")";
    ph.selected = true;
    addSel.appendChild(ph);

    const primaryCols = availCols.filter(c => !c.includes("."));
    const stepCols = availCols.filter(c => c.includes("."));
    if (primaryCols.length > 0 && stepCols.length > 0) {
      const og1 = document.createElement("optgroup"); og1.label = "Columns";
      for (const c of primaryCols) {
        const o = document.createElement("option"); o.value = c; o.textContent = c; og1.appendChild(o);
      }
      const og2 = document.createElement("optgroup"); og2.label = "Step Outputs";
      for (const c of stepCols) {
        const o = document.createElement("option"); o.value = c; o.textContent = c; og2.appendChild(o);
      }
      addSel.appendChild(og1); addSel.appendChild(og2);
    } else {
      for (const c of availCols) {
        const o = document.createElement("option"); o.value = c; o.textContent = c; addSel.appendChild(o);
      }
    }

    addSel.onchange = () => {
      const col = addSel.value;
      if (!col) return;
      state.activeFilterCols.push(col);
      buildDimBar();
      // Keep rowInfo text synced immediately
      const infoEl = document.getElementById("rowInfo");
      if (infoEl) {
        const rec = currentRecord();
        infoEl.textContent = formatRowInfo(rec);
        infoEl.title = formatDimsTooltip(rec);
      }
    };
    bar.appendChild(addSel);
  }

  if (state.activeFilterCols.length > 0) {
    const clrBtn = document.createElement("button");
    clrBtn.className = "ov-icon-btn";
    clrBtn.textContent = "Clear filters";
    clrBtn.title = "Remove all column filters";
    clrBtn.onclick = () => {
      state.activeFilterCols = [];
      state.dimFilters = {};
      buildDimBar();
      applyDimFilter();
    };
    bar.appendChild(clrBtn);
  }
}

function applyDimFilter() {
  state.filteredRows = [];
  for (let i = 0; i < DATA.records.length; i++) {
    const d = DATA.records[i].dims || {};
    let ok = true;
    for (const [k, v] of Object.entries(state.dimFilters)) {
      if (String(d[k] ?? "") !== v) { ok = false; break; }
    }
    if (ok) state.filteredRows.push(i);
  }
  if (state.filteredRows.length === 0) state.filteredRows = [0];
  state.rowPos = 0;
  renderAll();
}

function renderStepBar() {
  const bar = document.getElementById("stepBar");
  const rec = currentRecord();
  if (rec.steps.length <= 1 && rec.steps[0].id === "view") { bar.style.display = "none"; return; }
  bar.style.display = "flex";
  bar.innerHTML = "";
  const navRow = document.createElement("div"); navRow.className = "step-row";
  const prev = document.createElement("button"); prev.className = "btn"; prev.textContent = "◀";
  const next = document.createElement("button"); next.className = "btn"; next.textContent = "▶";
  prev.onclick = () => { state.stepIdx = (state.stepIdx - 1 + rec.steps.length) % rec.steps.length; state.imgIdx = 0; renderAll(); };
  next.onclick = () => { state.stepIdx = (state.stepIdx + 1) % rec.steps.length; state.imgIdx = 0; renderAll(); };
  navRow.appendChild(prev);
  rec.steps.forEach((st, idx) => {
    const p = document.createElement("button");
    const dirty = isStepPending(st.id);
    p.className = "pill" + (idx === state.stepIdx ? " active" : "") + (dirty ? " step-dirty" : "");
    p.textContent = st.index + ": " + st.id;
    p.onclick = () => { state.stepIdx = idx; state.imgIdx = 0; renderAll(); };
    navRow.appendChild(p);
  });
  navRow.appendChild(next);
  bar.appendChild(navRow);

  const st = currentStep();
  const callRow = document.createElement("div"); callRow.className = "step-call";
  const expr = document.createElement("span"); expr.className = "expr";
  expr.textContent = st.expr + (st.elapsed_ms ? ("  (" + st.elapsed_ms + " ms)") : "");
  callRow.appendChild(expr);
  if (st.params) {
    for (const [k, v] of Object.entries(st.params)) {
      const ch = document.createElement("span"); ch.className = "chip";
      ch.textContent = k + "=" + JSON.stringify(v);
      callRow.appendChild(ch);
    }
  }
  bar.appendChild(callRow);
}

function renderTabs() {
  const pl = currentStep().payload;
  const actImgs = getActiveImages();
  const bar = document.getElementById("tabBar");
  bar.innerHTML = "";
  const tabs = [
    ["images", "Images", actImgs.images.length],
    ["tables", "Tables", pl.tables.length],
    ["jsons", "JSON / Lists", pl.jsons.length],
    ["overlays", "ROIs / Overlays", pl.overlays.length],
    ["vectors", "Vectors", pl.vectors.length]
  ].filter(t => t[2] > 0);
  if (tabs.length === 0) return;
  if (!tabs.some(t => t[0] === state.tab)) state.tab = tabs[0][0];
  for (const [id, lbl, cnt] of tabs) {
    const b = document.createElement("button");
    b.className = "btn" + (state.tab === id ? " active" : "");
    b.textContent = lbl + " (" + cnt + ")";
    b.onclick = () => { state.tab = id; renderTabs(); renderActivePane(); };
    bar.appendChild(b);
  }
  document.querySelectorAll(".pane").forEach(el => el.classList.remove("active"));
  document.getElementById("pane-" + state.tab).classList.add("active");
}

function updateImageOffscreen() {
  const imgs = getActiveImages().images;
  if (imgs.length === 0) return;
  if (state.imgIdx >= imgs.length) state.imgIdx = 0;
  fiaRenderEntryToOffscreen(imgs[state.imgIdx], state);
  drawCanvas();
}

function drawVectorPrimitives(ctx, primitives, colorOverride, alpha) {
  ctx.save();
  ctx.translate(0.5, 0.5);
  ctx.globalAlpha = alpha;
  for (const p of primitives) {
    ctx.save();
    const col = colorOverride || p.color || "#22c55e";
    ctx.strokeStyle = col;
    ctx.fillStyle = col;
    ctx.lineWidth = Math.max(1 / state.zoom, 1.5 / state.zoom);
    if (p.dashed) ctx.setLineDash([6 / state.zoom, 4 / state.zoom]);
    if (p.kind === "rect") {
      const rw = p.width > 1 ? p.width - 1 : p.width;
      const rh = p.height > 1 ? p.height - 1 : p.height;
      ctx.strokeRect(p.x, p.y, rw, rh);
    } else if (p.kind === "circle") {
      ctx.beginPath(); ctx.arc(p.x, p.y, p.rx, 0, Math.PI * 2); ctx.stroke();
    } else if (p.kind === "ellipse") {
      ctx.beginPath(); ctx.ellipse(p.x, p.y, p.rx, p.ry || p.rx, (p.angle_deg || 0) * Math.PI / 180, 0, Math.PI * 2); ctx.stroke();
    } else if (p.kind === "point") {
      ctx.beginPath(); ctx.arc(p.x, p.y, 3.5 / state.zoom, 0, Math.PI * 2); ctx.fill();
    } else if ((p.kind === "line" || p.kind === "polyline" || p.kind === "polygon") && p.coords && p.coords.length >= 2) {
      ctx.beginPath();
      ctx.moveTo(p.coords[0][0], p.coords[0][1]);
      for (let i = 1; i < p.coords.length; i++) ctx.lineTo(p.coords[i][0], p.coords[i][1]);
      if (p.kind === "polygon") ctx.closePath();
      ctx.stroke();
    }
    ctx.restore();
  }
  ctx.restore();
}

function drawCanvas() {
  const wrap = document.getElementById("canvasWrap");
  const canvas = document.getElementById("viewCanvas");
  const actImgs = getActiveImages();
  const imgs = actImgs.images;
  if (imgs.length === 0) return;
  const cw = wrap.clientWidth, ch = wrap.clientHeight;
  if (cw < 32 || ch < 32) {
    state.needsFit = true;
    return;
  }
  if (state.needsFit) {
    fitView();
    return;
  }
  if (state.imgIdx >= imgs.length) state.imgIdx = 0;
  const entry = imgs[state.imgIdx];
  canvas.width = cw; canvas.height = ch;
  const ctx = canvas.getContext("2d");
  ctx.imageSmoothingEnabled = false;
  ctx.clearRect(0, 0, canvas.width, canvas.height);

  ctx.save();
  ctx.translate(state.panX, state.panY);
  ctx.scale(state.zoom, state.zoom);
  ctx.drawImage(state.offscreen, 0, 0, entry.orig_width, entry.orig_height);

  // Draw stacked workflow overlays (Masks, Auto-Colored Labels, and ROIs) in order!
  const catalog = getWorkflowOverlayCatalog();
  const drawnKeys = new Set();
  for (const slot of state.overlayStack) {
    const catItem = catalog.byKey.get(slot.key);
    if (!catItem) continue;
    drawnKeys.add(slot.key);
    if (catItem.ovType === "mask" || catItem.ovType === "labels") {
      const ovCv = getRasterOverlayCanvas(catItem, slot.color);
      ctx.save();
      ctx.globalAlpha = slot.alpha;
      ctx.imageSmoothingEnabled = false;
      ctx.drawImage(ovCv, 0, 0, entry.orig_width, entry.orig_height);
      ctx.restore();
      if (catItem.ovType === "labels" && slot.showIds && catItem.imageEntry._ovCentroids) {
        ctx.save();
        const fontPx = Math.max(8, 12 / state.zoom);
        ctx.font = "700 " + fontPx + "px ui-monospace, SFMono-Regular, Menlo, monospace";
        ctx.textAlign = "center";
        ctx.textBaseline = "middle";
        ctx.lineWidth = Math.max(1.5 / state.zoom, 2.5 / state.zoom);
        ctx.strokeStyle = "rgba(2,6,23,0.9)";
        ctx.fillStyle = "#ffffff";
        for (const c of catItem.imageEntry._ovCentroids) {
          ctx.strokeText(String(c.id), c.cx, c.cy);
          ctx.fillText(String(c.id), c.cx, c.cy);
        }
        ctx.restore();
      }
    } else if (catItem.ovType === "roi") {
      drawVectorPrimitives(ctx, catItem.primitives, slot.colorCustomized ? slot.color : null, slot.alpha);
    }
  }

  // If viewing an overlay-only step (e.g. 13: rois) on backdrop 0: input, auto-draw its own ROIs too!
  if (actImgs.isBackdrop) {
    const st = currentStep();
    for (const ov of (st.payload.overlays || [])) {
      const k = "roi::" + st.index + ":" + ov.name;
      if (!drawnKeys.has(k)) {
        drawVectorPrimitives(ctx, ov.primitives, null, 0.95);
      }
    }
  }

  ctx.restore();
}

function fitView() {
  const wrap = document.getElementById("canvasWrap");
  const imgs = getActiveImages().images;
  if (imgs.length === 0) return;
  const cw = wrap.clientWidth, ch = wrap.clientHeight;
  if (cw < 32 || ch < 32) {
    state.needsFit = true;
    return;
  }
  if (state.imgIdx >= imgs.length) state.imgIdx = 0;
  const entry = imgs[state.imgIdx];
  const pad = 20;
  const zw = Math.max(10, cw - pad) / Math.max(1, entry.orig_width);
  const zh = Math.max(10, ch - pad) / Math.max(1, entry.orig_height);
  state.zoom = Math.max(0.05, Math.min(zw, zh));
  state.panX = (cw - entry.orig_width * state.zoom) / 2;
  state.panY = (ch - entry.orig_height * state.zoom) / 2;
  state.needsFit = false;
  const hud = document.getElementById("hud");
  if (hud) hud.textContent = `zoom=${(state.zoom*100).toFixed(0)}%  (${entry.orig_width}x${entry.orig_height})`;
  drawCanvas();
}

function syncSliders() { fiaSyncDisplaySliders(state); }

function loadActiveImage(resetWindow = true, preserveView = false) {
  const actImgs = getActiveImages();
  const imgs = actImgs.images;
  const subBar = document.getElementById("imgSubBar");
  subBar.innerHTML = "";
  if (state.imgIdx >= imgs.length) state.imgIdx = 0;
  imgs.forEach((im, idx) => {
    const p = document.createElement("button");
    p.className = "pill" + (idx === state.imgIdx ? " active" : "");
    p.textContent = im.name + " (" + im.orig_width + "x" + im.orig_height + ")";
    p.onclick = () => { state.imgIdx = idx; loadActiveImage(true, false); };
    subBar.appendChild(p);
  });
  if (actImgs.isBackdrop) {
    const tag = document.createElement("span");
    tag.className = "backdrop-tag";
    tag.textContent = "(backdrop: " + actImgs.backdropLabel + ")";
    subBar.appendChild(tag);
  }
  renderOverlayStack();
  if (imgs.length === 0) return;
  const entry = imgs[state.imgIdx];
  const arr = getDecoded(entry);
  if (resetWindow) {
    state.dataMin = entry.kind === "f32" ? entry.min : 0;
    state.dataMax = entry.kind === "f32" ? (entry.max > entry.min ? entry.max : entry.min + 1) : 255;
    const [lo, hi] = computeAutoWindow(arr, entry.kind);
    state.vmin = lo; state.vmax = hi;
    syncSliders();
  } else if (entry.kind === "f32") {
    state.dataMin = entry.min;
    state.dataMax = entry.max > entry.min ? entry.max : entry.min + 1;
    syncSliders();
  }
  if (preserveView) {
    updateImageOffscreen();
  } else {
    state.needsFit = true;
    updateImageOffscreen();
    fitView();
    requestAnimationFrame(() => { if (state.needsFit) fitView(); });
  }
}

function renderActivePane(preserveView = false) {
  const pl = currentStep().payload;
  if (state.tab === "images") {
    loadActiveImage(!preserveView, preserveView);
  } else if (state.tab === "tables") {
    const el = document.getElementById("pane-tables"); el.innerHTML = "";
    for (const tb of pl.tables) {
      const h = document.createElement("div"); h.className = "sec-title";
      h.textContent = tb.name + " (" + tb.nrow + " rows x " + tb.ncol + " cols)";
      el.appendChild(h);
      const t = document.createElement("table"); t.className = "dt";
      const thead = document.createElement("thead"); const tr = document.createElement("tr");
      for (const c of tb.cols) { const th = document.createElement("th"); th.textContent = c; tr.appendChild(th); }
      thead.appendChild(tr); t.appendChild(thead);
      const tbody = document.createElement("tbody");
      for (const r of tb.rows) {
        const rtr = document.createElement("tr");
        for (const v of r) {
          const td = document.createElement("td");
          td.textContent = typeof v === "number" ? Number(v.toPrecision(5)) : String(v ?? "");
          rtr.appendChild(td);
        }
        tbody.appendChild(rtr);
      }
      t.appendChild(tbody); el.appendChild(t);
    }
  } else if (state.tab === "jsons") {
    const el = document.getElementById("pane-jsons"); el.innerHTML = "";
    for (const j of pl.jsons) {
      const h = document.createElement("div"); h.className = "sec-title"; h.textContent = j.name;
      const pre = document.createElement("pre"); pre.className = "json";
      pre.textContent = JSON.stringify(j.value, null, 2);
      el.appendChild(h); el.appendChild(pre);
    }
  } else if (state.tab === "overlays") {
    const el = document.getElementById("pane-overlays"); el.innerHTML = "";
    for (const ov of pl.overlays) {
      const h = document.createElement("div"); h.className = "sec-title";
      h.textContent = ov.name + " (" + ov.primitives.length + " primitives)";
      const pre = document.createElement("pre"); pre.className = "json";
      pre.textContent = JSON.stringify(ov.primitives.slice(0, 50), null, 2);
      el.appendChild(h); el.appendChild(pre);
    }
  } else if (state.tab === "vectors") {
    const el = document.getElementById("pane-vectors"); el.innerHTML = "";
    for (const v of pl.vectors) {
      const h = document.createElement("div"); h.className = "sec-title";
      h.textContent = v.name + " (len=" + v.orig_len + ")";
      el.appendChild(h);
      const vals = v.values;
      const vmin = Math.min(...vals), vmax = Math.max(...vals), span = Math.max(vmax - vmin, 1e-9);
      const W = 720, H = 180;
      const pts = vals.map((y, i) => ((i / Math.max(1, vals.length - 1)) * (W - 20) + 10).toFixed(1) + "," +
                                     (H - 15 - ((y - vmin) / span) * (H - 30)).toFixed(1)).join(" ");
      const svg = document.createElement("div");
      svg.innerHTML = `<svg width="${W}" height="${H}" style="background:#020617;border:1px solid #334155;border-radius:6px;">
        <polyline fill="none" stroke="#38bdf8" stroke-width="1.8" points="${pts}" />
        <text x="10" y="14" fill="#94a3b8" font-size="11">max=${vmax.toPrecision(4)}</text>
        <text x="10" y="${H-4}" fill="#94a3b8" font-size="11">min=${vmin.toPrecision(4)}</text>
      </svg>`;
      el.appendChild(svg);
    }
  }
}

function renderAll(preserveView = false) {
  const rec = currentRecord();
  const info = document.getElementById("rowInfo");
  if (info) {
    info.textContent = formatRowInfo(rec);
    info.title = formatDimsTooltip(rec);
  }
  if (!isRecordLoaded(rec)) {
    renderParamPanel();
    ensureRowLoaded(currentRowIndex(), preserveView);
    return;
  }
  renderStepBar();
  renderTabs();
  renderActivePane(preserveView);
  renderParamPanel();
}

// ============================================================================
// Live Workflow Parameter Tuning (`Run (Shift+Enter)` + `This Step | All Steps`)
// ============================================================================
const LIVE = DATA.live || { enabled: false, tunables: [] };
const liveState = {
  scope: "all",
  showPanel: !!(LIVE.enabled && LIVE.tunables && LIVE.tunables.length > 0),
  showAllDefaults: false,
  expandedDefSteps: {},
  running: false,
  workflowCode: LIVE.workflow_code || "",
  committed: {},
  draft: {},
  orig: {}
};

function paramKey(tp) { return tp.step_id + "::" + tp.id; }
function valuesEqual(a, b, kind) {
  if (kind === "lgl") return Boolean(a) === Boolean(b);
  if (kind === "int" || kind === "num") {
    const na = Number(a), nb = Number(b);
    if (!Number.isFinite(na) || !Number.isFinite(nb)) return String(a) === String(b);
    return Math.abs(na - nb) <= 1e-12 * Math.max(1, Math.abs(na), Math.abs(nb));
  }
  return String(a) === String(b);
}
function isParamPending(tp) {
  const k = paramKey(tp);
  return !valuesEqual(liveState.draft[k], liveState.committed[k], tp.kind);
}
function isParamTuned(tp) {
  const k = paramKey(tp);
  return !valuesEqual(liveState.committed[k], liveState.orig[k], tp.kind);
}
function isStepPending(stepId) {
  if (!LIVE.enabled || !LIVE.tunables) return false;
  return LIVE.tunables.some(tp => tp.step_id === stepId && isParamPending(tp));
}
function getPendingUpdates() {
  if (!LIVE.enabled || !LIVE.tunables) return [];
  const out = [];
  for (const tp of LIVE.tunables) {
    if (isParamPending(tp)) {
      out.push({
        step_id: tp.step_id,
        param_id: tp.id,
        path: tp.path || [],
        is_default: !!tp.is_default,
        call_path: tp.call_path || [],
        arg_name: tp.arg_name || "",
        kind: tp.kind,
        value: liveState.draft[paramKey(tp)]
      });
    }
  }
  return out;
}
function hasAnyTunedOrPending() {
  if (!LIVE.enabled || !LIVE.tunables) return false;
  return LIVE.tunables.some(tp => isParamPending(tp) || isParamTuned(tp));
}

function showToast(msg) {
  const t = document.getElementById("toastMsg");
  if (!t) return;
  t.textContent = msg || "Copied!";
  t.classList.add("show");
  setTimeout(() => t.classList.remove("show"), 1400);
}

function showParamTip(anchorEl, tp) {
  const pop = document.getElementById("fiaParamTip");
  if (!pop || !tp || !tp.doc) return;
  pop.innerHTML = "";
  const hdr = document.createElement("div");
  hdr.className = "tip-hdr";
  hdr.textContent = (tp.fn_name ? (tp.fn_name + " :: ") : "") + tp.name;
  const body = document.createElement("div");
  body.textContent = tp.doc;
  pop.appendChild(hdr);
  pop.appendChild(body);
  if (tp.range_hint) {
    const rng = document.createElement("div");
    rng.className = "tip-rng";
    rng.textContent = "Constraint: " + tp.range_hint;
    pop.appendChild(rng);
  }
  pop.classList.add("show");
  const r = anchorEl.getBoundingClientRect();
  const pw = pop.offsetWidth || 260;
  const ph = pop.offsetHeight || 60;
  let left = r.left - pw - 10;
  if (left < 8) left = Math.min(window.innerWidth - pw - 8, Math.max(8, r.left));
  let top = r.top - 4;
  if (top + ph > window.innerHeight - 8) top = Math.max(8, window.innerHeight - ph - 8);
  pop.style.left = Math.round(left) + "px";
  pop.style.top = Math.round(top) + "px";
}
function hideParamTip() {
  const pop = document.getElementById("fiaParamTip");
  if (pop) pop.classList.remove("show");
}

function copyTextClip(txt, msg) {
  if (navigator.clipboard && navigator.clipboard.writeText) {
    navigator.clipboard.writeText(txt).then(() => showToast(msg)).catch(() => { fallbackCopyClip(txt); showToast(msg); });
  } else {
    fallbackCopyClip(txt); showToast(msg);
  }
}
function fallbackCopyClip(txt) {
  const ta = document.createElement("textarea");
  ta.value = txt; ta.style.position = "fixed"; ta.style.opacity = "0";
  document.body.appendChild(ta); ta.select();
  try { document.execCommand("copy"); } catch(e) {}
  document.body.removeChild(ta);
}

function setLiveStatus(txt, cls) {
  const el = document.getElementById("liveStatus");
  if (!el) return;
  el.textContent = txt;
  el.className = "live-status" + (cls ? (" " + cls) : "");
}

function validateParamValue(tp, val) {
  if (!tp) return { valid: true, msg: "" };
  if (tp.kind === "num" || tp.kind === "int") {
    const v = Number(val);
    if (!Number.isFinite(v)) return { valid: false, msg: "Must be a finite number" };
    if (tp.strict_min && tp.bound_min !== null && tp.bound_min !== undefined) {
      const lo = Number(tp.bound_min);
      if (tp.excl_min ? !(v > lo) : !(v >= lo)) {
        return { valid: false, msg: "Must be " + (tp.excl_min ? "> " : ">= ") + lo };
      }
    }
    if (tp.strict_max && tp.bound_max !== null && tp.bound_max !== undefined) {
      const hi = Number(tp.bound_max);
      if (tp.excl_max ? !(v < hi) : !(v <= hi)) {
        return { valid: false, msg: "Must be " + (tp.excl_max ? "< " : "<= ") + hi };
      }
    }
  } else if (tp.kind === "enum" && tp.valid === false && String(val) === String(tp.orig_value)) {
    return { valid: false, msg: tp.validation_msg || "Invalid choice" };
  }
  return { valid: true, msg: "" };
}
function getInvalidParams() {
  if (!LIVE.enabled || !LIVE.tunables) return [];
  const bad = [];
  for (const tp of LIVE.tunables) {
    const chk = validateParamValue(tp, liveState.draft[paramKey(tp)]);
    if (!chk.valid) bad.push({ tp, msg: chk.msg });
  }
  return bad;
}
function updateLiveButtons() {
  if (!LIVE.enabled) return;
  const pending = getPendingUpdates();
  const invalid = getInvalidParams();
  const btnRun = document.getElementById("btnRunUpdates");
  const btnReset = document.getElementById("btnResetParams");
  if (liveState.running) {
    btnRun.disabled = true;
    btnRun.classList.remove("dirty");
    btnRun.textContent = "\\u27F3 Running...";
  } else if (invalid.length > 0) {
    btnRun.disabled = true;
    btnRun.classList.remove("dirty");
    btnRun.textContent = "\\u26A0 Fix " + invalid.length + " Invalid Param" + (invalid.length === 1 ? "" : "s");
    btnRun.title = invalid.map(x => x.tp.step_id + "." + x.tp.name + ": " + x.msg).join("\\n");
  } else if (pending.length > 0) {
    btnRun.disabled = false;
    btnRun.classList.add("dirty");
    btnRun.title = "Click or press " + RUN_SHORTCUT + " to apply changes";
    btnRun.textContent = pending.length === 1
      ? ("\\u25B6 Run Update (" + RUN_SHORTCUT + ")")
      : ("\\u25B6 Run " + pending.length + " Updates (" + RUN_SHORTCUT + ")");
  } else {
    btnRun.disabled = true;
    btnRun.classList.remove("dirty");
    btnRun.title = "";
    btnRun.textContent = "\\u25B6 Run (" + RUN_SHORTCUT + ")";
  }
  btnReset.disabled = liveState.running || !hasAnyTunedOrPending();
}

function renderParamPanel() {
  const side = document.getElementById("paramSide");
  if (!side) return;
  if (!LIVE.enabled || !LIVE.tunables || LIVE.tunables.length === 0 || !liveState.showPanel) {
    side.classList.remove("vis");
    return;
  }
  side.classList.add("vis");
  const listEl = document.getElementById("paramList");
  listEl.innerHTML = "";

  const curSid = currentStep().id;
  const items = liveState.scope === "all"
    ? LIVE.tunables
    : LIVE.tunables.filter(tp => tp.step_id === curSid);

  if (items.length === 0) {
    const empty = document.createElement("div");
    empty.style.color = "#94a3b8";
    empty.style.fontSize = "11.5px";
    empty.innerHTML = "No user-supplied atomic parameters on step <code>" + curSid + "</code>.<br/><br/>Switch to <b>All Steps</b> above to tune upstream steps while watching this step update!";
    listEl.appendChild(empty);
    updateLiveButtons();
    return;
  }

  // Group by step_id
  const groups = new Map();
  for (const tp of items) {
    if (!groups.has(tp.step_id)) groups.set(tp.step_id, []);
    groups.get(tp.step_id).push(tp);
  }

  const hasAnyDefaults = LIVE.tunables.some(tp => !!tp.is_default);
  const btnDef = document.getElementById("btnShowAllDefaults");
  if (btnDef) {
    btnDef.style.display = hasAnyDefaults ? "inline-block" : "none";
    btnDef.classList.toggle("active", liveState.showAllDefaults);
    btnDef.textContent = liveState.showAllDefaults ? "- Defaults" : "+ Defaults";
  }

  const buildParamCard = (tp) => {
    const k = paramKey(tp);
    const val = liveState.draft[k];
    const pend = isParamPending(tp);
    const tuned = isParamTuned(tp);
    const initChk = validateParamValue(tp, val);
    const defCls = (tp.is_default && !pend && !tuned) ? " is-default" : "";

    const card = document.createElement("div");
    card.className = "param-item" + defCls + (!initChk.valid ? " invalid" : (pend ? " pending" : (tuned ? " tuned" : "")));

    const head = document.createElement("div");
    head.className = "param-head";
    const lbl = document.createElement("span");
    lbl.className = "param-lbl" + (tp.doc ? " has-tip" : "");
    if (pend) { const d = document.createElement("span"); d.className = "pdot"; lbl.appendChild(d); }
    else if (tuned) { const d = document.createElement("span"); d.className = "pdot tuned"; lbl.appendChild(d); }
    lbl.appendChild(document.createTextNode(tp.name));
    if (tp.doc) {
      lbl.title = tp.doc;
      const q = document.createElement("span");
      q.className = "param-tip-q";
      q.textContent = "?";
      lbl.appendChild(q);
      lbl.onmouseenter = () => showParamTip(lbl, tp);
      lbl.onmouseleave = hideParamTip;
    }
    head.appendChild(lbl);
    if (tp.range_hint) {
      const hEl = document.createElement("span");
      hEl.className = "param-hint";
      hEl.textContent = tp.range_hint;
      head.appendChild(hEl);
    }

    if (pend || tuned) {
      const rev = document.createElement("button");
      rev.className = "param-rev";
      rev.title = "Revert to original (" + String(liveState.orig[k]) + ")";
      rev.textContent = "\\u21BA";
      rev.onclick = () => {
        liveState.draft[k] = liveState.orig[k];
        updateLiveButtons();
        renderStepBar();
        renderParamPanel();
      };
      head.appendChild(rev);
    }
    card.appendChild(head);

    const errEl = document.createElement("div");
    errEl.className = "param-err";
    errEl.style.display = initChk.valid ? "none" : "block";
    errEl.textContent = initChk.valid ? "" : initChk.msg;

    const onDraftChange = (newVal, rerenderCard = false) => {
      liveState.draft[k] = newVal;
      const chk = validateParamValue(tp, newVal);
      const isP = isParamPending(tp);
      const isT = isParamTuned(tp);
      errEl.style.display = chk.valid ? "none" : "block";
      errEl.textContent = chk.valid ? "" : chk.msg;
      const dCls = (tp.is_default && !isP && !isT) ? " is-default" : "";
      card.className = "param-item" + dCls + (!chk.valid ? " invalid" : (isP ? " pending" : (isT ? " tuned" : "")));
      updateLiveButtons();
      renderStepBar();
      if (rerenderCard) renderParamPanel();
    };

    if (tp.kind === "lgl") {
      const row = document.createElement("label");
      row.style.display = "flex"; row.style.alignItems = "center"; row.style.gap = "7px"; row.style.cursor = "pointer";
      const cb = document.createElement("input"); cb.type = "checkbox"; cb.checked = Boolean(val);
      const txt = document.createElement("span"); txt.textContent = cb.checked ? "TRUE" : "FALSE";
      cb.onchange = () => { txt.textContent = cb.checked ? "TRUE" : "FALSE"; onDraftChange(cb.checked, true); };
      row.appendChild(cb); row.appendChild(txt);
      card.appendChild(row);
    } else if (tp.kind === "enum" && tp.choices && tp.choices.length > 0) {
      const sel = document.createElement("select");
      sel.style.width = "100%";
      for (const ch of tp.choices) {
        const opt = document.createElement("option");
        opt.value = ch; opt.textContent = ch;
        if (String(ch) === String(val)) opt.selected = true;
        sel.appendChild(opt);
      }
      sel.onchange = () => onDraftChange(sel.value, true);
      card.appendChild(sel);
    } else if (tp.kind === "num" || tp.kind === "int") {
      const numIn = document.createElement("input");
      numIn.type = "number";
      numIn.step = tp.kind === "int" ? "1" : "any";
      if (tp.strict_min && tp.bound_min !== null && tp.bound_min !== undefined) numIn.min = Number(tp.bound_min);
      if (tp.strict_max && tp.bound_max !== null && tp.bound_max !== undefined) numIn.max = Number(tp.bound_max);
      numIn.value = Number(val);
      numIn.style.width = "100%";

      let sMin = Number(tp.min), sMax = Number(tp.max), sStep = Number(tp.step || (tp.kind === "int" ? 1 : 0.1));
      if (!tp.strict_min && Number(val) < sMin) sMin = Number(val);
      if (!tp.strict_max && Number(val) > sMax) sMax = Number(val);

      const rng = document.createElement("input");
      rng.type = "range";
      rng.min = sMin; rng.max = sMax; rng.step = sStep;
      rng.value = Math.min(Math.max(Number(val), sMin), sMax);
      rng.style.width = "100%";

      rng.oninput = () => {
        const v = tp.kind === "int" ? Math.round(parseFloat(rng.value)) : parseFloat(rng.value);
        numIn.value = v;
        onDraftChange(v, false);
      };
      numIn.oninput = () => {
        const raw = numIn.value.trim();
        const v = tp.kind === "int" ? parseInt(raw, 10) : parseFloat(raw);
        if (!raw.length || !Number.isFinite(v)) {
          onDraftChange(NaN, false);
          return;
        }
        const chk = validateParamValue(tp, v);
        if (chk.valid) {
          if (!tp.strict_min && v < parseFloat(rng.min)) rng.min = v;
          if (!tp.strict_max && v > parseFloat(rng.max)) rng.max = v;
          rng.value = Math.min(Math.max(v, parseFloat(rng.min)), parseFloat(rng.max));
        }
        onDraftChange(v, false);
      };
      numIn.onkeydown = (e) => {
        if (e.key === "Enter") {
          e.preventDefault();
          e.stopPropagation();
          if (getInvalidParams().length === 0 && getPendingUpdates().length > 0) runPendingUpdates();
        }
      };
      card.appendChild(numIn);
      card.appendChild(rng);
      card.appendChild(errEl);
    } else {
      const txtIn = document.createElement("input");
      txtIn.type = "text";
      txtIn.value = String(val ?? "");
      txtIn.oninput = () => onDraftChange(txtIn.value, false);
      txtIn.onkeydown = (e) => {
        if (e.key === "Enter") {
          e.preventDefault();
          e.stopPropagation();
          if (getInvalidParams().length === 0 && getPendingUpdates().length > 0) runPendingUpdates();
        }
      };
      card.appendChild(txtIn);
    }
    return card;
  };

  for (const [sid, tps] of groups.entries()) {
    const grp = document.createElement("div");
    grp.className = "param-grp";
    if (liveState.scope === "all") {
      const hdr = document.createElement("div");
      hdr.className = "param-grp-hdr";
      const sIdx = tps[0].step_index;
      hdr.textContent = sIdx + ": " + sid;
      hdr.title = "Click to jump to step " + sid;
      hdr.onclick = () => {
        const rec = currentRecord();
        const found = rec.steps.findIndex(s => s.id === sid);
        if (found >= 0) { state.stepIdx = found; state.imgIdx = 0; renderAll(); }
      };
      grp.appendChild(hdr);
    }

    const activeTps = [];
    const defaultTps = [];
    for (const tp of tps) {
      if (!tp.is_default || isParamPending(tp) || isParamTuned(tp)) activeTps.push(tp);
      else defaultTps.push(tp);
    }

    for (const tp of activeTps) grp.appendChild(buildParamCard(tp));

    if (defaultTps.length > 0) {
      const isOpen = liveState.showAllDefaults || !!liveState.expandedDefSteps[sid] ||
                     (liveState.scope === "step" && activeTps.length === 0);
      const tog = document.createElement("button");
      tog.className = "param-def-toggle";
      tog.textContent = (isOpen ? "\\u25BE Hide defaults (" : "\\u25B8 More defaults (") + defaultTps.length + ")";
      tog.onclick = () => {
        if (liveState.showAllDefaults) {
          liveState.showAllDefaults = false;
          liveState.expandedDefSteps[sid] = false;
        } else {
          liveState.expandedDefSteps[sid] = !isOpen;
        }
        renderParamPanel();
      };
      grp.appendChild(tog);
      if (isOpen) {
        const box = document.createElement("div");
        box.className = "param-def-box";
        for (const tp of defaultTps) box.appendChild(buildParamCard(tp));
        grp.appendChild(box);
      }
    }
    listEl.appendChild(grp);
  }
  updateLiveButtons();
  fiaConnectLifecycle(LIVE.token);
}

function applyStepPatches(stepsMap) {
  const rec = currentRecord();
  for (const [idxStr, stObj] of Object.entries(stepsMap || {})) {
    const idx = parseInt(idxStr, 10);
    const pos = rec.steps.findIndex(s => s.index === idx);
    if (pos >= 0) {
      rec.steps[pos] = stObj;
    }
  }
  state.decodedCache = {};
}

async function runPendingUpdates() {
  if (!LIVE.enabled || liveState.running) return;
  if (getInvalidParams().length > 0) return;
  const updates = getPendingUpdates();
  if (updates.length === 0) return;

  liveState.running = true;
  updateLiveButtons();
  setLiveStatus("\\u27F3 Re-running downstream steps...", "busy");

  let res;
  const rowIdx = currentRowIndex();
  try {
    const resp = await fetch("/api/update", {
      method: "POST",
      headers: { "Content-Type": "application/json", "X-FIA-Token": LIVE.token },
      body: JSON.stringify({ updates, row_idx: rowIdx })
    });
    res = await resp.json();
  } catch (err) {
    setLiveStatus("\\u2716 Server unreachable (stopped?)", "err");
    liveState.running = false;
    updateLiveButtons();
    return;
  }

  try {
    if (!res.ok) {
      setLiveStatus("\\u2716 " + (res.error || "Re-run failed"), "err");
      liveState.running = false;
      updateLiveButtons();
      return;
    }
    for (const u of updates) {
      liveState.committed[u.step_id + "::" + u.param_id] = u.value;
    }
    if (res.workflow_code) liveState.workflowCode = res.workflow_code;
    applyStepPatches(res.steps);
    invalidateOtherRows(rowIdx);
    const nRec = (res.recomputed_steps || []).length;
    setLiveStatus("\\u2713 Updated " + nRec + " step" + (nRec === 1 ? "" : "s") + " in " + res.elapsed_total_ms + " ms", "ok");
    liveState.running = false;
    renderAll(true);
  } catch (err) {
    setLiveStatus("\\u2716 Render error: " + (err && err.message ? err.message : String(err)), "err");
    liveState.running = false;
    updateLiveButtons();
  }
}

async function resetAllParams() {
  if (!LIVE.enabled || liveState.running) return;
  const anyCommittedDiff = LIVE.tunables.some(tp => isParamTuned(tp));
  if (!anyCommittedDiff) {
    for (const tp of LIVE.tunables) {
      const k = paramKey(tp);
      liveState.draft[k] = liveState.orig[k];
    }
    setLiveStatus("\\u25CF Ready", "");
    renderAll(true);
    return;
  }

  liveState.running = true;
  updateLiveButtons();
  setLiveStatus("\\u27F3 Resetting workflow...", "busy");
  let res;
  const rowIdx = currentRowIndex();
  try {
    const resp = await fetch("/api/reset", {
      method: "POST",
      headers: { "Content-Type": "application/json", "X-FIA-Token": LIVE.token },
      body: JSON.stringify({ row_idx: rowIdx })
    });
    res = await resp.json();
  } catch (err) {
    setLiveStatus("\\u2716 Server unreachable", "err");
    liveState.running = false;
    updateLiveButtons();
    return;
  }
  try {
    if (res.ok) {
      for (const tp of LIVE.tunables) {
        const k = paramKey(tp);
        liveState.committed[k] = liveState.orig[k];
        liveState.draft[k] = liveState.orig[k];
      }
      if (res.workflow_code) liveState.workflowCode = res.workflow_code;
      applyStepPatches(res.steps);
      invalidateOtherRows(rowIdx);
      setLiveStatus("\\u25CF Reset to original", "ok");
    } else {
      setLiveStatus("\\u2716 " + (res.error || "Reset failed"), "err");
    }
  } catch (err) {
    setLiveStatus("\\u2716 Render error: " + (err && err.message ? err.message : String(err)), "err");
  }
  liveState.running = false;
  renderAll(true);
}

function initLiveTuning() {
  if (!LIVE.enabled) {
    if (LIVE.lazy && LIVE.token) fiaConnectLifecycle(LIVE.token);
    return;
  }
  document.getElementById("liveBar").style.display = "flex";
  for (const tp of (LIVE.tunables || [])) {
    const k = paramKey(tp);
    liveState.orig[k] = tp.orig_value;
    liveState.committed[k] = tp.value;
    liveState.draft[k] = tp.value;
  }
  document.getElementById("btnRunUpdates").onclick = runPendingUpdates;
  document.getElementById("btnResetParams").onclick = resetAllParams;
  document.getElementById("btnCopyWf").onclick = () => copyTextClip(liveState.workflowCode, "Copied workflow R code!");
  const btnTog = document.getElementById("btnToggleParams");
  btnTog.classList.toggle("active", liveState.showPanel);
  btnTog.onclick = () => {
    liveState.showPanel = !liveState.showPanel;
    btnTog.classList.toggle("active", liveState.showPanel);
    renderParamPanel();
    requestAnimationFrame(handleViewportChange);
  };
  const btnDef = document.getElementById("btnShowAllDefaults");
  if (btnDef) {
    btnDef.onclick = () => {
      liveState.showAllDefaults = !liveState.showAllDefaults;
      if (!liveState.showAllDefaults) liveState.expandedDefSteps = {};
      renderParamPanel();
    };
  }
  document.querySelectorAll("#paramScopeSeg button").forEach(b => {
    b.onclick = () => {
      liveState.scope = b.dataset.scope;
      document.querySelectorAll("#paramScopeSeg button").forEach(x => x.classList.toggle("active", x.dataset.scope === liveState.scope));
      renderParamPanel();
    };
  });
  document.addEventListener("keydown", (e) => {
    if (e.key === "Enter" && (e.metaKey || e.ctrlKey || e.shiftKey)) {
      if (getInvalidParams().length === 0 && getPendingUpdates().length > 0 && !liveState.running) {
        e.preventDefault();
        runPendingUpdates();
      }
    }
  });
  updateLiveButtons();
  fiaConnectLifecycle(LIVE.token);
}

// Controls & Mouse Interactions (shared Display Window & Zoom/Pan bindings)
fiaBindDisplayControls({
  state,
  getEntry: () => { const imgs = getActiveImages().images; return imgs[state.imgIdx]; },
  onDisplayUpdate: updateImageOffscreen,
  onDraw: drawCanvas,
  onFit: fitView
});
document.getElementById("btnClearOverlays").onclick = () => {
  state.overlayStack = [];
  renderOverlayStack();
  drawCanvas();
};

const wrap = document.getElementById("canvasWrap");
let dragging = false, lastX = 0, lastY = 0;
wrap.onmousedown = e => { dragging = true; lastX = e.clientX; lastY = e.clientY; };
window.onmouseup = () => { dragging = false; };
window.onmousemove = e => {
  const imgs = getActiveImages().images;
  const entry = imgs[state.imgIdx];
  if (dragging) {
    state.panX += e.clientX - lastX; state.panY += e.clientY - lastY;
    lastX = e.clientX; lastY = e.clientY; drawCanvas();
  }
  if (!entry) return;
  const rect = wrap.getBoundingClientRect();
  const ix = Math.floor((e.clientX - rect.left - state.panX) / state.zoom);
  const iy = Math.floor((e.clientY - rect.top - state.panY) / state.zoom);
  const hud = document.getElementById("hud");
  if (ix >= 0 && iy >= 0 && ix < entry.orig_width && iy < entry.orig_height) {
    const sx = Math.min(entry.width - 1, Math.floor(ix * entry.width / entry.orig_width));
    const sy = Math.min(entry.height - 1, Math.floor(iy * entry.height / entry.orig_height));
    const arr = getDecoded(entry);
    const k = sy * entry.width + sx;
    let valTxt = "";
    if (entry.kind === "rgb8") valTxt = `RGB(${arr[k*3]}, ${arr[k*3+1]}, ${arr[k*3+2]})`;
    else if (entry.kind === "labels") valTxt = `label_id=${arr[k]}`;
    else if (entry.kind === "mask") valTxt = `mask=${arr[k]}`;
    else valTxt = `val=${Number(arr[k].toPrecision(5))}`;
    // Append active label/mask overlay pixel info to HUD
    let ovInfo = "";
    if (state.overlayStack.length > 0) {
      const cat = getWorkflowOverlayCatalog();
      const bits = [];
      for (let oi = state.overlayStack.length - 1; oi >= 0 && bits.length < 2; oi--) {
        const it = cat.byKey.get(state.overlayStack[oi].key);
        if (!it || (it.ovType !== "labels" && it.ovType !== "mask")) continue;
        const oim = it.imageEntry;
        const ox = Math.min(oim.width - 1, Math.floor(ix * oim.width / entry.orig_width));
        const oy = Math.min(oim.height - 1, Math.floor(iy * oim.height / entry.orig_height));
        const oval = getDecoded(oim)[oy * oim.width + ox];
        if (it.ovType === "labels") bits.push(it.name + "=#" + oval);
        else bits.push(it.name + "=" + (oval ? 1 : 0));
      }
      if (bits.length > 0) ovInfo = "  | " + bits.join(", ");
    }
    hud.textContent = `(x=${ix}, y=${iy})  ${valTxt}${ovInfo}  | zoom=${(state.zoom*100).toFixed(0)}%`;
  } else {
    hud.textContent = `(x, y) outside  | zoom=${(state.zoom*100).toFixed(0)}%`;
  }
};
wrap.onwheel = e => {
  e.preventDefault();
  const dy = e.deltaMode === 1 ? e.deltaY * 16 : (e.deltaMode === 2 ? e.deltaY * 400 : e.deltaY);
  if (!dy) return;
  const rect = wrap.getBoundingClientRect();
  const mx = e.clientX - rect.left, my = e.clientY - rect.top;
  const clamped = Math.max(-120, Math.min(120, dy));
  const factor = Math.exp(-clamped * (Math.log(1.15) / 480));
  const nextZoom = Math.min(64, Math.max(0.02, state.zoom * factor));
  const ratio = nextZoom / state.zoom;
  state.panX = mx - (mx - state.panX) * ratio;
  state.panY = my - (my - state.panY) * ratio;
  state.zoom = nextZoom;
  drawCanvas();
};
function handleViewportChange() {
  if (state.tab !== "images") return;
  if (wrap.clientWidth >= 32 && wrap.clientHeight >= 32) {
    if (state.needsFit) fitView();
    else drawCanvas();
  }
}
window.addEventListener("resize", handleViewportChange);
document.addEventListener("visibilitychange", () => { if (!document.hidden) requestAnimationFrame(handleViewportChange); });
if (typeof ResizeObserver !== "undefined") {
  const ro = new ResizeObserver(() => handleViewportChange());
  ro.observe(wrap);
}

initLiveTuning();
buildDimBar();
renderAll();
requestAnimationFrame(handleViewportChange);
</script>
</body>
</html>')
}

#' Open an Interactive Non-Blocking HTML5 Canvas Inspector & Live Parameter Tuner
#'
#' Works seamlessly across all 4 levels:
#' 1. **Single image / `fia_view`**: Min/Max sliders, histogram, Gamma, Colormap, crisp zoom/pan,
#'    live `(x, y, value)` cursor HUD, and toggleable `+ fia_layer_*()` overlays.
#' 2. **Live workflow (`fia_inspect(wf, img)` or `fia_inspect(res)`)**: Adds a Step Indexer
#'    (`0: input` -> step N), Datatype Tabs (`Images`, `Tables`, `JSON / Lists`, `ROIs`, `Vectors`),
#'    AND **live parameter widgets** for every user-supplied atomic parameter (`num`, `int`, `lgl`,
#'    `enum`/`chr`, including arithmetic/filter constants)! Edit parameters across `This Step` or
#'    `All Steps`, then click the highlighted **`Run (Cmd/Ctrl+Enter)`** button to re-run ONLY affected
#'    downstream steps without blocking your R console. Grab tuned objects back in R anytime via
#'    `fia_inspect_workflow()` and `fia_inspect_result()`.
#' 3. **N-dimensional `data.table`**: Adds a compact row stepper + on-demand `+ Add filter` picker,
#'    streaming rows lazily via `httpuv` so even large multi-image batches open instantly. When a
#'    `fia_run_result` column (default from `fia_run_dt()`) is present, the full step bar and live
#'    parameter panel are enabled automatically!
#'
#' @param x A `fia_workflow`, `fia_run_result`, `fia_image`, `fia_mask`, `fia_labels`,
#'   `fia_file_ref`, `fia_view`, or `data.table`.
#' @param input Input image (`fia_image` or file path) when `x` is a `fia_workflow`.
#' @param image_col Optional image column name when `x` is a `data.table`.
#' @param overlay_col Optional ROI/overlay column name(s) when `x` is a `data.table`.
#' @param run_col Optional workflow-run list-column name when `x` is a `data.table`.
#' @param dim_cols Optional dimension columns for top-level dropdowns (auto-detected by default).
#' @param max_dim Max canvas resolution per image (default `1024`).
#' @param max_rows Max rows included when inspecting a large `data.table` (default `50`).
#' @param live Logical or `NULL` (default). When `NULL`, automatically enables non-blocking live
#'   parameter tuning via `httpuv` whenever `x` is a `fia_workflow` or `fia_run_result` and `httpuv`
#'   is installed. Pass `live = FALSE` to generate a standalone static HTML file.
#' @param viewer Where to open the inspector: `"window"` (default -- RStudio's non-blocking internal
#'   pop-up window, never launches Chrome/Firefox), `"pane"` (RStudio docked Viewer pane),
#'   `"dialog"` (RStudio internal dialog), or `"browser"` (system browser). Controlled globally via
#'   `options(rfia.viewer = ...)`.
#' @param open Logical; if `TRUE` opens in the selected viewer.
#' @return Invisibly returns the live server URL (when `live = TRUE`) or the standalone HTML file path.
#' @export
fia_inspect <- function(x,
                        input = NULL,
                        image_col = NULL,
                        overlay_col = NULL,
                        run_col = NULL,
                        dim_cols = NULL,
                        max_dim = 1024L,
                        max_rows = 50L,
                        live = NULL,
                        viewer = getOption("rfia.viewer", "window"),
                        open = interactive()) {
  caller_env <- parent.frame()
  records <- list()
  detected_dims <- character(0)
  init_filter_cols <- character(0)
  live_wf <- NULL
  live_res <- NULL
  lazy_row_runs <- NULL
  lazy_row_meta <- NULL
  lazy_row_builder <- NULL
  use_lazy_server <- FALSE

  if (inherits(x, "fia_workflow")) {
    if (is.null(input)) {
      stop("When inspecting a fia_workflow directly, pass an input image or file path: fia_inspect(wf, img)")
    }
    live_wf <- x
    live_res <- fia_run(x, input, .caller_env = caller_env)
    x <- live_res
  }

  if (inherits(x, "fia_view")) {
    imgs <- .serialize_image_entry("image", x$img, max_dim = max_dim)
    ovs <- list()
    for (ly in x$layers) {
      pr <- .extract_overlay_primitives(ly$name, ly)
      if (length(pr) > 0L) ovs[[length(ovs) + 1L]] <- list(name = ly$name, primitives = pr)
    }
    records[[1L]] <- list(
      label = x$main %||% "view",
      dims = list(),
      steps = list(list(
        index = 0L, id = "view", expr = x$main %||% "fia_view", params = list(), elapsed_ms = 0,
        payload = list(images = imgs, tables = list(), jsons = list(), overlays = ovs, vectors = list())
      ))
    )
  } else if (inherits(x, "fia_run_result")) {
    live_wf <- live_wf %||% attr(x, "workflow")
    live_res <- x
    records[[1L]] <- .build_run_record(x, row_label = attr(x, "sample_id") %||% "Run 1", max_dim = max_dim)
  } else if (data.table::is.data.table(x) || is.data.frame(x)) {
    dt <- data.table::as.data.table(x)
    nr <- min(nrow(dt), as.integer(max_rows))
    if (nrow(dt) > max_rows) {
      message(sprintf("fia_inspect(): displaying first %d of %d rows (adjust `max_rows` if needed).", nr, nrow(dt)))
    }
    # Auto-detect run_col, image_col, overlay_col, dim_cols
    if (is.null(run_col)) {
      for (cn in names(dt)) {
        if (is.list(dt[[cn]]) && nr > 0L && inherits(dt[[cn]][[1]], "fia_run_result")) {
          run_col <- cn; break
        }
      }
    }
    if (is.null(overlay_col) && is.null(run_col)) {
      ov_cands <- character(0)
      for (cn in names(dt)) {
        if (is.list(dt[[cn]]) && nr > 0L) {
          v1 <- dt[[cn]][[1]]
          if (inherits(v1, "fia_roi") || inherits(v1, "fia_roi_set") ||
              inherits(v1, "fia_blob_snap_result") || inherits(v1, "fia_four_side_edge_result") ||
              inherits(v1, "fia_corridor_edge_result") || inherits(v1, "fia_radial_divider_result") ||
              inherits(v1, "fia_sector_wells_result") || inherits(v1, "fia_well_beads_result")) {
            ov_cands <- c(ov_cands, cn)
          }
        }
      }
      if (length(ov_cands) > 0L) overlay_col <- ov_cands
    }
    run_col_idx <- if (!is.null(run_col)) match(run_col, names(dt)) else NA_integer_
    if (is.null(dim_cols)) {
      primary_cands <- character(0)
      step_cands <- character(0)
      for (ci in seq_along(names(dt))) {
        cn <- names(dt)[ci]
        col <- dt[[cn]]
        if (!is.list(col) && !(cn %in% c(image_col, overlay_col, run_col))) {
          # Skip full filesystem path columns, but keep clean filenames (like `file`)!
          if (is.character(col) && any(grepl("[/\\\\]", col)) &&
              any(grepl("\\.(png|jpg|jpeg|tif|tiff)$", col, ignore.case = TRUE))) next
          is_step_col <- grepl(".", cn, fixed = TRUE) || (!is.na(run_col_idx) && ci > run_col_idx)
          if (is_step_col) {
            step_cands <- c(step_cands, cn)
          } else {
            primary_cands <- c(primary_cands, cn)
          }
        }
      }
      detected_dims <- c(primary_cands, step_cands)
      init_filter_cols <- character(0)
    } else {
      detected_dims <- intersect(dim_cols, names(dt))
      primary_cands <- detected_dims
      init_filter_cols <- detected_dims
    }

    # Pick concise row-label columns (prefer primary grouping columns, max 3)
    lbl_cols <- if (length(primary_cands) > 0L) primary_cands else detected_dims
    if (length(lbl_cols) > 3L) lbl_cols <- lbl_cols[seq_len(3L)]

    # Extract workflow & run handles when a run_col is present
    if (!is.null(run_col) && nr > 0L) {
      live_res <- dt[[run_col]][[1L]]
      live_wf <- attr(live_res, "workflow")
      if (is.null(live_wf) && inherits(input, "fia_workflow")) {
        live_wf <- input
      }
    }

    # Decide whether to stream rows lazily over httpuv (prevents V8 >512MB HTML crashes!)
    has_httpuv <- requireNamespace("httpuv", quietly = TRUE)
    wants_live_wf <- !is.null(live_wf) && !is.null(live_res)
    use_lazy_server <- has_httpuv && !isFALSE(live) && (
      (isTRUE(live) && (wants_live_wf || nr > 1L)) ||
      (is.null(live) && isTRUE(open) && (wants_live_wf || nr > 1L))
    )

    # Pre-compute lightweight metadata & extra overlays per row
    row_meta_list <- vector("list", nr)
    for (i in seq_len(nr)) {
      row_dims <- list()
      for (dc in detected_dims) row_dims[[dc]] <- dt[[dc]][i]
      row_lbl <- if (length(lbl_cols) == 1L) {
        as.character(dt[[lbl_cols[1L]]][i])
      } else if (length(lbl_cols) > 1L) {
        paste(vapply(lbl_cols, function(dc) paste0(dc, "=", dt[[dc]][i]), character(1)), collapse = ", ")
      } else {
        paste0("Row ", i)
      }
      extra_ovs <- list()
      if (!is.null(overlay_col)) {
        for (oc in overlay_col) {
          if (oc %in% names(dt)) {
            pr <- .extract_overlay_primitives(oc, dt[[oc]][[i]])
            if (length(pr) > 0L) extra_ovs[[length(extra_ovs) + 1L]] <- list(name = oc, primitives = pr)
          }
        }
      }
      row_meta_list[[i]] <- list(label = row_lbl, dims = row_dims, extra_overlays = extra_ovs)
    }

    if (use_lazy_server) {
      # Lightweight row stubs in initial HTML (<200 KB even for 500 rows!) — full rows load on demand!
      for (i in seq_len(nr)) {
        records[[i]] <- list(
          label = row_meta_list[[i]]$label,
          dims = row_meta_list[[i]]$dims,
          lazy = TRUE,
          steps = list()
        )
      }
      lazy_row_meta <- row_meta_list
      if (!is.null(run_col)) {
        lazy_row_runs <- dt[[run_col]][seq_len(nr)]
      } else {
        img_cols <- if (!is.null(image_col)) image_col else {
          cand <- character(0)
          for (cn in names(dt)) {
            v1 <- dt[[cn]][[1]]
            if (inherits(v1, "fia_image") || inherits(v1, "fia_mask") ||
                inherits(v1, "fia_labels") || inherits(v1, "fia_file_ref") ||
                (is.character(v1) && length(v1) == 1L && file.exists(v1))) {
              cand <- c(cand, cn)
            }
          }
          cand
        }
        lazy_row_builder <- function(i) {
          meta <- row_meta_list[[i]]
          imgs <- list()
          for (ic in img_cols) imgs <- c(imgs, .serialize_image_entry(ic, dt[[ic]][[i]], max_dim = max_dim))
          list(
            label = meta$label, dims = meta$dims,
            steps = list(list(
              index = 0L, id = "view", expr = meta$label, params = meta$dims, elapsed_ms = 0,
              payload = list(images = imgs, tables = list(), jsons = list(list(name = "row", value = meta$dims)),
                             overlays = meta$extra_overlays, vectors = list())
            ))
          )
        }
      }
    } else {
      # Static standalone HTML fallback (e.g. open = FALSE or live = FALSE)
      img_cols <- if (is.null(run_col)) {
        if (!is.null(image_col)) image_col else {
          cand <- character(0)
          for (cn in names(dt)) {
            v1 <- dt[[cn]][[1]]
            if (inherits(v1, "fia_image") || inherits(v1, "fia_mask") ||
                inherits(v1, "fia_labels") || inherits(v1, "fia_file_ref") ||
                (is.character(v1) && length(v1) == 1L && file.exists(v1))) {
              cand <- c(cand, cn)
            }
          }
          cand
        }
      } else character(0)

      for (i in seq_len(nr)) {
        meta <- row_meta_list[[i]]
        if (!is.null(run_col)) {
          records[[i]] <- .build_run_record(dt[[run_col]][[i]], row_label = meta$label,
                                            dims = meta$dims, extra_overlays = meta$extra_overlays, max_dim = max_dim)
        } else {
          imgs <- list()
          for (ic in img_cols) imgs <- c(imgs, .serialize_image_entry(ic, dt[[ic]][[i]], max_dim = max_dim))
          records[[i]] <- list(
            label = meta$label, dims = meta$dims,
            steps = list(list(
              index = 0L, id = "view", expr = meta$label, params = meta$dims, elapsed_ms = 0,
              payload = list(images = imgs, tables = list(), jsons = list(list(name = "row", value = meta$dims)),
                             overlays = meta$extra_overlays, vectors = list())
            ))
          )
        }
      }
    }
  } else {
    # Single image / mask / labels / file_ref
    imgs <- .serialize_image_entry(class(x)[1], x, max_dim = max_dim)
    records[[1L]] <- list(
      label = class(x)[1], dims = list(),
      steps = list(list(
        index = 0L, id = "view", expr = class(x)[1], params = list(), elapsed_ms = 0,
        payload = list(images = imgs, tables = list(), jsons = list(), overlays = list(), vectors = list())
      ))
    )
  }

  viewer_data <- list(
    dim_cols = as.list(detected_dims),
    init_filter_cols = as.list(init_filter_cols),
    records = records
  )

  use_live <- if (is.null(live)) {
    use_lazy_server || (isTRUE(open) && !is.null(live_wf) && !is.null(live_res) && requireNamespace("httpuv", quietly = TRUE))
  } else {
    isTRUE(live)
  }

  if (use_live) {
    if (!use_lazy_server && (is.null(live_wf) || is.null(live_res))) {
      stop("`live = TRUE` requires a `fia_workflow` (with `input`), a `fia_run_result`, or a multi-row `data.table`")
    }
    return(.fia_start_live_inspector(
      wf = live_wf, res = live_res, viewer_data = viewer_data,
      max_dim = max_dim, caller_env = caller_env, viewer = viewer, open = open,
      lazy = isTRUE(use_lazy_server),
      row_runs = lazy_row_runs,
      row_meta = lazy_row_meta,
      row_builder = lazy_row_builder
    ))
  }

  html <- .render_inspect_html(viewer_data)
  tf <- tempfile(pattern = "fia_inspect_", fileext = ".html")
  writeLines(html, tf, useBytes = TRUE)

  if (isTRUE(open)) {
    .fia_open_viewer(tf, viewer = viewer, title = "rfia Inspector",
                     width = 1180L, height = 780L, is_url = FALSE,
                     html_str = html, static_slot = "static_server")
  }
  invisible(tf)
}
