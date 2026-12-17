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

  if (inherits(obj, "fia_image") && length(obj) >= 3L) {
    # Emit BOTH RGB composite AND individual channels!
    pk_rgb <- fia_pack_for_viewer_cpp(obj, as.integer(max_dim))
    entries[[length(entries) + 1L]] <- list(
      name = paste0(name, " (RGB)"),
      kind = pk_rgb$kind,
      width = pk_rgb$width,
      height = pk_rgb$height,
      orig_width = pk_rgb$orig_width,
      orig_height = pk_rgb$orig_height,
      min = 0,
      max = 255,
      b64 = .base64_encode(pk_rgb$bytes)
    )
    for (ci in seq_along(obj)) {
      cname <- names(obj)[ci]
      pk <- fia_pack_for_viewer_cpp(obj[ci], as.integer(max_dim))
      entries[[length(entries) + 1L]] <- list(
        name = paste0(name, "$", cname),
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

  pk <- fia_pack_for_viewer_cpp(obj, as.integer(max_dim))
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

  if (inherits(obj, "fia_result_packet") && !is.null(obj$overlays)) {
    return(.extract_overlay_primitives(name, obj$overlays))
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
  .bar-dim { background: #172033; }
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
  .param-head { display: flex; align-items: center; justify-content: space-between; gap: 6px; }
  .param-lbl { font-family: ui-monospace, SFMono-Regular, Menlo, monospace; font-size: 11.5px; color: #e2e8f0;
               display: flex; align-items: center; gap: 5px; }
  .pdot { width: 6px; height: 6px; border-radius: 50%; display: inline-block; background: #f59e0b; }
  .pdot.tuned { background: #38bdf8; }
  .param-rev { background: transparent; border: none; color: #94a3b8; cursor: pointer; font-size: 12px; padding: 0 3px; }
  .param-rev:hover { color: #fff; }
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
</style>
</head>
<body>
<div id="dimBar" class="bar bar-dim" style="display:none;"></div>
<div id="liveBar" class="bar-live">
  <button id="btnRunUpdates" class="btn btn-run" disabled title="Click or press Shift+Enter (or Enter inside a parameter box) to re-run modified steps">&#9654; Run (Shift+Enter)</button>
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
    <div class="side">
      <div class="sec-title">Display Window</div>
      <canvas id="histCanvas" width="230" height="54"></canvas>
      <div class="row-ctrl"><span>Min</span><input id="minNum" type="number" step="any" style="width:88px" /></div>
      <input id="minSlider" type="range" min="0" max="1000" value="0" />
      <div class="row-ctrl"><span>Max</span><input id="maxNum" type="number" step="any" style="width:88px" /></div>
      <input id="maxSlider" type="range" min="0" max="1000" value="1000" />
      <div class="row-ctrl" style="gap:4px;">
        <button class="btn" id="btnAuto">Auto 1-99%</button>
        <button class="btn" id="btnFull">Full</button>
        <button class="btn" id="btn255">0-255</button>
      </div>
      <div class="row-ctrl"><span>Gamma</span><span id="gammaVal">1.00</span></div>
      <input id="gammaSlider" type="range" min="0.2" max="3.0" step="0.05" value="1.0" />
      <div class="row-ctrl">
        <span>Colormap</span>
        <select id="cmapSel">
          <option value="gray">Grayscale</option>
          <option value="viridis">Viridis</option>
          <option value="magma">Magma</option>
          <option value="turbo">Turbo</option>
          <option value="red">Red</option>
          <option value="green">Green</option>
          <option value="blue">Blue</option>
        </select>
      </div>
      <div class="sec-title">Zoom &amp; Pan</div>
      <div class="row-ctrl">
        <button class="btn" id="btnFit">Fit</button>
        <button class="btn" id="btn1to1">1:1</button>
        <button class="btn" id="btnZoomIn">+</button>
        <button class="btn" id="btnZoomOut">&minus;</button>
      </div>
      <div class="sec-title">Overlays</div>
      <div id="overlayList" style="display:flex; flex-direction:column; gap:4px;"></div>
    </div>
  </div>

  <div id="pane-tables" class="pane"></div>
  <div id="pane-jsons" class="pane"></div>
  <div id="pane-overlays" class="pane"></div>
  <div id="pane-vectors" class="pane"></div>

  <div id="paramSide" class="param-side">
    <div class="row-ctrl">
      <span class="sec-title">Parameters</span>
      <div class="seg" id="paramScopeSeg">
        <button data-scope="step">This Step</button>
        <button data-scope="all" class="active">All Steps</button>
      </div>
    </div>
    <div id="paramList" style="display:flex; flex-direction:column; gap:8px;"></div>
  </div>
</div>
<div id="toastMsg" class="toast-msg">Copied!</div>

<script>
const DATA = ', data_json, ';
const GLASBEY = [
  [230,25,75],[60,180,75],[255,225,25],[0,130,200],[245,130,48],[145,30,180],
  [70,240,240],[240,50,230],[210,245,60],[250,190,212],[0,128,128],[220,190,255],
  [170,110,40],[255,250,200],[128,0,0],[170,255,195],[128,128,0],[255,215,180],
  [0,0,128],[128,128,128],[255,102,102],[102,204,255],[255,178,102],[178,102,255]
];

function lerpPalette(stops) {
  const lut = new Uint8Array(256 * 3);
  for (let i = 0; i < 256; i++) {
    const t = i / 255 * (stops.length - 1);
    const k = Math.min(stops.length - 2, Math.floor(t));
    const f = t - k;
    for (let c = 0; c < 3; c++) lut[i*3+c] = Math.round(stops[k][c]*(1-f) + stops[k+1][c]*f);
  }
  return lut;
}
const CMAPS = {
  gray: lerpPalette([[0,0,0],[255,255,255]]),
  red: lerpPalette([[0,0,0],[255,0,0]]),
  green: lerpPalette([[0,0,0],[0,255,0]]),
  blue: lerpPalette([[0,0,0],[0,0,255]]),
  viridis: lerpPalette([[68,1,84],[59,82,139],[33,145,140],[94,201,98],[253,231,37]]),
  magma: lerpPalette([[0,0,4],[59,15,112],[140,41,129],[222,73,104],[254,159,109],[252,253,191]]),
  turbo: lerpPalette([[48,18,59],[70,107,227],[40,187,236],[50,242,152],[164,252,60],[250,186,57],[228,70,10],[122,4,3]])
};

function decodeB64(b64) {
  const bin = atob(b64);
  const arr = new Uint8Array(bin.length);
  for (let i = 0; i < bin.length; i++) arr[i] = bin.charCodeAt(i);
  return arr;
}

const state = {
  filteredRows: DATA.records.map((_, i) => i),
  dimFilters: {},
  rowPos: 0,
  stepIdx: 0,
  tab: "images",
  imgIdx: 0,
  zoom: 1, panX: 0, panY: 0,
  needsFit: true,
  vmin: 0, vmax: 255, dataMin: 0, dataMax: 255, gamma: 1.0, cmap: "gray",
  overlayVisible: {},
  decodedCache: {},
  imgObj: null,
  offscreen: document.createElement("canvas")
};

function currentRecord() {
  const idx = state.filteredRows[state.rowPos] ?? 0;
  return DATA.records[idx];
}
function currentStep() {
  const rec = currentRecord();
  if (state.stepIdx >= rec.steps.length) state.stepIdx = 0;
  return rec.steps[state.stepIdx];
}

function getDecoded(imgEntry) {
  if (!imgEntry._decoded) {
    const u8 = decodeB64(imgEntry.b64);
    if (imgEntry.kind === "f32") imgEntry._decoded = new Float32Array(u8.buffer, u8.byteOffset, u8.byteLength / 4);
    else if (imgEntry.kind === "labels") imgEntry._decoded = new Int32Array(u8.buffer, u8.byteOffset, u8.byteLength / 4);
    else imgEntry._decoded = u8;
  }
  return imgEntry._decoded;
}

function buildDimBar() {
  const bar = document.getElementById("dimBar");
  if (DATA.records.length <= 1) { bar.style.display = "none"; return; }
  bar.style.display = "flex";
  bar.innerHTML = "";
  const dimCols = DATA.dim_cols || [];
  for (const col of dimCols) {
    const vals = [...new Set(DATA.records.map(r => String(r.dims[col] ?? "")))];
    const lbl = document.createElement("span"); lbl.textContent = col + ":";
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
      applyDimFilter();
    };
    bar.appendChild(lbl); bar.appendChild(sel);
  }
  const prevBtn = document.createElement("button"); prevBtn.className = "btn"; prevBtn.textContent = "◀";
  const nextBtn = document.createElement("button"); nextBtn.className = "btn"; nextBtn.textContent = "▶";
  const info = document.createElement("span"); info.id = "rowInfo";
  prevBtn.onclick = () => { state.rowPos = (state.rowPos - 1 + state.filteredRows.length) % state.filteredRows.length; renderAll(); };
  nextBtn.onclick = () => { state.rowPos = (state.rowPos + 1) % state.filteredRows.length; renderAll(); };
  bar.appendChild(prevBtn); bar.appendChild(info); bar.appendChild(nextBtn);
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
  const bar = document.getElementById("tabBar");
  bar.innerHTML = "";
  const tabs = [
    ["images", "Images", pl.images.length],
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

function computeAutoWindow(arr, kind) {
  if (kind === "rgb8" || kind === "mask" || kind === "labels") return [0, 255];
  const step = Math.max(1, Math.floor(arr.length / 20000));
  const samp = [];
  for (let i = 0; i < arr.length; i += step) if (Number.isFinite(arr[i])) samp.push(arr[i]);
  if (samp.length === 0) return [0, 1];
  samp.sort((a, b) => a - b);
  const lo = samp[Math.floor(samp.length * 0.01)];
  const hi = samp[Math.min(samp.length - 1, Math.floor(samp.length * 0.99))];
  return hi > lo ? [lo, hi] : [samp[0], samp[samp.length - 1] + 1e-6];
}

function drawHistogram(arr, kind) {
  const hc = document.getElementById("histCanvas");
  const ctx = hc.getContext("2d");
  ctx.clearRect(0, 0, hc.width, hc.height);
  if ((kind !== "f32" && kind !== "rgb8") || arr.length === 0) return;
  const bins = 64, counts = new Uint32Array(bins);
  const dmin = state.dataMin, dspan = Math.max(state.dataMax - dmin, 1e-9);
  let maxC = 1;
  if (kind === "rgb8") {
    const nPx = Math.floor(arr.length / 3);
    const step = Math.max(1, Math.floor(nPx / 40000));
    for (let i = 0; i < nPx; i += step) {
      const lum = 0.2126 * arr[i*3] + 0.7152 * arr[i*3+1] + 0.0722 * arr[i*3+2];
      const b = Math.max(0, Math.min(bins - 1, Math.floor((lum - dmin) / dspan * (bins - 1))));
      counts[b]++;
      if (counts[b] > maxC) maxC = counts[b];
    }
  } else {
    const step = Math.max(1, Math.floor(arr.length / 40000));
    for (let i = 0; i < arr.length; i += step) {
      const b = Math.max(0, Math.min(bins - 1, Math.floor((arr[i] - dmin) / dspan * (bins - 1))));
      counts[b]++;
      if (counts[b] > maxC) maxC = counts[b];
    }
  }
  ctx.fillStyle = "#38bdf8";
  const bw = hc.width / bins;
  for (let b = 0; b < bins; b++) {
    const h = Math.log1p(counts[b]) / Math.log1p(maxC) * (hc.height - 4);
    ctx.fillRect(b * bw, hc.height - h, Math.max(1, bw - 0.5), h);
  }
  const xLo = (state.vmin - dmin) / dspan * hc.width;
  const xHi = (state.vmax - dmin) / dspan * hc.width;
  ctx.strokeStyle = "#facc15"; ctx.lineWidth = 1.5;
  ctx.beginPath(); ctx.moveTo(xLo, 0); ctx.lineTo(xLo, hc.height); ctx.moveTo(xHi, 0); ctx.lineTo(xHi, hc.height); ctx.stroke();
}

function updateImageOffscreen() {
  const pl = currentStep().payload;
  if (pl.images.length === 0) return;
  if (state.imgIdx >= pl.images.length) state.imgIdx = 0;
  const entry = pl.images[state.imgIdx];
  const arr = getDecoded(entry);
  const w = entry.width, h = entry.height;
  state.offscreen.width = w; state.offscreen.height = h;
  const octx = state.offscreen.getContext("2d");
  const imgData = octx.createImageData(w, h);
  const d = imgData.data;
  const n = w * h;

  if (entry.kind === "rgb8") {
    const lo = state.vmin, span = Math.max(state.vmax - lo, 1e-6), g = state.gamma;
    for (let i = 0; i < n; i++) {
      for (let c = 0; c < 3; c++) {
        let t = Math.max(0, Math.min(1, (arr[i*3+c] - lo) / span));
        if (g !== 1.0) t = Math.pow(t, g);
        d[i*4+c] = Math.round(t * 255);
      }
      d[i*4+3] = 255;
    }
  } else if (entry.kind === "mask") {
    for (let i = 0; i < n; i++) {
      const v = arr[i] ? 255 : 0;
      d[i*4] = v; d[i*4+1] = v; d[i*4+2] = v; d[i*4+3] = 255;
    }
  } else if (entry.kind === "labels") {
    for (let i = 0; i < n; i++) {
      const id = arr[i];
      if (id > 0) {
        const col = GLASBEY[(id - 1) % GLASBEY.length];
        d[i*4] = col[0]; d[i*4+1] = col[1]; d[i*4+2] = col[2]; d[i*4+3] = 255;
      } else {
        d[i*4] = 0; d[i*4+1] = 0; d[i*4+2] = 0; d[i*4+3] = 255;
      }
    }
  } else {
    const lut = CMAPS[state.cmap] || CMAPS.gray;
    const lo = state.vmin, span = Math.max(state.vmax - lo, 1e-9), g = state.gamma;
    for (let i = 0; i < n; i++) {
      let t = Math.max(0, Math.min(1, (arr[i] - lo) / span));
      if (g !== 1.0) t = Math.pow(t, g);
      const ci = Math.min(255, Math.max(0, Math.round(t * 255))) * 3;
      d[i*4] = lut[ci]; d[i*4+1] = lut[ci+1]; d[i*4+2] = lut[ci+2]; d[i*4+3] = 255;
    }
  }
  octx.putImageData(imgData, 0, 0);
  drawHistogram(arr, entry.kind);
  drawCanvas();
}

function drawCanvas() {
  const wrap = document.getElementById("canvasWrap");
  const canvas = document.getElementById("viewCanvas");
  const pl = currentStep().payload;
  if (pl.images.length === 0) return;
  const cw = wrap.clientWidth, ch = wrap.clientHeight;
  if (cw < 32 || ch < 32) {
    state.needsFit = true;
    return;
  }
  if (state.needsFit) {
    fitView();
    return;
  }
  const entry = pl.images[state.imgIdx];
  canvas.width = cw; canvas.height = ch;
  const ctx = canvas.getContext("2d");
  ctx.imageSmoothingEnabled = false;
  ctx.clearRect(0, 0, canvas.width, canvas.height);

  ctx.save();
  ctx.translate(state.panX, state.panY);
  ctx.scale(state.zoom, state.zoom);
  ctx.drawImage(state.offscreen, 0, 0, entry.orig_width, entry.orig_height);

  // Draw active vector overlays at pixel centers (+0.5, +0.5) in (0, 0) upper-left (x, y) coords!
  ctx.save();
  ctx.translate(0.5, 0.5);
  for (const ov of pl.overlays) {
    if (state.overlayVisible[ov.name] === false) continue;
    for (const p of ov.primitives) {
      ctx.save();
      ctx.strokeStyle = p.color || "#22c55e";
      ctx.fillStyle = p.color || "#22c55e";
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
  }
  ctx.restore();
  ctx.restore();
}

function fitView() {
  const wrap = document.getElementById("canvasWrap");
  const pl = currentStep().payload;
  if (pl.images.length === 0) return;
  const cw = wrap.clientWidth, ch = wrap.clientHeight;
  if (cw < 32 || ch < 32) {
    state.needsFit = true;
    return;
  }
  const entry = pl.images[state.imgIdx];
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

function syncSliders() {
  const dmin = state.dataMin, dspan = Math.max(state.dataMax - dmin, 1e-9);
  document.getElementById("minNum").value = Number(state.vmin.toPrecision(5));
  document.getElementById("maxNum").value = Number(state.vmax.toPrecision(5));
  document.getElementById("minSlider").value = Math.max(0, Math.min(1000, Math.round((state.vmin - dmin) / dspan * 1000)));
  document.getElementById("maxSlider").value = Math.max(0, Math.min(1000, Math.round((state.vmax - dmin) / dspan * 1000)));
}

function loadActiveImage(resetWindow = true, preserveView = false) {
  const pl = currentStep().payload;
  const subBar = document.getElementById("imgSubBar");
  subBar.innerHTML = "";
  pl.images.forEach((im, idx) => {
    const p = document.createElement("button");
    p.className = "pill" + (idx === state.imgIdx ? " active" : "");
    p.textContent = im.name + " (" + im.orig_width + "x" + im.orig_height + ")";
    p.onclick = () => { state.imgIdx = idx; loadActiveImage(true, false); };
    subBar.appendChild(p);
  });
  const ovBox = document.getElementById("overlayList");
  ovBox.innerHTML = "";
  if (pl.overlays.length === 0) {
    const emptyMsg = document.createElement("span");
    emptyMsg.style.color = "#64748b";
    emptyMsg.textContent = "No overlays";
    ovBox.appendChild(emptyMsg);
  } else {
    for (const ov of pl.overlays) {
      if (state.overlayVisible[ov.name] === undefined) state.overlayVisible[ov.name] = true;
      const lbl = document.createElement("label");
      lbl.style.display = "flex"; lbl.style.alignItems = "center"; lbl.style.gap = "6px";
      const cb = document.createElement("input"); cb.type = "checkbox"; cb.checked = state.overlayVisible[ov.name];
      cb.onchange = () => { state.overlayVisible[ov.name] = cb.checked; drawCanvas(); };
      lbl.appendChild(cb);
      lbl.appendChild(document.createTextNode(ov.name + " (" + ov.primitives.length + ")"));
      ovBox.appendChild(lbl);
    }
  }
  if (pl.images.length === 0) return;
  const entry = pl.images[state.imgIdx];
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
  const info = document.getElementById("rowInfo");
  if (info) info.textContent = "Row " + (state.rowPos + 1) + " / " + state.filteredRows.length + " (" + currentRecord().label + ")";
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
      out.push({ step_id: tp.step_id, param_id: tp.id, path: tp.path, kind: tp.kind, value: liveState.draft[paramKey(tp)] });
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

function updateLiveButtons() {
  if (!LIVE.enabled) return;
  const pending = getPendingUpdates();
  const btnRun = document.getElementById("btnRunUpdates");
  const btnReset = document.getElementById("btnResetParams");
  if (liveState.running) {
    btnRun.disabled = true;
    btnRun.classList.remove("dirty");
    btnRun.textContent = "\\u27F3 Running...";
  } else if (pending.length > 0) {
    btnRun.disabled = false;
    btnRun.classList.add("dirty");
    btnRun.textContent = pending.length === 1
      ? "\\u25B6 Run Update (Shift+Enter)"
      : ("\\u25B6 Run " + pending.length + " Updates (Shift+Enter)");
  } else {
    btnRun.disabled = true;
    btnRun.classList.remove("dirty");
    btnRun.textContent = "\\u25B6 Run (Shift+Enter)";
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

    for (const tp of tps) {
      const k = paramKey(tp);
      const val = liveState.draft[k];
      const pend = isParamPending(tp);
      const tuned = isParamTuned(tp);

      const card = document.createElement("div");
      card.className = "param-item" + (pend ? " pending" : (tuned ? " tuned" : ""));

      const head = document.createElement("div");
      head.className = "param-head";
      const lbl = document.createElement("span");
      lbl.className = "param-lbl";
      if (pend) { const d = document.createElement("span"); d.className = "pdot"; lbl.appendChild(d); }
      else if (tuned) { const d = document.createElement("span"); d.className = "pdot tuned"; lbl.appendChild(d); }
      lbl.appendChild(document.createTextNode(tp.name));
      head.appendChild(lbl);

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

      const onDraftChange = (newVal, rerenderCard = false) => {
        liveState.draft[k] = newVal;
        card.className = "param-item" + (isParamPending(tp) ? " pending" : (isParamTuned(tp) ? " tuned" : ""));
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
        numIn.value = Number(val);
        numIn.style.width = "100%";

        let sMin = Number(tp.min), sMax = Number(tp.max), sStep = Number(tp.step || (tp.kind === "int" ? 1 : 0.1));
        if (Number(val) < sMin) sMin = Number(val);
        if (Number(val) > sMax) sMax = Number(val);

        const rng = document.createElement("input");
        rng.type = "range";
        rng.min = sMin; rng.max = sMax; rng.step = sStep;
        rng.value = Number(val);
        rng.style.width = "100%";

        rng.oninput = () => {
          const v = tp.kind === "int" ? Math.round(parseFloat(rng.value)) : parseFloat(rng.value);
          numIn.value = v;
          onDraftChange(v, false);
        };
        numIn.oninput = () => {
          const v = tp.kind === "int" ? parseInt(numIn.value, 10) : parseFloat(numIn.value);
          if (!Number.isFinite(v)) return;
          if (v < parseFloat(rng.min)) rng.min = v;
          if (v > parseFloat(rng.max)) rng.max = v;
          rng.value = v;
          onDraftChange(v, false);
        };
        numIn.onkeydown = (e) => {
          if (e.key === "Enter") {
            e.preventDefault();
            if (getPendingUpdates().length > 0) runPendingUpdates();
          }
        };
        card.appendChild(numIn);
        card.appendChild(rng);
      } else {
        const txtIn = document.createElement("input");
        txtIn.type = "text";
        txtIn.value = String(val ?? "");
        txtIn.oninput = () => onDraftChange(txtIn.value, false);
        txtIn.onkeydown = (e) => {
          if (e.key === "Enter") {
            e.preventDefault();
            if (getPendingUpdates().length > 0) runPendingUpdates();
          }
        };
        card.appendChild(txtIn);
      }
      grp.appendChild(card);
    }
    listEl.appendChild(grp);
  }
  updateLiveButtons();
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
  const updates = getPendingUpdates();
  if (updates.length === 0) return;

  liveState.running = true;
  updateLiveButtons();
  setLiveStatus("\\u27F3 Re-running downstream steps...", "busy");

  let res;
  try {
    const resp = await fetch("/api/update", {
      method: "POST",
      headers: { "Content-Type": "application/json", "X-FIA-Token": LIVE.token },
      body: JSON.stringify({ updates })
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
  try {
    const resp = await fetch("/api/reset", {
      method: "POST",
      headers: { "Content-Type": "application/json", "X-FIA-Token": LIVE.token },
      body: "{}"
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
  if (!LIVE.enabled) return;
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
  document.querySelectorAll("#paramScopeSeg button").forEach(b => {
    b.onclick = () => {
      liveState.scope = b.dataset.scope;
      document.querySelectorAll("#paramScopeSeg button").forEach(x => x.classList.toggle("active", x.dataset.scope === liveState.scope));
      renderParamPanel();
    };
  });
  document.addEventListener("keydown", (e) => {
    if (e.key === "Enter" && e.shiftKey) {
      if (getPendingUpdates().length > 0 && !liveState.running) {
        e.preventDefault();
        runPendingUpdates();
      }
    }
  });
  updateLiveButtons();
}

// Controls & Mouse Interactions
document.getElementById("minSlider").oninput = e => {
  state.vmin = state.dataMin + (e.target.value / 1000) * Math.max(state.dataMax - state.dataMin, 1e-9);
  if (state.vmin >= state.vmax) state.vmax = state.vmin + 1e-6;
  document.getElementById("minNum").value = Number(state.vmin.toPrecision(5));
  updateImageOffscreen();
};
document.getElementById("maxSlider").oninput = e => {
  state.vmax = state.dataMin + (e.target.value / 1000) * Math.max(state.dataMax - state.dataMin, 1e-9);
  if (state.vmax <= state.vmin) state.vmin = state.vmax - 1e-6;
  document.getElementById("maxNum").value = Number(state.vmax.toPrecision(5));
  updateImageOffscreen();
};
document.getElementById("minNum").onchange = e => { state.vmin = parseFloat(e.target.value); syncSliders(); updateImageOffscreen(); };
document.getElementById("maxNum").onchange = e => { state.vmax = parseFloat(e.target.value); syncSliders(); updateImageOffscreen(); };
document.getElementById("btnAuto").onclick = () => {
  const entry = currentStep().payload.images[state.imgIdx]; if (!entry) return;
  [state.vmin, state.vmax] = computeAutoWindow(getDecoded(entry), entry.kind);
  syncSliders(); updateImageOffscreen();
};
document.getElementById("btnFull").onclick = () => {
  state.vmin = state.dataMin; state.vmax = state.dataMax; syncSliders(); updateImageOffscreen();
};
document.getElementById("btn255").onclick = () => {
  state.vmin = 0; state.vmax = 255; syncSliders(); updateImageOffscreen();
};
document.getElementById("gammaSlider").oninput = e => {
  state.gamma = parseFloat(e.target.value);
  document.getElementById("gammaVal").textContent = state.gamma.toFixed(2);
  updateImageOffscreen();
};
document.getElementById("cmapSel").onchange = e => { state.cmap = e.target.value; updateImageOffscreen(); };
document.getElementById("btnFit").onclick = fitView;
document.getElementById("btn1to1").onclick = () => {
  const wrapEl = document.getElementById("canvasWrap");
  const pl = currentStep().payload;
  const entry = pl.images[state.imgIdx];
  state.zoom = 1;
  state.needsFit = false;
  if (entry && wrapEl.clientWidth > 0) {
    state.panX = (wrapEl.clientWidth - entry.orig_width) / 2;
    state.panY = (wrapEl.clientHeight - entry.orig_height) / 2;
  } else {
    state.panX = 10; state.panY = 10;
  }
  drawCanvas();
};
function zoomByCenter(factor) {
  const wrapEl = document.getElementById("canvasWrap");
  const cx = wrapEl.clientWidth / 2, cy = wrapEl.clientHeight / 2;
  state.panX = cx - (cx - state.panX) * factor;
  state.panY = cy - (cy - state.panY) * factor;
  state.zoom *= factor;
  state.needsFit = false;
  drawCanvas();
}
document.getElementById("btnZoomIn").onclick = () => zoomByCenter(1.3);
document.getElementById("btnZoomOut").onclick = () => zoomByCenter(1 / 1.3);

const wrap = document.getElementById("canvasWrap");
let dragging = false, lastX = 0, lastY = 0;
wrap.onmousedown = e => { dragging = true; lastX = e.clientX; lastY = e.clientY; };
window.onmouseup = () => { dragging = false; };
window.onmousemove = e => {
  const pl = currentStep().payload;
  const entry = pl.images[state.imgIdx];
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
    hud.textContent = `(x=${ix}, y=${iy})  ${valTxt}  | zoom=${(state.zoom*100).toFixed(0)}%`;
  } else {
    hud.textContent = `(x, y) outside  | zoom=${(state.zoom*100).toFixed(0)}%`;
  }
};
wrap.onwheel = e => {
  e.preventDefault();
  const rect = wrap.getBoundingClientRect();
  const mx = e.clientX - rect.left, my = e.clientY - rect.top;
  const factor = e.deltaY < 0 ? 1.15 : 1 / 1.15;
  state.panX = mx - (mx - state.panX) * factor;
  state.panY = my - (my - state.panY) * factor;
  state.zoom *= factor;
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
#'    `All Steps`, then click the highlighted **`Run (Shift+Enter)`** button to re-run ONLY affected
#'    downstream steps without blocking your R console. Grab tuned objects back in R anytime via
#'    `fia_inspect_workflow()` and `fia_inspect_result()`.
#' 3. **N-dimensional `data.table`**: Adds top-level dimension dropdown filters + row stepper,
#'    inspecting either a `fia_run_result` column or an image column + adjacent ROI/overlay columns.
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
  live_wf <- NULL
  live_res <- NULL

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
    if (is.null(overlay_col)) {
      ov_cands <- character(0)
      for (cn in names(dt)) {
        if (is.list(dt[[cn]]) && nr > 0L) {
          v1 <- dt[[cn]][[1]]
          if (inherits(v1, "fia_roi") || inherits(v1, "fia_roi_set") ||
              inherits(v1, "fia_blob_snap_result") || inherits(v1, "fia_four_side_edge_result")) {
            ov_cands <- c(ov_cands, cn)
          }
        }
      }
      if (length(ov_cands) > 0L) overlay_col <- ov_cands
    }
    if (is.null(dim_cols)) {
      for (cn in names(dt)) {
        col <- dt[[cn]]
        if (!is.list(col) && !(cn %in% c(image_col, overlay_col, run_col))) {
          # Skip file path columns as dimension filters unless very few unique values
          if (is.character(col) && any(grepl("\\.(png|jpg|jpeg|tif|tiff)$", col, ignore.case = TRUE))) next
          detected_dims <- c(detected_dims, cn)
        }
      }
    } else {
      detected_dims <- intersect(dim_cols, names(dt))
    }

    for (i in seq_len(nr)) {
      row_dims <- list()
      for (dc in detected_dims) row_dims[[dc]] <- dt[[dc]][i]
      row_lbl <- if (length(detected_dims) > 0L) {
        paste(vapply(detected_dims, function(dc) paste0(dc, "=", dt[[dc]][i]), character(1)), collapse = ", ")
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

      if (!is.null(run_col)) {
        records[[i]] <- .build_run_record(dt[[run_col]][[i]], row_label = row_lbl,
                                          dims = row_dims, extra_overlays = extra_ovs, max_dim = max_dim)
      } else {
        # Direct data.table image column(s) mode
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
        imgs <- list()
        for (ic in img_cols) imgs <- c(imgs, .serialize_image_entry(ic, dt[[ic]][[i]], max_dim = max_dim))
        records[[i]] <- list(
          label = row_lbl, dims = row_dims,
          steps = list(list(
            index = 0L, id = "view", expr = row_lbl, params = row_dims, elapsed_ms = 0,
            payload = list(images = imgs, tables = list(), jsons = list(list(name = "row", value = row_dims)),
                           overlays = extra_ovs, vectors = list())
          ))
        )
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

  viewer_data <- list(dim_cols = as.list(detected_dims), records = records)

  use_live <- if (is.null(live)) {
    isTRUE(open) && !is.null(live_wf) && !is.null(live_res) && requireNamespace("httpuv", quietly = TRUE)
  } else {
    isTRUE(live)
  }

  if (use_live) {
    if (is.null(live_wf) || is.null(live_res)) {
      stop("`live = TRUE` requires a `fia_workflow` (with `input`) or a `fia_run_result`")
    }
    return(.fia_start_live_inspector(
      wf = live_wf, res = live_res, viewer_data = viewer_data,
      max_dim = max_dim, caller_env = caller_env, viewer = viewer, open = open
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
