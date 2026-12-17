# Interactive Workflow ROI Creator & Live C++ Snap Tuner (`fia_get_user_roi()`)
# Launches a purpose-built HTML5 Canvas ROI Editor inside RStudio's internal window
# ONLY when no ROI exists yet for `(sample_id, name)` or `force = TRUE`.
# Reuses `.fia_display_window_*()` from viewer_shared.R for identical image controls.

.normalize_roi_types <- function(type) {
  manual_types <- c("polygon", "point", "line", "polyline", "quad", "rect", "circle", "ellipse")
  snap_tools <- c("snap.blob", "snap.circle", "snap.edge", "snap.corridor", "snap.quad")
  if (is.null(type) || length(type) == 0L) {
    return(list(tools = "polygon", hints = list()))
  }
  t_in <- tolower(trimws(as.character(type)))
  alias_map <- c(
    pt = "point", points = "point",
    seg = "line", segment = "line",
    poly = "polygon",
    box = "rect", rectangle = "rect", bbox = "rect",
    circ = "circle",
    ell = "ellipse",
    snap.seed = "snap.blob",
    snap.line = "snap.edge",
    snap.single_edge = "snap.edge",
    snap.corridor_edges = "snap.corridor",
    snap.quad_edges = "snap.quad",
    snap.rectangle = "snap.rect",
    snap.rectangle_edges = "snap.rect",
    snap.parallelogram_edges = "snap.parallelogram"
  )
  out <- character(0)
  hints <- list()
  for (tk in t_in) {
    if (tk == "any" || tk == "all") {
      out <- c(out, manual_types)
    } else if (tk == "snap") {
      out <- c(out, snap_tools)
    } else {
      if (tk %in% names(alias_map)) tk <- unname(alias_map[tk])
      if (tk == "snap.blob_circle") {
        out <- c(out, "snap.blob"); hints$blob_init <- "circle"
      } else if (tk == "snap.blob_box") {
        out <- c(out, "snap.blob"); hints$blob_init <- "box"
      } else if (tk == "snap.blob_contour") {
        out <- c(out, "snap.blob"); hints$blob_init <- "contour"
      } else if (tk == "snap.rect") {
        out <- c(out, "snap.quad"); hints$constraint <- "rectangle"
      } else if (tk == "snap.parallelogram") {
        out <- c(out, "snap.quad"); hints$constraint <- "parallelogram"
      } else if (tk %in% c(manual_types, snap_tools)) {
        out <- c(out, tk)
      } else {
        stop("Unknown ROI type '", tk, "'. Expected manual types (",
             paste(c(manual_types, "any"), collapse = ", "),
             ") or snap types (snap, snap.blob, snap.blob_circle, snap.blob_box, snap.blob_contour, ",
             "snap.circle, snap.edge, snap.corridor, snap.quad, snap.rect, snap.parallelogram).")
      }
    }
  }
  list(tools = unique(out), hints = hints)
}

.sanitize_roi_token <- function(x, fallback = "roi") {
  s <- as.character(x)[1L]
  if (is.na(s) || !nzchar(s)) return(fallback)
  s <- gsub("[^A-Za-z0-9._-]+", "_", s)
  s <- gsub("^_+|_+$", "", s)
  if (!nzchar(s)) fallback else s
}

.find_fia_ctx <- function(caller_env) {
  env <- caller_env
  for (i in 1:4) {
    if (is.null(env) || identical(env, emptyenv())) break
    if (exists(".fia_ctx", envir = env, inherits = FALSE)) {
      v <- get(".fia_ctx", envir = env, inherits = FALSE)
      if (is.list(v)) return(v)
    }
    env <- parent.env(env)
  }
  NULL
}

.fia_roi_from_editor_payload <- function(payload, name = "roi", multi = FALSE, allow_empty = FALSE) {
  items <- payload$items
  if (is.null(items) || length(items) == 0L) {
    if (isTRUE(allow_empty)) {
      return(if (isTRUE(multi)) fia_roi_set(list()) else NULL)
    }
    stop("No ROI geometry received from editor")
  }
  rois <- vector("list", length(items))
  for (i in seq_along(items)) {
    it <- items[[i]]
    raw_kind <- tolower(as.character(it$kind %||% "polygon"))
    is_quad <- identical(raw_kind, "quad")
    kind <- if (is_quad) "polygon" else raw_kind
    role <- as.character(it$role %||% (if (is_quad) "quad" else ""))
    lbl <- as.character(it$label %||% "")
    if (!nzchar(lbl)) lbl <- if (isTRUE(multi)) paste0(name, "_", i) else name
    pts <- data.table::data.table(x = numeric(0), y = numeric(0))
    if (!is.null(it$points) && length(it$points) > 0L) {
      xs <- vapply(it$points, function(p) as.numeric(p$x %||% p[[1L]] %||% 0), numeric(1))
      ys <- vapply(it$points, function(p) as.numeric(p$y %||% p[[2L]] %||% 0), numeric(1))
      pts <- data.table::data.table(x = xs, y = ys)
    }
    r <- .make_roi(
      kind = kind,
      id = as.integer(it$id %||% i),
      label = lbl,
      role = role,
      color = as.character(it$color %||% "#22c55e"),
      dashed = isTRUE(it$dashed),
      x = as.numeric(it$x %||% 0),
      y = as.numeric(it$y %||% 0),
      width = as.numeric(it$width %||% 0),
      height = as.numeric(it$height %||% 0),
      rx = as.numeric(it$rx %||% 0),
      ry = as.numeric(it$ry %||% 0),
      angle_deg = as.numeric(it$angle_deg %||% 0),
      points = pts
    )
    if (is.list(it$snap) && length(it$snap) > 0L) {
      attr(r, "snap") <- it$snap
    }
    rois[[i]] <- r
  }
  if (isTRUE(multi) || length(rois) > 1L) {
    return(fia_roi_set(rois))
  }
  rois[[1L]]
}

.fia_roi_to_editor_items <- function(existing_roi) {
  if (is.null(existing_roi)) return(list())
  raw_list <- if (inherits(existing_roi, "fia_roi_set")) unclass(existing_roi) else list(existing_roi)
  lapply(raw_list, function(r) {
    p <- .fia_roi_to_plain(r)
    if (identical(p$kind, "polygon") && identical(p$role, "quad") && length(p$points) == 4L) {
      p$kind <- "quad"
    }
    p
  })
}

.render_user_roi_html <- function(editor_data, title = "rfia ROI Editor") {
  data_json <- as.character(jsonlite::toJSON(editor_data, auto_unbox = TRUE, null = "null", na = "null"))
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
         background: #0f172a; color: #e2e8f0; display: flex; flex-direction: column; height: 100vh; overflow: hidden; user-select: none; }
  .bar { background: #1e293b; border-bottom: 1px solid #334155; padding: 6px 10px;
         display: flex; flex-wrap: wrap; align-items: center; gap: 7px; font-size: 12px; }
  .bar-top { justify-content: space-between; background: #131c2e; }
  .bar-group { display: flex; flex-wrap: wrap; align-items: center; gap: 6px; }
  .ctx-badge { background: #0f172a; border: 1px solid #334155; border-radius: 5px; padding: 3px 8px;
               font-family: ui-monospace, SFMono-Regular, Menlo, monospace; font-size: 11.5px; color: #93c5fd; }
  .prompt-txt { color: #cbd5e1; font-size: 12px; }
  .btn { background: #334155; color: #f8fafc; border: 1px solid #475569; border-radius: 4px;
         padding: 4px 9px; cursor: pointer; font-size: 12px; }
  .btn:hover:not(:disabled) { background: #475569; }
  .btn:disabled { opacity: 0.4; cursor: not-allowed; }
  .btn.active { background: #0284c7; border-color: #38bdf8; color: #fff; font-weight: 600; }
  .btn-snap { border-color: #0ea5e9; color: #bae6fd; }
  .btn-snap.active { background: #0284c7; border-color: #7dd3fc; color: #fff; }
  .btn-save { background: #10b981; color: #052e16; border-color: #34d399; font-weight: 700;
              box-shadow: 0 0 0 2px rgba(16,185,129,0.22); }
  .btn-save:hover:not(:disabled) { background: #34d399; color: #022c22; }
  .btn-cancel { background: #1e293b; color: #cbd5e1; border-color: #475569; }
  .btn-cancel:hover { background: #7f1d1d; color: #fff; border-color: #f87171; }
  .pill { background: #1e293b; color: #cbd5e1; border: 1px solid #475569; border-radius: 12px;
          padding: 2px 9px; cursor: pointer; font-size: 11px; }
  .pill.active { background: #0284c7; color: #fff; border-color: #38bdf8; }
  .main { flex: 1; display: flex; overflow: hidden; min-height: 0; }
  .canvas-col { flex: 1; display: flex; flex-direction: column; min-width: 0; }
  .canvas-wrap { flex: 1; position: relative; overflow: hidden; background: #020617; cursor: crosshair; min-height: 120px; }
  .canvas-wrap.panning { cursor: grabbing; }
  .canvas-wrap.hover-handle { cursor: grab; }
  .canvas-wrap.dragging-handle { cursor: grabbing; }
  #roiCanvas { position: absolute; left: 0; top: 0; image-rendering: pixelated; }
  .hud { position: absolute; left: 8px; bottom: 8px; background: rgba(15,23,42,0.88);
         border: 1px solid #334155; border-radius: 5px; padding: 4px 9px; font-size: 11px;
         font-family: ui-monospace, SFMono-Regular, Menlo, monospace; pointer-events: none; color: #e2e8f0; }
  .hint-bar { position: absolute; left: 8px; top: 8px; background: rgba(15,23,42,0.88);
              border: 1px solid #334155; border-radius: 5px; padding: 3px 8px; font-size: 11px;
              color: #93c5fd; pointer-events: none; max-width: calc(100% - 20px); }
  .side { width: 280px; background: #1e293b; border-left: 1px solid #334155; padding: 10px;
          overflow-y: auto; display: flex; flex-direction: column; gap: 9px; font-size: 12px; flex-shrink: 0; }
  .sec-title { font-size: 11px; font-weight: 700; text-transform: uppercase; letter-spacing: 0.05em; color: #94a3b8; }
  .row-ctrl { display: flex; align-items: center; justify-content: space-between; gap: 6px; }
  select, input[type="number"], input[type="text"] { background: #0f172a; color: #e2e8f0; border: 1px solid #475569;
                                                     border-radius: 4px; padding: 2px 5px; font-size: 12px; }
  input[type="range"] { accent-color: #38bdf8; }
  .roi-card { background: #0f172a; border: 1px solid #334155; border-radius: 6px; padding: 6px 8px;
              display: flex; flex-direction: column; gap: 5px; cursor: pointer; }
  .roi-card.selected { border-color: #38bdf8; box-shadow: inset 2px 0 0 #38bdf8; }
  .roi-meta { font-family: ui-monospace, SFMono-Regular, Menlo, monospace; font-size: 11px; color: #94a3b8; }
  .color-in { width: 24px; height: 20px; padding: 0; border: 1px solid #475569; border-radius: 3px; background: transparent; cursor: pointer; }
  .del-btn { background: transparent; color: #94a3b8; border: 1px solid #475569; border-radius: 4px; padding: 1px 6px; cursor: pointer; font-size: 11px; }
  .del-btn:hover { background: #be123c; color: #fff; border-color: #fb7185; }
  .snap-panel { background: #131c2e; border: 1px solid #0ea5e9; border-radius: 7px; padding: 8px;
                display: none; flex-direction: column; gap: 7px; }
  .snap-panel.vis { display: flex; }
  .snap-diag { font-family: ui-monospace, SFMono-Regular, Menlo, monospace; font-size: 11px;
               padding: 4px 7px; border-radius: 5px; background: #0f172a; border: 1px solid #334155; color: #94a3b8; }
  .snap-diag.ok { border-color: #10b981; color: #34d399; }
  .snap-diag.err { border-color: #f43f5e; color: #fb7185; }
  .snap-diag.busy { border-color: #f59e0b; color: #fbbf24; }
  .snap-rcall { font-family: ui-monospace, SFMono-Regular, Menlo, monospace; font-size: 10.5px; color: #7dd3fc;
                background: #020617; border: 1px solid #334155; border-radius: 5px; padding: 5px 6px;
                word-break: break-all; max-height: 62px; overflow-y: auto; user-select: text; }
  .adv-box { border-top: 1px solid #24324a; padding-top: 6px; display: flex; flex-direction: column; gap: 5px; }
  .adv-hdr { display: flex; justify-content: space-between; align-items: center; cursor: pointer; color: #93c5fd; font-size: 11px; font-weight: 600; }
  .adv-grid { display: none; flex-direction: column; gap: 5px; max-height: 200px; overflow-y: auto; padding-right: 2px; }
  .adv-grid.open { display: flex; }
  .adv-row { display: flex; align-items: center; justify-content: space-between; gap: 5px; font-size: 11px; }
  .adv-row.mod label, .adv-row.mod span { color: #fbbf24; font-weight: 600; }
  .toast-msg { position: fixed; bottom: 14px; right: 14px; background: #10b981; color: #052e16; font-weight: 700;
               padding: 6px 12px; border-radius: 6px; font-size: 12px; opacity: 0; pointer-events: none; transition: opacity 0.18s; z-index: 99; }
  .toast-msg.show { opacity: 1; }
  .done-mask { position: fixed; inset: 0; background: rgba(2,6,23,0.88); display: none;
               align-items: center; justify-content: center; z-index: 999; }
  .done-mask.show { display: flex; }
  .done-box { background: #1e293b; border: 1px solid #34d399; border-radius: 10px; padding: 20px 28px;
              text-align: center; max-width: 420px; }
  .done-box.cancel { border-color: #f87171; }
  .done-title { font-size: 16px; font-weight: 700; margin-bottom: 6px; }
  .done-sub { font-size: 12px; color: #94a3b8; }
  ', .fia_display_window_css(), '
</style>
</head>
<body>
<div class="bar bar-top">
  <div class="bar-group">
    <span id="ctxBadge" class="ctx-badge"></span>
    <span id="promptTxt" class="prompt-txt"></span>
  </div>
  <div class="bar-group">
    <button id="btnCancel" class="btn btn-cancel" title="Cancel (Esc)">Cancel (Esc)</button>
    <button id="btnSave" class="btn btn-save" disabled title="Save ROI and continue workflow (Enter)">&#10003; Save ROI (Enter)</button>
  </div>
</div>
<div class="bar">
  <div id="toolBar" class="bar-group"></div>
  <div style="flex:1;"></div>
  <div class="bar-group">
    <button id="btnRedefine" class="btn" style="display:none;" title="Click/drag a brand-new guess for this snapped ROI (keeps tuned snap parameters)">Redefine Guess</button>
    <button id="btnUndo" class="btn" disabled title="Undo last click or edit (Cmd+Z)">Undo</button>
    <button id="btnRedo" class="btn" disabled title="Redo (Cmd+Shift+Z)">Redo</button>
    <button id="btnFinishPoly" class="btn" style="display:none;" title="Close/finish active polyline or polygon">Finish Shape</button>
    <button id="btnClear" class="btn" title="Clear all ROIs">Clear</button>
  </div>
</div>

<div class="main">
  <div class="canvas-col">
    <div id="imgSubBar" class="bar" style="background:#0f172a; padding:4px 8px; display:none;"></div>
    <div id="canvasWrap" class="canvas-wrap">
      <canvas id="roiCanvas"></canvas>
      <div id="hintBar" class="hint-bar"></div>
      <div id="hud" class="hud">(x, y)</div>
    </div>
  </div>
  <div class="side">
    <div id="snapPanel" class="snap-panel">
      <div class="row-ctrl">
        <span class="sec-title" style="color:#38bdf8;">Snap Parameters</span>
        <button id="btnCopyRCall" class="btn" style="padding:2px 7px; font-size:11px;" disabled title="Copy exact fia_snap_*() R call to clipboard">Copy R Call</button>
      </div>
      <div id="snapControls" style="display:flex; flex-direction:column; gap:6px;"></div>
      <div id="snapDiag" class="snap-diag">Click on image to place initial guess</div>
      <div id="snapRCall" class="snap-rcall" style="display:none;"></div>
      <div class="row-ctrl" style="gap:5px;">
        <button id="btnRedefineSide" class="btn" style="flex:1; font-size:11px; padding:3px 6px;" disabled>Redefine Guess</button>
        <button id="btnToManual" class="btn" style="flex:1; font-size:11px; padding:3px 6px;" disabled title="Convert snapped ROI into manually editable handles">Edit Vertices</button>
      </div>
      <div class="adv-box">
        <div id="advToggle" class="adv-hdr">
          <span id="advTitle">&#9656; Advanced opts&lt;json&gt;</span>
          <button id="btnResetOpts" class="btn" style="padding:1px 5px; font-size:10px; display:none;">Reset</button>
        </div>
        <div id="advGrid" class="adv-grid"></div>
      </div>
    </div>

    <div class="sec-title">ROIs</div>
    <div id="roiList" style="display:flex; flex-direction:column; gap:6px;"></div>
    ', .fia_display_window_html(include_zoom = TRUE), '
    <div id="guideSec" style="display:none; flex-direction:column; gap:5px;">
      <div class="sec-title">Guide Overlays</div>
      <div id="guideList" style="display:flex; flex-direction:column; gap:4px;"></div>
    </div>
  </div>
</div>

<div id="toastMsg" class="toast-msg">Copied!</div>
<div id="doneMask" class="done-mask">
  <div id="doneBox" class="done-box">
    <div id="doneTitle" class="done-title"></div>
    <div id="doneSub" class="done-sub"></div>
  </div>
</div>

<script>
const CFG = ', data_json, ';
', .fia_display_window_js(), '
const PALETTE = ["#22c55e", "#facc15", "#38bdf8", "#f472b6", "#fb923c", "#a78bfa", "#ef4444"];
const TOOL_LABELS = {
  polygon: "Polygon", point: "Point", line: "Line", polyline: "Polyline",
  quad: "Quad (4 pts)", rect: "Rect", circle: "Circle", ellipse: "Ellipse",
  "snap.blob": "Snap Blob", "snap.circle": "Snap Circle",
  "snap.edge": "Snap Edge", "snap.corridor": "Snap Corridor", "snap.quad": "Snap Quad"
};
const TOOL_HINTS = {
  point: "Click to place point. Drag handle to move.",
  line: "Click P1 then P2 (or drag). Drag endpoints or midpoint to adjust.",
  polyline: "Click vertices; double-click or Enter to finish. Drag handles or + midpoints.",
  polygon: "Click vertices; click start point, double-click, or Enter to close. Drag handles to refine.",
  quad: "Click 4 corners in order: 1:TL, 2:TR, 3:BL, 4:BR. Drag any corner handle to adjust.",
  rect: "Click and drag to draw rectangle. Drag corners to resize or interior to move.",
  circle: "Click center and drag to set radius. Drag center or rim handle to adjust.",
  ellipse: "Click center and drag to set axes. Drag axis handles or outer rotate handle.",
  "snap.blob": "Snap Blob: click/drag guess -> snaps live in C++! Drag cyan guess handle or tweak knobs to refine.",
  "snap.circle": "Snap Circle: click center (outward) or drag initial circle -> snaps exact circle live!",
  "snap.edge": "Snap Edge: click P1 then P2 (or drag) -> snaps straight edge along normal arrow!",
  "snap.corridor": "Snap Corridor: click P1 then P2 centerline -> snaps opposing walls + centerline live!",
  "snap.quad": "Snap Quad: drag initial box -> snaps 4 sides live! Drag corners or tweak constraint/knobs."
};

function deepClone(obj) { return JSON.parse(JSON.stringify(obj)); }
function isSnapTool(t) { return typeof t === "string" && t.startsWith("snap."); }

const SNAP_DEFS = Object.assign({
  channel: (CFG.channels && CFG.channels[0]) || "m",
  polarity: "start_any", outward: true, max_radius: 150, handle_spacing: 12, grad_sigma: 1.1,
  search_dir: 1, max_offset: 25, max_angle_deg: 10, parallel: false, nearest_edge: true,
  constraint: "free_quad", span_frac: 0.72, blob_init: "seed", opts: {}
}, CFG.snap_defaults || {});

const st = {
  imgIdx: 0,
  zoom: 1, panX: 0, panY: 0, needsFit: true,
  vmin: 0, vmax: 255, dataMin: 0, dataMax: 255, gamma: 1.0, cmap: "gray",
  offscreen: document.createElement("canvas"),
  tool: (CFG.types && CFG.types[0]) || "polygon",
  rois: [],
  selectedIdx: -1,
  draft: null,
  redefineIdx: -1,
  cursorImg: null,
  drag: null,
  spaceDown: false,
  panning: false,
  panLast: { x: 0, y: 0 },
  history: [],
  histPos: -1,
  guideVis: {},
  submitted: false,
  snapParams: deepClone(SNAP_DEFS),
  advOpen: false,
  snapTimer: null,
  snapSeq: 0
};

function showToast(msg) {
  const t = document.getElementById("toastMsg");
  if (!t) return;
  t.textContent = msg || "Copied!";
  t.classList.add("show");
  setTimeout(() => t.classList.remove("show"), 1400);
}
function copyClip(txt, msg) {
  if (navigator.clipboard && navigator.clipboard.writeText) {
    navigator.clipboard.writeText(txt).then(() => showToast(msg)).catch(() => fallbackCopy(txt, msg));
  } else fallbackCopy(txt, msg);
}
function fallbackCopy(txt, msg) {
  const ta = document.createElement("textarea"); ta.value = txt;
  ta.style.position = "fixed"; ta.style.left = "-9999px";
  document.body.appendChild(ta); ta.select();
  try { document.execCommand("copy"); showToast(msg); } catch (e) {}
  document.body.removeChild(ta);
}

function activeSnapModeForTool(tool, params) {
  if (tool === "snap.blob") return "blob_" + (params.blob_init || "seed");
  if (tool === "snap.circle") return "circle";
  if (tool === "snap.edge") return "edge";
  if (tool === "snap.corridor") return "corridor";
  if (tool === "snap.quad") return "quad";
  return null;
}
function toolForSnapMode(mode) {
  if (!mode) return null;
  if (mode.startsWith("blob_")) return "snap.blob";
  if (mode === "circle") return "snap.circle";
  if (mode === "edge") return "snap.edge";
  if (mode === "corridor") return "snap.corridor";
  if (mode === "quad") return "snap.quad";
  return null;
}
function guessGestureForTool(tool, params) {
  if (tool === "snap.blob") {
    const bi = params.blob_init || "seed";
    if (bi === "seed") return "point";
    if (bi === "circle") return "circle";
    if (bi === "box") return "rect";
    return "polygon";
  }
  if (tool === "snap.circle") return "circle_or_point";
  if (tool === "snap.edge" || tool === "snap.corridor") return "line";
  if (tool === "snap.quad") return "rect";
  return tool;
}
function optsGroupForTool(tool) {
  if (tool === "snap.blob" || tool === "snap.circle") return "blob";
  return "edge";
}

function normalizeLoadedRoi(r, idx) {
  const pts = (r.points || []).map(p => ({ x: Number(p.x ?? p[0] ?? 0), y: Number(p.y ?? p[1] ?? 0) }));
  return {
    id: r.id || (idx + 1),
    kind: r.kind || "polygon",
    label: r.label || (CFG.multi ? (CFG.name + "_" + (idx + 1)) : CFG.name),
    role: r.role || (r.kind === "quad" ? "quad" : ""),
    color: r.color || PALETTE[idx % PALETTE.length],
    dashed: !!r.dashed,
    x: Number(r.x || 0), y: Number(r.y || 0),
    width: Number(r.width || 0), height: Number(r.height || 0),
    rx: Number(r.rx || 0), ry: Number(r.ry || 0),
    angle_deg: Number(r.angle_deg || 0),
    points: pts,
    snap: r.snap ? deepClone(r.snap) : null
  };
}

function snapshotState() {
  return deepClone({ rois: st.rois, selectedIdx: st.selectedIdx, draft: st.draft });
}
function pushHistory() {
  const snap = snapshotState();
  st.history = st.history.slice(0, st.histPos + 1);
  st.history.push(snap);
  if (st.history.length > 80) st.history.shift();
  st.histPos = st.history.length - 1;
  updateButtons();
}
function undo() {
  if (st.histPos <= 0) return;
  st.histPos -= 1;
  const snap = deepClone(st.history[st.histPos]);
  st.rois = snap.rois; st.selectedIdx = snap.selectedIdx; st.draft = snap.draft;
  st.redefineIdx = -1;
  syncSnapPanelFromSelection(); renderRoiList(); updateButtons(); drawCanvas();
}
function redo() {
  if (st.histPos >= st.history.length - 1) return;
  st.histPos += 1;
  const snap = deepClone(st.history[st.histPos]);
  st.rois = snap.rois; st.selectedIdx = snap.selectedIdx; st.draft = snap.draft;
  st.redefineIdx = -1;
  syncSnapPanelFromSelection(); renderRoiList(); updateButtons(); drawCanvas();
}

function isValidRoi(r) {
  if (!r) return false;
  if (r.snap && r.snap.metrics && r.snap.metrics.valid === false) return false;
  if (r.kind === "point") return Number.isFinite(r.x) && Number.isFinite(r.y);
  if (r.kind === "line") return r.points && r.points.length === 2;
  if (r.kind === "polyline") return r.points && r.points.length >= 2;
  if (r.kind === "polygon") return r.points && r.points.length >= 3;
  if (r.kind === "quad") return r.points && r.points.length === 4;
  if (r.kind === "rect") return r.width > 0.5 && r.height > 0.5;
  if (r.kind === "circle") return r.rx > 0.5;
  if (r.kind === "ellipse") return r.rx > 0.5 && r.ry > 0.5;
  return false;
}

function activeEntry() { return CFG.images[st.imgIdx] || CFG.images[0]; }
function screenToImg(clientX, clientY) {
  const rect = document.getElementById("canvasWrap").getBoundingClientRect();
  const sx = clientX - rect.left, sy = clientY - rect.top;
  return { x: (sx - st.panX) / st.zoom - 0.5, y: (sy - st.panY) / st.zoom - 0.5, sx, sy };
}
function imgToScreen(ix, iy) {
  return { x: (ix + 0.5) * st.zoom + st.panX, y: (iy + 0.5) * st.zoom + st.panY };
}

function updateImageOffscreen() {
  const entry = activeEntry();
  if (!entry) return;
  fiaRenderEntryToOffscreen(entry, st);
  drawCanvas();
}

function fitView() {
  const wrap = document.getElementById("canvasWrap");
  const entry = activeEntry();
  if (!entry) return;
  const cw = wrap.clientWidth, ch = wrap.clientHeight;
  if (cw < 32 || ch < 32) { st.needsFit = true; return; }
  const pad = 24;
  const zw = Math.max(10, cw - pad) / Math.max(1, entry.orig_width);
  const zh = Math.max(10, ch - pad) / Math.max(1, entry.orig_height);
  st.zoom = Math.max(0.05, Math.min(zw, zh));
  st.panX = (cw - entry.orig_width * st.zoom) / 2;
  st.panY = (ch - entry.orig_height * st.zoom) / 2;
  st.needsFit = false;
  drawCanvas();
}

// Handles: for snapped ROIs expose draggable GUESS handles; for manual ROIs expose ROI handles!
function getHandlesForShape(r, isGuess) {
  const hs = [];
  const prefix = isGuess ? "g_" : "";
  if (r.kind === "point") {
    hs.push({ type: prefix + "pt", x: r.x, y: r.y, isGuess });
  } else if (r.kind === "line" && r.points && r.points.length === 2) {
    hs.push({ type: prefix + "v", idx: 0, x: r.points[0].x, y: r.points[0].y, isGuess });
    hs.push({ type: prefix + "v", idx: 1, x: r.points[1].x, y: r.points[1].y, isGuess });
    hs.push({ type: prefix + "move", x: (r.points[0].x + r.points[1].x) / 2, y: (r.points[0].y + r.points[1].y) / 2, ghost: true, isGuess });
  } else if (r.kind === "polyline" || r.kind === "polygon" || r.kind === "quad") {
    const pts = r.points || [];
    for (let i = 0; i < pts.length; i++) {
      const qtag = r.kind === "quad" ? (["1:TL","2:TR","3:BL","4:BR"][i] || String(i+1)) : "";
      hs.push({ type: prefix + "v", idx: i, x: pts[i].x, y: pts[i].y, tag: qtag, isGuess });
    }
    if (!isGuess && (r.kind === "polyline" || r.kind === "polygon")) {
      const nEdges = r.kind === "polygon" ? pts.length : Math.max(0, pts.length - 1);
      for (let i = 0; i < nEdges; i++) {
        const a = pts[i], b = pts[(i + 1) % pts.length];
        hs.push({ type: "mid", idx: i + 1, x: (a.x + b.x) / 2, y: (a.y + b.y) / 2, ghost: true });
      }
    }
  } else if (r.kind === "rect") {
    const x0 = r.x, y0 = r.y, x1 = r.x + r.width, y1 = r.y + r.height;
    hs.push({ type: prefix + "rc", idx: 0, x: x0, y: y0, isGuess });
    hs.push({ type: prefix + "rc", idx: 1, x: x1, y: y0, isGuess });
    hs.push({ type: prefix + "rc", idx: 2, x: x1, y: y1, isGuess });
    hs.push({ type: prefix + "rc", idx: 3, x: x0, y: y1, isGuess });
  } else if (r.kind === "circle") {
    hs.push({ type: prefix + "center", x: r.x, y: r.y, isGuess });
    if (r.rx > 1.5 || !isGuess) {
      hs.push({ type: prefix + "radius", x: r.x + Math.max(r.rx, 10), y: r.y, isGuess });
    }
  } else if (r.kind === "ellipse") {
    const rad = (r.angle_deg || 0) * Math.PI / 180;
    const ca = Math.cos(rad), sa = Math.sin(rad);
    hs.push({ type: "center", x: r.x, y: r.y });
    hs.push({ type: "rx", x: r.x + r.rx * ca, y: r.y + r.rx * sa });
    hs.push({ type: "ry", x: r.x - r.ry * sa, y: r.y + r.ry * ca });
    const rotD = r.rx + 18 / Math.max(0.25, st.zoom);
    hs.push({ type: "rot", x: r.x + rotD * ca, y: r.y + rotD * sa, rotHandle: true });
  }
  return hs;
}

function getHandlesForRoi(r) {
  if (r.snap && r.snap.guess) return getHandlesForShape(r.snap.guess, true);
  return getHandlesForShape(r, false);
}

function pointInPolygon(px, py, pts) {
  let inside = false;
  for (let i = 0, j = pts.length - 1; i < pts.length; j = i++) {
    const xi = pts[i].x, yi = pts[i].y, xj = pts[j].x, yj = pts[j].y;
    const hit = ((yi > py) !== (yj > py)) && (px < (xj - xi) * (py - yi) / ((yj - yi) || 1e-9) + xi);
    if (hit) inside = !inside;
  }
  return inside;
}

function hitTestInterior(r, ix, iy) {
  if (r.kind === "rect") return ix >= r.x && ix <= r.x + r.width && iy >= r.y && iy <= r.y + r.height;
  if (r.kind === "circle") return Math.hypot(ix - r.x, iy - r.y) <= r.rx;
  if (r.kind === "ellipse") {
    const rad = -(r.angle_deg || 0) * Math.PI / 180;
    const dx = ix - r.x, dy = iy - r.y;
    const lx = dx * Math.cos(rad) - dy * Math.sin(rad);
    const ly = dx * Math.sin(rad) + dy * Math.cos(rad);
    return (lx * lx) / Math.max(1, r.rx * r.rx) + (ly * ly) / Math.max(1, r.ry * r.ry) <= 1.0;
  }
  if ((r.kind === "polygon" || r.kind === "quad") && r.points && r.points.length >= 3) {
    return pointInPolygon(ix, iy, r.points);
  }
  return false;
}

function hitTestHandle(sx, sy) {
  const hitR = 9;
  const order = [];
  if (st.selectedIdx >= 0 && st.selectedIdx < st.rois.length) order.push(st.selectedIdx);
  for (let i = st.rois.length - 1; i >= 0; i--) if (i !== st.selectedIdx) order.push(i);
  for (const ri of order) {
    const hs = getHandlesForRoi(st.rois[ri]);
    for (const pass of [false, true]) {
      for (const h of hs) {
        if (!!h.ghost !== pass) continue;
        const p = imgToScreen(h.x, h.y);
        if (Math.hypot(p.x - sx, p.y - sy) <= hitR) return { roiIdx: ri, handle: h };
      }
    }
  }
  return null;
}

function drawSnapGuessAndGuides(ctx, snap) {
  if (!snap || !snap.guess) return;
  const g = snap.guess;
  const prm = snap.params || {};
  const mode = snap.mode || "";
  ctx.save();
  ctx.strokeStyle = "#38bdf8";
  ctx.fillStyle = "#38bdf8";
  ctx.lineWidth = 1.5 / st.zoom;
  ctx.setLineDash([5 / st.zoom, 4 / st.zoom]);

  if (g.kind === "point") {
    if (mode === "blob_seed" && prm.max_radius > 0) {
      ctx.save(); ctx.globalAlpha = 0.32;
      ctx.beginPath(); ctx.arc(g.x, g.y, prm.max_radius, 0, Math.PI * 2); ctx.stroke();
      ctx.restore();
    }
    ctx.setLineDash([]);
    const r = 4.5 / st.zoom;
    ctx.beginPath(); ctx.moveTo(g.x - r*1.7, g.y); ctx.lineTo(g.x + r*1.7, g.y);
    ctx.moveTo(g.x, g.y - r*1.7); ctx.lineTo(g.x, g.y + r*1.7); ctx.stroke();
  } else if (g.kind === "circle") {
    if (g.rx > 1.5) {
      ctx.beginPath(); ctx.arc(g.x, g.y, g.rx, 0, Math.PI * 2); ctx.stroke();
    }
    if (mode === "circle" && prm.outward !== false && prm.max_radius > 0) {
      ctx.save(); ctx.globalAlpha = 0.28;
      ctx.beginPath(); ctx.arc(g.x, g.y, prm.max_radius, 0, Math.PI * 2); ctx.stroke();
      ctx.restore();
    }
  } else if (g.kind === "rect") {
    ctx.strokeRect(g.x, g.y, g.width, g.height);
  } else if (g.kind === "polygon" && g.points && g.points.length >= 2) {
    ctx.beginPath(); ctx.moveTo(g.points[0].x, g.points[0].y);
    for (let i = 1; i < g.points.length; i++) ctx.lineTo(g.points[i].x, g.points[i].y);
    ctx.closePath(); ctx.stroke();
  } else if (g.kind === "line" && g.points && g.points.length === 2) {
    const p0 = g.points[0], p1 = g.points[1];
    ctx.beginPath(); ctx.moveTo(p0.x, p0.y); ctx.lineTo(p1.x, p1.y); ctx.stroke();
    const dx = p1.x - p0.x, dy = p1.y - p0.y;
    const L = Math.hypot(dx, dy);
    if (L > 1) {
      // Right-hand normal in image coords (0,0 top-left): nx = -dy/L, ny = dx/L
      const nx = -dy / L, ny = dx / L;
      const off = Number(prm.max_offset || 25);
      if (mode === "edge") {
        const dir = Number(prm.search_dir || 1) < 0 ? -1 : 1;
        const mx = (p0.x + p1.x) / 2, my = (p0.y + p1.y) / 2;
        const tx = mx + nx * dir * off, ty = my + ny * dir * off;
        ctx.save(); ctx.setLineDash([]); ctx.strokeStyle = "#facc15"; ctx.lineWidth = 1.6 / st.zoom;
        ctx.beginPath(); ctx.moveTo(mx, my); ctx.lineTo(tx, ty); ctx.stroke();
        const ah = 6 / st.zoom;
        const ang = Math.atan2(ty - my, tx - mx);
        ctx.beginPath();
        ctx.moveTo(tx, ty); ctx.lineTo(tx - ah * Math.cos(ang - 0.5), ty - ah * Math.sin(ang - 0.5));
        ctx.moveTo(tx, ty); ctx.lineTo(tx - ah * Math.cos(ang + 0.5), ty - ah * Math.sin(ang + 0.5));
        ctx.stroke(); ctx.restore();
      } else if (mode === "corridor") {
        ctx.save(); ctx.globalAlpha = 0.35;
        for (const sgn of [-1, 1]) {
          ctx.beginPath();
          ctx.moveTo(p0.x + nx * sgn * off, p0.y + ny * sgn * off);
          ctx.lineTo(p1.x + nx * sgn * off, p1.y + ny * sgn * off);
          ctx.stroke();
        }
        ctx.restore();
      }
    }
  }
  ctx.restore();
}

function drawOneRoi(ctx, r, isSelected, isDraft) {
  const isInvalidSnap = !!(r.snap && r.snap.metrics && r.snap.metrics.valid === false);
  const col = r.color || "#22c55e";
  ctx.save();

  if (!isInvalidSnap) {
    ctx.strokeStyle = col;
    ctx.fillStyle = col;
    ctx.lineWidth = (isSelected ? 2.4 : 1.7) / st.zoom;
    if (isDraft || r.dashed) ctx.setLineDash([6 / st.zoom, 4 / st.zoom]);

    if (r.kind === "point") {
      const rad = 5 / st.zoom;
      ctx.beginPath(); ctx.arc(r.x, r.y, rad, 0, Math.PI * 2); ctx.fill();
      ctx.beginPath(); ctx.moveTo(r.x - rad*1.6, r.y); ctx.lineTo(r.x + rad*1.6, r.y);
      ctx.moveTo(r.x, r.y - rad*1.6); ctx.lineTo(r.x, r.y + rad*1.6); ctx.stroke();
    } else if (r.kind === "line" && r.points && r.points.length >= 2) {
      ctx.beginPath(); ctx.moveTo(r.points[0].x, r.points[0].y); ctx.lineTo(r.points[1].x, r.points[1].y); ctx.stroke();
    } else if (r.kind === "polyline" || r.kind === "polygon" || r.kind === "quad") {
      const pts = r.points || [];
      if (pts.length >= 1) {
        ctx.beginPath();
        if (r.kind === "quad" && pts.length === 4 && !isDraft) {
          const ord = [0, 1, 3, 2];
          ctx.moveTo(pts[ord[0]].x, pts[ord[0]].y);
          for (let k = 1; k < 4; k++) ctx.lineTo(pts[ord[k]].x, pts[ord[k]].y);
          ctx.closePath();
        } else {
          ctx.moveTo(pts[0].x, pts[0].y);
          for (let i = 1; i < pts.length; i++) ctx.lineTo(pts[i].x, pts[i].y);
          if (isDraft && st.cursorImg) ctx.lineTo(st.cursorImg.x, st.cursorImg.y);
          if (!isDraft && (r.kind === "polygon" || r.kind === "quad")) ctx.closePath();
        }
        if (!isDraft && (r.kind === "polygon" || r.kind === "quad")) {
          ctx.save(); ctx.globalAlpha = 0.16; ctx.fill(); ctx.restore();
        }
        ctx.stroke();
      }
    } else if (r.kind === "rect") {
      ctx.save(); ctx.globalAlpha = 0.14; ctx.fillRect(r.x, r.y, r.width, r.height); ctx.restore();
      ctx.strokeRect(r.x, r.y, r.width, r.height);
    } else if (r.kind === "circle") {
      ctx.beginPath(); ctx.arc(r.x, r.y, r.rx, 0, Math.PI * 2);
      ctx.save(); ctx.globalAlpha = 0.14; ctx.fill(); ctx.restore();
      ctx.stroke();
    } else if (r.kind === "ellipse") {
      ctx.beginPath();
      ctx.ellipse(r.x, r.y, Math.max(0.5, r.rx), Math.max(0.5, r.ry), (r.angle_deg || 0) * Math.PI / 180, 0, Math.PI * 2);
      ctx.save(); ctx.globalAlpha = 0.14; ctx.fill(); ctx.restore();
      ctx.stroke();
    }

    // Extra visual lines from C++ snap (e.g., corridor yellow dashed centerline)
    if (r.snap && r.snap.extras && r.snap.extras.length > 0) {
      for (const ex of r.snap.extras) {
        if (ex.kind === "line" && ex.points && ex.points.length === 2) {
          ctx.save();
          ctx.strokeStyle = ex.color || "#facc15";
          ctx.lineWidth = 1.8 / st.zoom;
          if (ex.dashed) ctx.setLineDash([6 / st.zoom, 4 / st.zoom]);
          ctx.beginPath();
          ctx.moveTo(ex.points[0].x, ex.points[0].y);
          ctx.lineTo(ex.points[1].x, ex.points[1].y);
          ctx.stroke();
          ctx.restore();
        }
      }
    }
  }

  // Draw snap guess & guides when selected
  if (!isDraft && isSelected && r.snap) {
    drawSnapGuessAndGuides(ctx, r.snap);
  }

  // Draw draggable handles
  if (!isDraft && isSelected) {
    ctx.setLineDash([]);
    const hs = getHandlesForRoi(r);
    for (const h of hs) {
      if (h.rotHandle) {
        ctx.save();
        ctx.strokeStyle = "#facc15"; ctx.lineWidth = 1.2 / st.zoom;
        ctx.beginPath(); ctx.moveTo(r.x, r.y); ctx.lineTo(h.x, h.y); ctx.stroke();
        ctx.beginPath(); ctx.arc(h.x, h.y, 4.5 / st.zoom, 0, Math.PI * 2);
        ctx.fillStyle = "#facc15"; ctx.fill();
        ctx.strokeStyle = "#020617"; ctx.stroke();
        ctx.restore();
        continue;
      }
      const rad = (h.ghost ? 3.5 : 4.8) / st.zoom;
      ctx.beginPath(); ctx.arc(h.x, h.y, rad, 0, Math.PI * 2);
      ctx.fillStyle = h.isGuess ? "#38bdf8" : (h.ghost ? "rgba(56,189,248,0.55)" : "#ffffff");
      ctx.fill();
      ctx.strokeStyle = "#020617";
      ctx.lineWidth = 1.4 / st.zoom;
      ctx.stroke();
      if (h.tag) {
        const fpx = Math.max(9, 11 / st.zoom);
        ctx.font = "700 " + fpx + "px ui-monospace, Menlo, monospace";
        ctx.fillStyle = "#facc15";
        ctx.strokeStyle = "rgba(2,6,23,0.9)";
        ctx.lineWidth = 2.5 / st.zoom;
        ctx.strokeText(h.tag, h.x + 7 / st.zoom, h.y - 6 / st.zoom);
        ctx.fillText(h.tag, h.x + 7 / st.zoom, h.y - 6 / st.zoom);
      }
    }
  } else if (isDraft && r.points) {
    ctx.setLineDash([]);
    for (let i = 0; i < r.points.length; i++) {
      const p = r.points[i];
      ctx.beginPath(); ctx.arc(p.x, p.y, (i === 0 ? 5.5 : 4.2) / st.zoom, 0, Math.PI * 2);
      ctx.fillStyle = i === 0 ? "#facc15" : "#38bdf8";
      ctx.fill();
      ctx.strokeStyle = "#020617"; ctx.lineWidth = 1.4 / st.zoom; ctx.stroke();
    }
  }
  ctx.restore();
}

function drawCanvas() {
  const wrap = document.getElementById("canvasWrap");
  const canvas = document.getElementById("roiCanvas");
  const entry = activeEntry();
  if (!entry) return;
  const cw = wrap.clientWidth, ch = wrap.clientHeight;
  if (cw < 32 || ch < 32) { st.needsFit = true; return; }
  if (st.needsFit) { fitView(); return; }
  canvas.width = cw; canvas.height = ch;
  const ctx = canvas.getContext("2d");
  ctx.imageSmoothingEnabled = false;
  ctx.clearRect(0, 0, cw, ch);

  ctx.save();
  ctx.translate(st.panX, st.panY);
  ctx.scale(st.zoom, st.zoom);
  ctx.drawImage(st.offscreen, 0, 0, entry.orig_width, entry.orig_height);

  ctx.save();
  ctx.translate(0.5, 0.5);

  for (const ov of (CFG.overlays || [])) {
    if (st.guideVis[ov.name] === false) continue;
    for (const p of ov.primitives) {
      ctx.save();
      ctx.strokeStyle = p.color || "#94a3b8"; ctx.fillStyle = p.color || "#94a3b8";
      ctx.globalAlpha = 0.6; ctx.lineWidth = 1.3 / st.zoom;
      if (p.dashed) ctx.setLineDash([5 / st.zoom, 4 / st.zoom]);
      if (p.kind === "rect") ctx.strokeRect(p.x, p.y, p.width, p.height);
      else if (p.kind === "circle") { ctx.beginPath(); ctx.arc(p.x, p.y, p.rx, 0, Math.PI * 2); ctx.stroke(); }
      else if (p.kind === "point") { ctx.beginPath(); ctx.arc(p.x, p.y, 3 / st.zoom, 0, Math.PI * 2); ctx.fill(); }
      else if (p.coords && p.coords.length >= 2) {
        ctx.beginPath(); ctx.moveTo(p.coords[0][0], p.coords[0][1]);
        for (let i = 1; i < p.coords.length; i++) ctx.lineTo(p.coords[i][0], p.coords[i][1]);
        if (p.kind === "polygon") ctx.closePath();
        ctx.stroke();
      }
      ctx.restore();
    }
  }

  st.rois.forEach((r, idx) => drawOneRoi(ctx, r, idx === st.selectedIdx, false));
  if (st.draft) drawOneRoi(ctx, st.draft, true, true);

  ctx.restore();
  ctx.restore();
}

// ============================================================================
// Live C++ Snap Execution (`/api/snap`) & Dynamic Snap Parameter Sidebar
// ============================================================================

function formatMetrics(m, ms) {
  if (!m) return "";
  if (!m.valid) return "No valid boundary found (" + ms + " ms) -- drag guess or adjust polarity/range";
  const parts = [];
  if (m.area !== undefined) parts.push("area=" + m.area);
  if (m.circularity !== undefined) parts.push("circ=" + m.circularity);
  if (m.radius !== undefined) parts.push("r=" + m.radius + "px");
  if (m.rmse !== undefined) parts.push("rmse=" + m.rmse);
  if (m.inliers !== undefined) parts.push("inliers=" + m.inliers + "%");
  if (m.width !== undefined && m.length === undefined) parts.push("width=" + m.width + "px");
  if (m.length !== undefined) parts.push(m.length + "x" + m.width + "px");
  if (m.offset !== undefined) parts.push("off=" + m.offset + "px");
  if (m.angle_deg !== undefined) parts.push("ang=" + m.angle_deg + "deg");
  return "Valid | " + parts.join(", ") + " (" + ms + " ms)";
}

function getSelectedSnappedRoi() {
  if (st.selectedIdx >= 0 && st.selectedIdx < st.rois.length && st.rois[st.selectedIdx].snap) {
    return st.rois[st.selectedIdx];
  }
  return null;
}

async function runLiveSnap(targetIdx, mode, guessObj, commitHistory = true) {
  const mySeq = ++st.snapSeq;
  const diag = document.getElementById("snapDiag");
  if (diag) { diag.className = "snap-diag busy"; diag.textContent = "Snapping in C++..."; }
  const body = {
    mode,
    channel: st.snapParams.channel,
    guess: guessObj,
    params: st.snapParams,
    opts: st.snapParams.opts || {}
  };
  let res;
  try {
    const resp = await fetch("/api/snap", {
      method: "POST",
      headers: { "Content-Type": "application/json", "X-FIA-Token": CFG.token },
      body: JSON.stringify(body)
    });
    res = await resp.json();
  } catch (err) {
    if (mySeq !== st.snapSeq) return;
    if (diag) { diag.className = "snap-diag err"; diag.textContent = "Snap request failed: " + String(err); }
    return;
  }
  if (mySeq !== st.snapSeq) return;
  if (!res || !res.ok) {
    if (diag) { diag.className = "snap-diag err"; diag.textContent = (res && res.error) ? res.error : "Snap failed"; }
    return;
  }

  let roiObj;
  const existing = (targetIdx >= 0 && targetIdx < st.rois.length) ? st.rois[targetIdx] : null;
  const baseId = existing ? existing.id : (st.rois.length + 1);
  const baseLbl = existing ? existing.label : (CFG.multi ? (CFG.name + "_" + baseId) : CFG.name);
  const baseCol = existing ? existing.color : PALETTE[(baseId - 1) % PALETTE.length];

  if (res.valid && res.roi) {
    roiObj = normalizeLoadedRoi(Object.assign({ id: baseId, label: baseLbl, color: baseCol }, res.roi, { snap: res.snap }), baseId - 1);
  } else {
    // Keep guess visible with invalid flag so user can immediately tweak polarity/range/handle!
    roiObj = normalizeLoadedRoi(Object.assign({ id: baseId, label: baseLbl, color: "#fb7185" }, guessObj, { snap: res.snap }), baseId - 1);
  }

  if (existing) {
    st.rois[targetIdx] = roiObj;
    st.selectedIdx = targetIdx;
  } else if (!CFG.multi) {
    st.rois = [roiObj];
    st.selectedIdx = 0;
  } else {
    st.rois.push(roiObj);
    st.selectedIdx = st.rois.length - 1;
  }
  st.redefineIdx = -1;
  if (commitHistory) pushHistory();
  renderSnapStatus();
  renderRoiList();
  updateButtons();
  drawCanvas();
}

function scheduleResnapSelected(commitHistory = false) {
  const sr = getSelectedSnappedRoi();
  if (!sr || !sr.snap || !sr.snap.guess) return;
  const idx = st.selectedIdx;
  const mode = sr.snap.mode;
  const guess = deepClone(sr.snap.guess);
  if (st.snapTimer) clearTimeout(st.snapTimer);
  st.snapTimer = setTimeout(() => {
    st.snapTimer = null;
    runLiveSnap(idx, mode, guess, commitHistory);
  }, 40);
}

function renderSnapStatus() {
  const sr = getSelectedSnappedRoi();
  const diag = document.getElementById("snapDiag");
  const rcEl = document.getElementById("snapRCall");
  const btnCopy = document.getElementById("btnCopyRCall");
  const btnRedef = document.getElementById("btnRedefine");
  const btnRedefS = document.getElementById("btnRedefineSide");
  const btnMan = document.getElementById("btnToManual");

  if (sr && sr.snap) {
    const ok = !!(sr.snap.metrics && sr.snap.metrics.valid);
    diag.className = "snap-diag " + (ok ? "ok" : "err");
    diag.textContent = formatMetrics(sr.snap.metrics, sr.snap.elapsed_ms || "");
    if (sr.snap.r_call) {
      rcEl.style.display = "block";
      rcEl.textContent = sr.snap.r_call;
      btnCopy.disabled = false;
    }
    btnRedef.style.display = "inline-block";
    btnRedefS.disabled = false;
    btnMan.disabled = !ok;
  } else {
    diag.className = "snap-diag";
    diag.textContent = st.redefineIdx >= 0 ? "Click/drag new guess on image..." : "Click/drag on image to snap";
    rcEl.style.display = "none";
    btnCopy.disabled = true;
    btnRedef.style.display = "none";
    btnRedefS.disabled = true;
    btnMan.disabled = true;
  }
}

function renderAdvOptsDrawer(tool) {
  const grp = optsGroupForTool(tool);
  const schemas = (CFG.snap_opts_schemas && CFG.snap_opts_schemas[grp]) || [];
  const grid = document.getElementById("advGrid");
  const title = document.getElementById("advTitle");
  const rstBtn = document.getElementById("btnResetOpts");
  const curOpts = st.snapParams.opts || {};
  const nMod = Object.keys(curOpts).length;
  title.innerHTML = (st.advOpen ? "&#9662;" : "&#9656;") + " Advanced opts&lt;json&gt;" + (nMod > 0 ? (" (" + nMod + " mod)") : "");
  rstBtn.style.display = nMod > 0 ? "inline-block" : "none";
  grid.classList.toggle("open", st.advOpen);
  grid.innerHTML = "";
  if (!st.advOpen) return;

  for (const f of schemas) {
    const isMod = Object.prototype.hasOwnProperty.call(curOpts, f.name);
    const val = isMod ? curOpts[f.name] : f.default;
    const row = document.createElement("div");
    row.className = "adv-row" + (isMod ? " mod" : "");
    row.title = f.doc || f.name;
    const lbl = document.createElement("span");
    lbl.textContent = f.name;
    row.appendChild(lbl);

    const onChangeVal = nv => {
      if (!st.snapParams.opts) st.snapParams.opts = {};
      const same = (f.kind === "lgl") ? (Boolean(nv) === Boolean(f.default)) :
                   (f.kind === "enum") ? (String(nv) === String(f.default)) :
                   (Math.abs(Number(nv) - Number(f.default)) < 1e-9);
      if (same) delete st.snapParams.opts[f.name];
      else st.snapParams.opts[f.name] = nv;
      renderAdvOptsDrawer(tool);
      scheduleResnapSelected(true);
    };

    if (f.kind === "lgl") {
      const cb = document.createElement("input"); cb.type = "checkbox"; cb.checked = !!val;
      cb.onchange = () => onChangeVal(cb.checked);
      row.appendChild(cb);
    } else if (f.kind === "enum") {
      const sel = document.createElement("select"); sel.style.maxWidth = "130px";
      for (const ch of f.choices) {
        const o = document.createElement("option"); o.value = ch; o.textContent = ch;
        if (String(val) === String(ch)) o.selected = true;
        sel.appendChild(o);
      }
      sel.onchange = () => onChangeVal(sel.value);
      row.appendChild(sel);
    } else {
      const inp = document.createElement("input"); inp.type = "number"; inp.style.width = "74px";
      inp.step = f.kind === "int" ? "1" : "any";
      inp.value = String(val);
      inp.onchange = () => {
        const num = f.kind === "int" ? Math.round(Number(inp.value)) : Number(inp.value);
        if (Number.isFinite(num)) onChangeVal(num);
      };
      row.appendChild(inp);
    }
    grid.appendChild(row);
  }
}

function renderSnapPanel() {
  const sr = getSelectedSnappedRoi();
  const activeSnapTool = isSnapTool(st.tool) ? st.tool : (sr && sr.snap ? toolForSnapMode(sr.snap.mode) : null);
  const panel = document.getElementById("snapPanel");
  if (!activeSnapTool) {
    panel.classList.remove("vis");
    renderSnapStatus();
    return;
  }
  panel.classList.add("vis");
  const box = document.getElementById("snapControls");
  box.innerHTML = "";

  const addSelect = (lbl, key, options, onAfter) => {
    const r = document.createElement("div"); r.className = "row-ctrl";
    const s = document.createElement("span"); s.textContent = lbl;
    const sel = document.createElement("select");
    for (const [val, txt] of options) {
      const o = document.createElement("option"); o.value = val; o.textContent = txt;
      if (String(st.snapParams[key]) === String(val)) o.selected = true;
      sel.appendChild(o);
    }
    sel.onchange = () => {
      st.snapParams[key] = sel.value;
      if (onAfter) onAfter(sel.value);
      else scheduleResnapSelected(true);
    };
    r.appendChild(s); r.appendChild(sel); box.appendChild(r);
  };
  const addNum = (lbl, key, minV, maxV, stepV) => {
    const r = document.createElement("div"); r.className = "row-ctrl";
    const s = document.createElement("span"); s.textContent = lbl;
    const inp = document.createElement("input"); inp.type = "number"; inp.style.width = "76px";
    inp.min = String(minV); inp.max = String(maxV); inp.step = String(stepV);
    inp.value = String(st.snapParams[key]);
    const sl = document.createElement("input"); sl.type = "range";
    sl.min = String(minV); sl.max = String(maxV); sl.step = String(stepV);
    sl.value = String(Math.min(maxV, Math.max(minV, Number(st.snapParams[key]))));
    sl.style.width = "100%";
    inp.onchange = () => {
      const v = Number(inp.value);
      if (Number.isFinite(v)) { st.snapParams[key] = v; sl.value = String(Math.min(maxV, Math.max(minV, v))); scheduleResnapSelected(true); }
    };
    sl.oninput = () => {
      const v = Number(sl.value);
      st.snapParams[key] = v; inp.value = String(v);
      scheduleResnapSelected(false);
    };
    sl.onchange = () => scheduleResnapSelected(true);
    r.appendChild(s); r.appendChild(inp);
    box.appendChild(r); box.appendChild(sl);
  };
  const addCheck = (lbl, key) => {
    const r = document.createElement("label");
    r.className = "row-ctrl"; r.style.cursor = "pointer";
    const s = document.createElement("span"); s.textContent = lbl;
    const cb = document.createElement("input"); cb.type = "checkbox"; cb.checked = !!st.snapParams[key];
    cb.onchange = () => { st.snapParams[key] = cb.checked; scheduleResnapSelected(true); };
    r.appendChild(s); r.appendChild(cb); box.appendChild(r);
  };

  if (CFG.channels && CFG.channels.length > 1) {
    addSelect("Channel", "channel", CFG.channels.map(c => [c, c]));
  }

  if (activeSnapTool === "snap.blob") {
    addSelect("Init", "blob_init", [["seed","Seed (point)"],["circle","Circle"],["box","Box"],["contour","Contour"]], () => {
      st.draft = null;
      renderSnapPanel();
    });
    if (st.snapParams.blob_init !== "seed") addCheck("Outward (unchecked = inward)", "outward");
    addSelect("Polarity", "polarity", [["start_any","start_any"],["start_light","start_light"],["start_dark","start_dark"]]);
    if (st.snapParams.blob_init === "seed") addNum("Max Radius", "max_radius", 10, 500, 5);
    addNum("Handle Spacing", "handle_spacing", 3, 40, 1);
    addNum("Grad Sigma", "grad_sigma", 0.4, 5.0, 0.1);
  } else if (activeSnapTool === "snap.circle") {
    addCheck("Outward (unchecked = inward)", "outward");
    addSelect("Polarity", "polarity", [["start_any","start_any"],["start_light","start_light"],["start_dark","start_dark"]]);
    addNum("Max Radius", "max_radius", 10, 500, 5);
    addNum("Grad Sigma", "grad_sigma", 0.4, 5.0, 0.1);
  } else if (activeSnapTool === "snap.edge") {
    addSelect("Search Dir", "search_dir", [["1","+1 (right normal)"],["-1","-1 (left normal)"]], v => {
      st.snapParams.search_dir = Number(v) < 0 ? -1 : 1;
      scheduleResnapSelected(true);
    });
    addSelect("Polarity", "polarity", [["start_any","start_any"],["start_light","start_light"],["start_dark","start_dark"]]);
    addNum("Max Offset", "max_offset", 4, Math.max(150, Math.ceil(Number(st.snapParams.max_offset || 25) * 1.5)), 1);
    addNum("Max Angle (deg)", "max_angle_deg", 1, 35, 1);
    addCheck("Nearest Edge", "nearest_edge");
  } else if (activeSnapTool === "snap.corridor") {
    addSelect("Polarity", "polarity", [["start_any","start_any"],["start_light","start_light"],["start_dark","start_dark"]]);
    addNum("Max Offset", "max_offset", 4, Math.max(150, Math.ceil(Number(st.snapParams.max_offset || 25) * 1.5)), 1);
    addNum("Max Angle (deg)", "max_angle_deg", 1, 35, 1);
    addCheck("Parallel Walls", "parallel");
    addCheck("Nearest Edge", "nearest_edge");
  } else if (activeSnapTool === "snap.quad") {
    addSelect("Constraint", "constraint", [["free_quad","Free Quad (8-DOF)"],["parallelogram","Parallelogram (6-DOF)"],["rectangle","Rectangle (5-DOF)"]]);
    addSelect("Polarity", "polarity", [["start_any","start_any"],["start_light","start_light"],["start_dark","start_dark"]]);
    addNum("Max Offset", "max_offset", 4, Math.max(150, Math.ceil(Number(st.snapParams.max_offset || 25) * 1.5)), 1);
    addNum("Max Angle (deg)", "max_angle_deg", 1, 35, 1);
    addNum("Span Frac", "span_frac", 0.3, 0.95, 0.02);
  }

  renderAdvOptsDrawer(activeSnapTool);
  renderSnapStatus();
}

function syncSnapPanelFromSelection() {
  const sr = getSelectedSnappedRoi();
  if (sr && sr.snap) {
    const p = sr.snap.params || {};
    st.snapParams = Object.assign(deepClone(SNAP_DEFS), p, {
      channel: sr.snap.channel || st.snapParams.channel,
      opts: deepClone(sr.snap.opts || {})
    });
    if (sr.snap.mode && sr.snap.mode.startsWith("blob_")) {
      st.snapParams.blob_init = sr.snap.mode.replace("blob_", "");
    }
    const t = toolForSnapMode(sr.snap.mode);
    if (t && CFG.types.includes(t)) {
      st.tool = t;
      document.querySelectorAll("#toolBar button").forEach(b => b.classList.toggle("active", b.dataset.tool === t));
    }
  }
  renderSnapPanel();
}

function summarizeRoi(r) {
  const f = v => Number(v).toFixed(1);
  if (r.snap) {
    const ok = r.snap.metrics && r.snap.metrics.valid;
    return (ok ? "[snap] " : "[invalid] ") + (r.snap.tool || r.kind);
  }
  if (r.kind === "point") return "pt(" + f(r.x) + ", " + f(r.y) + ")";
  if (r.kind === "line" && r.points.length === 2) {
    const d = Math.hypot(r.points[1].x - r.points[0].x, r.points[1].y - r.points[0].y);
    return "(" + f(r.points[0].x) + "," + f(r.points[0].y) + ") -> (" + f(r.points[1].x) + "," + f(r.points[1].y) + ") len=" + f(d);
  }
  if (r.kind === "rect") return "x=" + f(r.x) + " y=" + f(r.y) + " w=" + f(r.width) + " h=" + f(r.height);
  if (r.kind === "circle") return "c=(" + f(r.x) + "," + f(r.y) + ") r=" + f(r.rx);
  if (r.kind === "ellipse") return "c=(" + f(r.x) + "," + f(r.y) + ") rx=" + f(r.rx) + " ry=" + f(r.ry) + " ang=" + f(r.angle_deg);
  return r.kind + " (" + (r.points ? r.points.length : 0) + " pts)";
}

function renderRoiList() {
  const box = document.getElementById("roiList");
  box.innerHTML = "";
  if (st.rois.length === 0) {
    const empty = document.createElement("div");
    empty.style.color = "#64748b";
    empty.textContent = "No ROI yet. Click on the image to create one.";
    box.appendChild(empty);
    return;
  }
  st.rois.forEach((r, idx) => {
    const card = document.createElement("div");
    card.className = "roi-card" + (idx === st.selectedIdx ? " selected" : "");
    card.onclick = () => { st.selectedIdx = idx; syncSnapPanelFromSelection(); renderRoiList(); drawCanvas(); };
    const top = document.createElement("div"); top.className = "row-ctrl";
    const cin = document.createElement("input");
    cin.type = "color"; cin.className = "color-in";
    cin.value = /^#[0-9a-f]{6}$/i.test(r.color) ? r.color : "#22c55e";
    cin.onclick = e => e.stopPropagation();
    cin.oninput = () => { r.color = cin.value; drawCanvas(); };
    const lin = document.createElement("input");
    lin.type = "text"; lin.value = r.label; lin.style.flex = "1";
    lin.onclick = e => e.stopPropagation();
    lin.oninput = () => { r.label = lin.value; };
    const del = document.createElement("button");
    del.className = "del-btn"; del.innerHTML = "&times;"; del.title = "Delete ROI";
    del.onclick = e => {
      e.stopPropagation();
      st.rois.splice(idx, 1);
      st.selectedIdx = Math.min(st.selectedIdx, st.rois.length - 1);
      pushHistory(); syncSnapPanelFromSelection(); renderRoiList(); drawCanvas();
    };
    top.appendChild(cin); top.appendChild(lin); top.appendChild(del);
    const meta = document.createElement("div"); meta.className = "roi-meta";
    meta.textContent = summarizeRoi(r);
    card.appendChild(top); card.appendChild(meta);
    box.appendChild(card);
  });
}

function commitNewRoi(roi) {
  if (roi._snapMode) {
    const mode = roi._snapMode;
    const guessObj = deepClone(roi);
    delete guessObj._snapMode;
    if (mode === "quad" && guessObj.kind === "rect") {
      const neededOff = Math.ceil(Math.max(guessObj.width || 0, guessObj.height || 0) / 2 + 25);
      if (neededOff > Number(st.snapParams.max_offset || 25)) {
        st.snapParams.max_offset = neededOff;
        renderSnapPanel();
      }
    }
    const targetIdx = st.redefineIdx >= 0 ? st.redefineIdx : -1;
    st.draft = null;
    runLiveSnap(targetIdx, mode, guessObj, true);
    return;
  }
  if (!CFG.multi) {
    st.rois = [roi];
    st.selectedIdx = 0;
  } else {
    roi.id = st.rois.length + 1;
    roi.label = CFG.name + "_" + roi.id;
    roi.color = PALETTE[(roi.id - 1) % PALETTE.length];
    st.rois.push(roi);
    st.selectedIdx = st.rois.length - 1;
  }
  st.draft = null;
  pushHistory(); syncSnapPanelFromSelection(); renderRoiList(); drawCanvas();
}

function finishDraftIfValid() {
  if (!st.draft) return false;
  if (isValidRoi(st.draft)) { commitNewRoi(st.draft); return true; }
  return false;
}

function updateButtons() {
  document.getElementById("btnUndo").disabled = st.histPos <= 0;
  document.getElementById("btnRedo").disabled = st.histPos >= st.history.length - 1;
  const canSave = CFG.allow_empty || st.rois.some(isValidRoi) || (st.draft && !st.draft._snapMode && isValidRoi(st.draft));
  document.getElementById("btnSave").disabled = !canSave || st.submitted;
  const fBtn = document.getElementById("btnFinishPoly");
  if (st.draft && (st.draft.kind === "polyline" || st.draft.kind === "polygon") && isValidRoi(st.draft)) {
    fBtn.style.display = "inline-block";
  } else {
    fBtn.style.display = "none";
  }
}

function setTool(t) {
  st.tool = t;
  st.draft = null;
  st.redefineIdx = -1;
  document.querySelectorAll("#toolBar button").forEach(b => b.classList.toggle("active", b.dataset.tool === t));
  document.getElementById("hintBar").textContent = TOOL_HINTS[t] || "";
  renderSnapPanel();
  updateButtons();
  drawCanvas();
}

function startRedefineGuess() {
  const sr = getSelectedSnappedRoi();
  if (!sr) return;
  st.redefineIdx = st.selectedIdx;
  st.draft = null;
  const t = toolForSnapMode(sr.snap.mode);
  if (t && CFG.types.includes(t)) {
    st.tool = t;
    document.querySelectorAll("#toolBar button").forEach(b => b.classList.toggle("active", b.dataset.tool === t));
  }
  document.getElementById("hintBar").textContent = "Redefine Guess: click/drag new guess on image (Esc to abort)";
  renderSnapStatus();
}

function showDone(title, sub, isCancel) {
  document.getElementById("doneTitle").textContent = title;
  document.getElementById("doneSub").textContent = sub;
  document.getElementById("doneBox").classList.toggle("cancel", !!isCancel);
  document.getElementById("doneMask").classList.add("show");
}

async function submitSave() {
  if (st.submitted) return;
  if (st.draft && !st.draft._snapMode && isValidRoi(st.draft)) finishDraftIfValid();
  const valid = st.rois.filter(isValidRoi);
  if (valid.length === 0 && !CFG.allow_empty) return;
  st.submitted = true;
  updateButtons();
  try {
    await fetch("/api/save", {
      method: "POST",
      headers: { "Content-Type": "application/json", "X-FIA-Token": CFG.token },
      body: JSON.stringify({ items: valid })
    });
    showDone("ROI Saved!", "Returning to R workflow. You can close this window.", false);
    setTimeout(() => { try { window.close(); } catch (e) {} }, 250);
  } catch (err) {
    st.submitted = false;
    updateButtons();
    showDone("Save Error", String(err), true);
  }
}

async function submitCancel() {
  if (st.submitted) return;
  st.submitted = true;
  updateButtons();
  try {
    await fetch("/api/cancel", {
      method: "POST",
      headers: { "Content-Type": "application/json", "X-FIA-Token": CFG.token },
      body: "{}"
    });
  } catch (e) {}
  showDone("Cancelled", "Returning to R. You can close this window.", true);
  setTimeout(() => { try { window.close(); } catch (e) {} }, 250);
}

// Mouse & keyboard interactions
const wrap = document.getElementById("canvasWrap");

wrap.addEventListener("contextmenu", e => {
  e.preventDefault();
  const pos = screenToImg(e.clientX, e.clientY);
  const hit = hitTestHandle(pos.sx, pos.sy);
  if (hit && hit.handle.type === "v") {
    const r = st.rois[hit.roiIdx];
    const minV = r.kind === "polygon" ? 3 : (r.kind === "polyline" ? 2 : 99);
    if (r.points && r.points.length > minV) {
      r.points.splice(hit.handle.idx, 1);
      pushHistory(); renderRoiList(); drawCanvas();
    }
  }
});

wrap.addEventListener("mousedown", e => {
  if (st.submitted) return;
  if (e.button === 1 || (e.button === 0 && st.spaceDown)) {
    st.panning = true; st.panLast = { x: e.clientX, y: e.clientY };
    wrap.classList.add("panning"); return;
  }
  if (e.button !== 0) return;

  const pos = screenToImg(e.clientX, e.clientY);
  const ix = pos.x, iy = pos.y;

  // 1. Continue active multi-click draft
  if (st.draft) {
    if (st.draft.kind === "line") {
      st.draft.points.push({ x: ix, y: iy });
      commitNewRoi(st.draft); return;
    }
    if (st.draft.kind === "quad") {
      st.draft.points.push({ x: ix, y: iy });
      if (st.draft.points.length >= 4) commitNewRoi(st.draft);
      else { pushHistory(); drawCanvas(); }
      return;
    }
    if (st.draft.kind === "polygon" || st.draft.kind === "polyline") {
      if (st.draft.kind === "polygon" && st.draft.points.length >= 3) {
        const s0 = imgToScreen(st.draft.points[0].x, st.draft.points[0].y);
        if (Math.hypot(s0.x - pos.sx, s0.y - pos.sy) <= 10) { commitNewRoi(st.draft); return; }
      }
      st.draft.points.push({ x: ix, y: iy });
      pushHistory(); updateButtons(); drawCanvas(); return;
    }
  }

  // 2. Hit-test existing handles (skip when explicitly redefining guess!)
  if (st.redefineIdx < 0) {
    const hit = hitTestHandle(pos.sx, pos.sy);
    if (hit) {
      st.selectedIdx = hit.roiIdx;
      const r = st.rois[hit.roiIdx];
      if (hit.handle.isGuess && r.snap && r.snap.guess) {
        st.drag = { mode: "guess_handle", roiIdx: hit.roiIdx, handle: hit.handle, startImg: { x: ix, y: iy }, origGuess: deepClone(r.snap.guess) };
      } else if (hit.handle.type === "mid") {
        r.points.splice(hit.handle.idx, 0, { x: ix, y: iy });
        st.drag = { mode: "handle", roiIdx: hit.roiIdx, handle: { type: "v", idx: hit.handle.idx }, startImg: { x: ix, y: iy }, origRoi: deepClone(r) };
      } else {
        st.drag = { mode: "handle", roiIdx: hit.roiIdx, handle: hit.handle, startImg: { x: ix, y: iy }, origRoi: deepClone(r) };
      }
      wrap.classList.add("dragging-handle");
      syncSnapPanelFromSelection(); renderRoiList(); drawCanvas(); return;
    }

    // 3. Hit-test interior of existing manual ROI to select/translate
    for (let i = st.rois.length - 1; i >= 0; i--) {
      if (!st.rois[i].snap && hitTestInterior(st.rois[i], ix, iy)) {
        st.selectedIdx = i;
        st.drag = { mode: "move", roiIdx: i, startImg: { x: ix, y: iy }, origRoi: deepClone(st.rois[i]) };
        wrap.classList.add("dragging-handle");
        syncSnapPanelFromSelection(); renderRoiList(); drawCanvas(); return;
      }
    }
  }

  // 4. Start drawing a new ROI or Snap Guess with the active tool
  const snapMode = activeSnapModeForTool(st.tool, st.snapParams);
  const gesture = guessGestureForTool(st.tool, st.snapParams);
  const col = snapMode ? "#38bdf8" : PALETTE[st.rois.length % PALETTE.length];
  const base = {
    id: st.rois.length + 1,
    kind: gesture === "circle_or_point" ? "circle" : gesture,
    label: CFG.name, role: st.tool === "quad" ? "quad" : "",
    color: col, dashed: !!snapMode, x: ix, y: iy, width: 0, height: 0, rx: 0, ry: 0, angle_deg: 0, points: [],
    _snapMode: snapMode
  };

  if (gesture === "point") {
    commitNewRoi(base);
  } else if (gesture === "line") {
    base.points = [{ x: ix, y: iy }];
    st.draft = base;
    st.drag = { mode: "draw_line", startImg: { x: ix, y: iy } };
    drawCanvas();
  } else if (gesture === "polyline" || gesture === "polygon" || gesture === "quad") {
    base.points = [{ x: ix, y: iy }];
    st.draft = base;
    pushHistory(); updateButtons(); drawCanvas();
  } else if (gesture === "rect") {
    st.draft = base;
    st.drag = { mode: "draw_rect", startImg: { x: ix, y: iy } };
    drawCanvas();
  } else if (gesture === "circle" || gesture === "circle_or_point") {
    st.draft = base;
    st.drag = { mode: "draw_circle", allowClickZero: (gesture === "circle_or_point"), startImg: { x: ix, y: iy } };
    drawCanvas();
  } else if (gesture === "ellipse") {
    st.draft = base;
    st.drag = { mode: "draw_ellipse", startImg: { x: ix, y: iy } };
    drawCanvas();
  }
});

wrap.addEventListener("dblclick", () => {
  if (st.draft && (st.draft.kind === "polyline" || st.draft.kind === "polygon")) {
    if (st.draft.points.length > 2) {
      const n = st.draft.points.length;
      const a = st.draft.points[n - 1], b = st.draft.points[n - 2];
      if (Math.hypot(a.x - b.x, a.y - b.y) < 1.5) st.draft.points.pop();
    }
    finishDraftIfValid();
  }
});

window.addEventListener("mousemove", e => {
  const pos = screenToImg(e.clientX, e.clientY);
  st.cursorImg = { x: pos.x, y: pos.y };

  if (st.panning) {
    st.panX += e.clientX - st.panLast.x; st.panY += e.clientY - st.panLast.y;
    st.panLast = { x: e.clientX, y: e.clientY }; drawCanvas(); return;
  }

  if (st.drag) {
    const ix = pos.x, iy = pos.y;
    if (st.drag.mode === "draw_line" && st.draft) {
      if (Math.hypot(ix - st.drag.startImg.x, iy - st.drag.startImg.y) > 3) {
        st.draft.points = [st.drag.startImg, { x: ix, y: iy }];
      }
      drawCanvas(); return;
    }
    if (st.drag.mode === "draw_rect" && st.draft) {
      st.draft.x = Math.min(st.drag.startImg.x, ix); st.draft.y = Math.min(st.drag.startImg.y, iy);
      st.draft.width = Math.abs(ix - st.drag.startImg.x); st.draft.height = Math.abs(iy - st.drag.startImg.y);
      drawCanvas(); return;
    }
    if (st.drag.mode === "draw_circle" && st.draft) {
      st.draft.rx = Math.hypot(ix - st.drag.startImg.x, iy - st.drag.startImg.y);
      st.draft.ry = st.draft.rx;
      drawCanvas(); return;
    }
    if (st.drag.mode === "draw_ellipse" && st.draft) {
      st.draft.rx = Math.max(1, Math.abs(ix - st.drag.startImg.x));
      st.draft.ry = Math.max(1, Math.abs(iy - st.drag.startImg.y));
      drawCanvas(); return;
    }
    if (st.drag.mode === "move") {
      const r = st.rois[st.drag.roiIdx], o = st.drag.origRoi;
      const dx = ix - st.drag.startImg.x, dy = iy - st.drag.startImg.y;
      r.x = o.x + dx; r.y = o.y + dy;
      if (o.points) r.points = o.points.map(p => ({ x: p.x + dx, y: p.y + dy }));
      renderRoiList(); drawCanvas(); return;
    }
    if (st.drag.mode === "guess_handle") {
      const r = st.rois[st.drag.roiIdx];
      const g = r.snap.guess, o = st.drag.origGuess, h = st.drag.handle;
      const ht = h.type.replace(/^g_/, "");
      if (ht === "pt" || ht === "center") { g.x = ix; g.y = iy; }
      else if (ht === "move") {
        const dx = ix - st.drag.startImg.x, dy = iy - st.drag.startImg.y;
        g.points = o.points.map(p => ({ x: p.x + dx, y: p.y + dy }));
      } else if (ht === "v") { g.points[h.idx] = { x: ix, y: iy }; }
      else if (ht === "rc") {
        const ox0 = o.x, oy0 = o.y, ox1 = o.x + o.width, oy1 = o.y + o.height;
        const ax = (h.idx === 0 || h.idx === 3) ? ox1 : ox0;
        const ay = (h.idx === 0 || h.idx === 1) ? oy1 : oy0;
        g.x = Math.min(ax, ix); g.y = Math.min(ay, iy);
        g.width = Math.max(2, Math.abs(ix - ax)); g.height = Math.max(2, Math.abs(iy - ay));
      } else if (ht === "radius") {
        g.rx = Math.max(1, Math.hypot(ix - g.x, iy - g.y)); g.ry = g.rx;
      }
      drawCanvas();
      scheduleResnapSelected(false);
      return;
    }
    if (st.drag.mode === "handle") {
      const r = st.rois[st.drag.roiIdx], o = st.drag.origRoi, h = st.drag.handle;
      if (h.type === "pt" || h.type === "center") { r.x = ix; r.y = iy; }
      else if (h.type === "move") {
        const dx = ix - st.drag.startImg.x, dy = iy - st.drag.startImg.y;
        r.points = o.points.map(p => ({ x: p.x + dx, y: p.y + dy }));
      } else if (h.type === "v") { r.points[h.idx] = { x: ix, y: iy }; }
      else if (h.type === "rc") {
        const ox0 = o.x, oy0 = o.y, ox1 = o.x + o.width, oy1 = o.y + o.height;
        const ax = (h.idx === 0 || h.idx === 3) ? ox1 : ox0;
        const ay = (h.idx === 0 || h.idx === 1) ? oy1 : oy0;
        r.x = Math.min(ax, ix); r.y = Math.min(ay, iy);
        r.width = Math.abs(ix - ax); r.height = Math.abs(iy - ay);
      } else if (h.type === "radius") { r.rx = Math.max(1, Math.hypot(ix - r.x, iy - r.y)); r.ry = r.rx; }
      else if (h.type === "rx") { r.rx = Math.max(1, Math.hypot(ix - r.x, iy - r.y)); }
      else if (h.type === "ry") { r.ry = Math.max(1, Math.hypot(ix - r.x, iy - r.y)); }
      else if (h.type === "rot") { r.angle_deg = Math.atan2(iy - r.y, ix - r.x) * 180 / Math.PI; }
      renderRoiList(); drawCanvas(); return;
    }
  }

  if (!st.draft && !st.spaceDown && st.redefineIdx < 0) {
    wrap.classList.toggle("hover-handle", !!hitTestHandle(pos.sx, pos.sy));
  }
  if (st.draft) drawCanvas();

  const entry = activeEntry();
  const hud = document.getElementById("hud");
  if (entry) {
    const px = Math.floor(pos.x + 0.5), py = Math.floor(pos.y + 0.5);
    if (px >= 0 && py >= 0 && px < entry.orig_width && py < entry.orig_height) {
      const sx = Math.min(entry.width - 1, Math.floor(px * entry.width / entry.orig_width));
      const sy = Math.min(entry.height - 1, Math.floor(py * entry.height / entry.orig_height));
      const arr = getDecoded(entry);
      const k = sy * entry.width + sx;
      let vt = "";
      if (entry.kind === "rgb8") vt = "RGB(" + arr[k*3] + "," + arr[k*3+1] + "," + arr[k*3+2] + ")";
      else if (entry.kind === "labels") vt = "label=" + arr[k];
      else if (entry.kind === "mask") vt = "mask=" + arr[k];
      else vt = "val=" + Number(arr[k].toPrecision(4));
      hud.textContent = "(x=" + pos.x.toFixed(1) + ", y=" + pos.y.toFixed(1) + ")  " + vt + "  | zoom=" + (st.zoom*100).toFixed(0) + "%";
    } else {
      hud.textContent = "(x, y) outside  | zoom=" + (st.zoom*100).toFixed(0) + "%";
    }
  }
});

window.addEventListener("mouseup", () => {
  if (st.panning) { st.panning = false; wrap.classList.remove("panning"); return; }
  if (!st.drag) return;
  const d = st.drag;
  st.drag = null;
  wrap.classList.remove("dragging-handle");
  if (d.mode === "draw_line" && st.draft) {
    if (st.draft.points.length === 2) commitNewRoi(st.draft);
    return;
  }
  if (d.mode === "draw_circle" && st.draft) {
    if (d.allowClickZero && st.draft.rx < 2) {
      st.draft.rx = 0; st.draft.ry = 0;
      commitNewRoi(st.draft); return;
    }
    if (st.draft.rx > 1) commitNewRoi(st.draft);
    else { st.draft = null; drawCanvas(); }
    return;
  }
  if (d.mode === "draw_rect" || d.mode === "draw_ellipse") {
    if (st.draft && isValidRoi(st.draft)) commitNewRoi(st.draft);
    else { st.draft = null; drawCanvas(); }
    return;
  }
  if (d.mode === "guess_handle") {
    scheduleResnapSelected(true);
    return;
  }
  if (d.mode === "handle" || d.mode === "move") {
    pushHistory(); renderRoiList(); drawCanvas();
  }
});

wrap.addEventListener("wheel", e => {
  e.preventDefault();
  const rect = wrap.getBoundingClientRect();
  const mx = e.clientX - rect.left, my = e.clientY - rect.top;
  const factor = e.deltaY < 0 ? 1.15 : 1 / 1.15;
  st.panX = mx - (mx - st.panX) * factor;
  st.panY = my - (my - st.panY) * factor;
  st.zoom *= factor; drawCanvas();
});

window.addEventListener("keydown", e => {
  const tag = (e.target && e.target.tagName) ? e.target.tagName.toLowerCase() : "";
  if (tag === "input" || tag === "textarea" || tag === "select") return;
  if (e.code === "Space") { st.spaceDown = true; wrap.classList.add("panning"); e.preventDefault(); return; }
  if ((e.metaKey || e.ctrlKey) && e.key.toLowerCase() === "z") {
    e.preventDefault(); if (e.shiftKey) redo(); else undo(); return;
  }
  if (e.key === "Backspace") {
    if (st.draft && st.draft.points && st.draft.points.length > 0) {
      e.preventDefault(); st.draft.points.pop();
      if (st.draft.points.length === 0) st.draft = null;
      pushHistory(); updateButtons(); drawCanvas();
    } else if (st.selectedIdx >= 0) {
      e.preventDefault(); st.rois.splice(st.selectedIdx, 1);
      st.selectedIdx = Math.min(st.selectedIdx, st.rois.length - 1);
      pushHistory(); syncSnapPanelFromSelection(); renderRoiList(); drawCanvas();
    }
    return;
  }
  if (e.key === "Enter") {
    e.preventDefault();
    if (st.draft && (st.draft.kind === "polyline" || st.draft.kind === "polygon") && isValidRoi(st.draft)) {
      finishDraftIfValid();
    } else { submitSave(); }
    return;
  }
  if (e.key === "Escape") {
    e.preventDefault();
    if (st.redefineIdx >= 0) { st.redefineIdx = -1; st.draft = null; renderSnapStatus(); drawCanvas(); }
    else if (st.draft) { st.draft = null; updateButtons(); drawCanvas(); }
    else submitCancel();
  }
});
window.addEventListener("keyup", e => {
  if (e.code === "Space") { st.spaceDown = false; wrap.classList.remove("panning"); }
});

// Toolbar, Snap Panel & Shared Display Window Bindings
document.getElementById("btnUndo").onclick = undo;
document.getElementById("btnRedo").onclick = redo;
document.getElementById("btnFinishPoly").onclick = () => finishDraftIfValid();
document.getElementById("btnClear").onclick = () => {
  st.rois = []; st.selectedIdx = -1; st.draft = null; st.redefineIdx = -1;
  pushHistory(); syncSnapPanelFromSelection(); renderRoiList(); drawCanvas();
};
document.getElementById("btnSave").onclick = submitSave;
document.getElementById("btnCancel").onclick = submitCancel;
document.getElementById("btnRedefine").onclick = startRedefineGuess;
document.getElementById("btnRedefineSide").onclick = startRedefineGuess;
document.getElementById("btnCopyRCall").onclick = () => {
  const sr = getSelectedSnappedRoi();
  if (sr && sr.snap && sr.snap.r_call) copyClip(sr.snap.r_call, "Copied " + sr.snap.tool + "() call!");
};
document.getElementById("btnToManual").onclick = () => {
  const sr = getSelectedSnappedRoi();
  if (!sr) return;
  sr.snap = null;
  pushHistory(); syncSnapPanelFromSelection(); renderRoiList(); drawCanvas();
};
document.getElementById("advToggle").onclick = e => {
  if (e.target && e.target.id === "btnResetOpts") return;
  st.advOpen = !st.advOpen;
  renderSnapPanel();
};
document.getElementById("btnResetOpts").onclick = e => {
  e.stopPropagation();
  st.snapParams.opts = {};
  renderSnapPanel();
  scheduleResnapSelected(true);
};

// Shared Display Window & Zoom/Pan controls (from viewer_shared.R!)
fiaBindDisplayControls({
  state: st,
  getEntry: activeEntry,
  onDisplayUpdate: updateImageOffscreen,
  onDraw: drawCanvas,
  onFit: fitView
});

function loadImageIdx(idx) {
  st.imgIdx = idx;
  const subBar = document.getElementById("imgSubBar");
  if (CFG.images.length > 1) {
    subBar.style.display = "flex";
    subBar.innerHTML = "";
    CFG.images.forEach((im, i) => {
      const b = document.createElement("button");
      b.className = "pill" + (i === st.imgIdx ? " active" : "");
      b.textContent = im.name;
      b.onclick = () => loadImageIdx(i);
      subBar.appendChild(b);
    });
  }
  const entry = activeEntry();
  const arr = getDecoded(entry);
  st.dataMin = entry.kind === "f32" ? entry.min : 0;
  st.dataMax = entry.kind === "f32" ? (entry.max > entry.min ? entry.max : entry.min + 1) : 255;
  [st.vmin, st.vmax] = computeAutoWindow(arr, entry.kind);
  fiaSyncDisplaySliders(st);
  updateImageOffscreen();
}

function initEditor() {
  document.getElementById("ctxBadge").textContent = "Sample: " + CFG.sample_id + "  |  ROI: " + CFG.name + (CFG.multi ? " (multi)" : "");
  document.getElementById("promptTxt").textContent = CFG.prompt || "";

  const tb = document.getElementById("toolBar");
  for (const t of CFG.types) {
    const b = document.createElement("button");
    b.className = "btn" + (isSnapTool(t) ? " btn-snap" : "");
    b.dataset.tool = t;
    b.textContent = TOOL_LABELS[t] || t;
    b.onclick = () => setTool(t);
    tb.appendChild(b);
  }

  if (CFG.overlays && CFG.overlays.length > 0) {
    document.getElementById("guideSec").style.display = "flex";
    const gl = document.getElementById("guideList");
    for (const ov of CFG.overlays) {
      st.guideVis[ov.name] = true;
      const lbl = document.createElement("label");
      lbl.style.display = "flex"; lbl.style.alignItems = "center"; lbl.style.gap = "5px";
      const cb = document.createElement("input"); cb.type = "checkbox"; cb.checked = true;
      cb.onchange = () => { st.guideVis[ov.name] = cb.checked; drawCanvas(); };
      lbl.appendChild(cb); lbl.appendChild(document.createTextNode(ov.name));
      gl.appendChild(lbl);
    }
  }

  if (CFG.initial_items && CFG.initial_items.length > 0) {
    st.rois = CFG.initial_items.map((r, i) => normalizeLoadedRoi(r, i));
    st.selectedIdx = 0;
    const r0 = st.rois[0];
    if (r0.snap && r0.snap.mode) {
      const t = toolForSnapMode(r0.snap.mode);
      if (t && CFG.types.includes(t)) st.tool = t;
    } else if (CFG.types.includes(r0.kind)) {
      st.tool = r0.kind;
    }
  }

  setTool(st.tool);
  syncSnapPanelFromSelection();
  pushHistory();
  renderRoiList();
  loadImageIdx(0);
  fitView();
  requestAnimationFrame(() => { if (st.needsFit) fitView(); });
}

window.addEventListener("resize", () => { if (st.needsFit) fitView(); else drawCanvas(); });
if (typeof ResizeObserver !== "undefined") {
  new ResizeObserver(() => { if (st.needsFit) fitView(); else drawCanvas(); }).observe(wrap);
}

initEditor();
</script>
</body>
</html>')
}

#' Interactively Define, Edit, or C++-Snap Vector ROIs Inside a Workflow Step
#'
#' Opens a purpose-built HTML5 Canvas ROI Editor inside RStudio's internal window
#' **only** when:
#' 1. No ROI exists yet for `(sample_id, name)` (neither passed via `roi = ...` nor
#'    saved at `<roi_dir>/<sample_id>/<name>.roi.json`), **OR**
#' 2. `force = TRUE` is explicitly specified (pre-loading the existing ROI's draggable
#'    handles -- and tuned snap knobs/guess if it was snapped -- so you can refine
#'    without redrawing from scratch).
#'
#' Supports both manual vector ROIs AND **live C++17 Snap tools** (`type = "snap"`
#' for all 11 snap tools, or specific guided modes like `"snap.circle"`, `"snap.blob"`,
#' `"snap.blob_circle"`, `"snap.blob_box"`, `"snap.blob_contour"`, `"snap.edge"`,
#' `"snap.corridor"`, `"snap.quad"`, `"snap.rect"`, `"snap.parallelogram"`). In snap
#' mode, clicking/dragging a guess immediately runs the C++ snap solver (~2-4 ms) and
#' shows the final snapped ROI live; dragging the guess handle, clicking **Redefine Guess**,
#' or adjusting any parameter updates the snapped result in real time, and **Copy R Call**
#' copies the exact reproducible `fia_snap_*()` call for automated workflows!
#'
#' @param img A `fia_image`, `fia_mask`, `fia_labels`, `fia_file_ref`, or image file path.
#' @param name Character name for this ROI (used as label and `<name>.roi.json` cache filename).
#' @param type Manual geometry type(s) (`"polygon"`, `"point"`/`"pt"`, `"line"`, `"polyline"`,
#'   `"quad"`, `"rect"`/`"box"`, `"circle"`, `"ellipse"`, `"any"`) and/or live C++ snap type(s)
#'   (`"snap"`, `"snap.blob"`, `"snap.blob_circle"`, `"snap.blob_box"`, `"snap.blob_contour"`,
#'   `"snap.circle"`, `"snap.edge"`, `"snap.corridor"`, `"snap.quad"`, `"snap.rect"`,
#'   `"snap.parallelogram"`). Passing a specific type restricts the toolbar strictly to that tool.
#' @param multi Logical; if `FALSE` (default) returns a single `fia_roi`; if `TRUE` allows
#'   creating multiple ROIs and returns a `fia_roi_set`.
#' @param roi Optional pre-existing `fia_roi` or `fia_roi_set` (e.g., from a `data.table` column).
#'   Returned immediately without prompting when `force = FALSE`.
#' @param force Logical; if `TRUE`, always opens the editor (pre-populated with any existing ROI's
#'   draggable handles and snap settings) so the user can edit and overwrite the cached ROI.
#' @param sample_id Optional sample identifier. Automatically inherited from `fia_run()` /
#'   `fia_run_dt()`'s `by = .(sample_id, ...)` group (or derived from `img`'s filename stem).
#' @param roi_dir Directory for JSON ROI persistence. Defaults to `getOption("rfia.roi_dir")`,
#'   else `file.path(out_dir, "rois")` when running inside `fia_run(..., out_dir = ...)`,
#'   else `file.path(getwd(), "rfia_rois")`. Set `save = FALSE` to disable disk caching.
#' @param save Logical; if `TRUE` (default), caches saved ROIs to `<roi_dir>/<sample_id>/<name>.roi.json`.
#' @param overlays Optional guide overlay(s) (`fia_roi`, `fia_roi_set`, snap result, or named list)
#'   displayed as read-only reference lines while annotating.
#' @param prompt Optional instruction string displayed in the editor header bar.
#' @param allow_empty Logical; if `TRUE`, allows saving/cancelling with 0 ROIs (returns `NULL` or
#'   empty `fia_roi_set`). Default `FALSE`.
#' @param max_dim Max canvas resolution for displaying `img` (default `1024`).
#' @param viewer Where to open the editor: `"window"` (default -- RStudio's resizable internal
#'   window), `"dialog"` (auto-closing RStudio modal dialog), `"pane"`, or `"browser"`.
#' @param snap_channel Optional default channel name for snapping on multi-channel images
#'   (e.g., `"g"`, `"r"`, `"b"`, `"luma"`). Defaults to `"g"` for RGB or the sole channel for mono.
#' @param ... Optional named snap parameter defaults pre-populated in the Snap UI (e.g.,
#'   `polarity = "start_light"`, `outward = TRUE`, `max_radius = 80`, `handle_spacing = 10`,
#'   `grad_sigma = 1.4`, `search_dir = 1L`, `max_offset = 30`, `max_angle_deg = 12`,
#'   `parallel = TRUE`, `nearest_edge = TRUE`, `constraint = "rectangle"`, `span_frac = 0.72`,
#'   `opts = fia_opts(fia_snap_circle)`).
#' @return A `fia_roi` (when `multi = FALSE`) or `fia_roi_set` (when `multi = TRUE`). When
#'   created with a Snap tool, `attr(roi, "snap")` stores `tool`, `channel`, `guess`, `params`,
#'   `opts`, `r_call`, and solver `metrics`.
#' @export
fia_get_user_roi <- function(img,
                             name = "roi",
                             type = c("polygon", "point", "line", "polyline", "quad", "rect", "circle", "ellipse", "any",
                                      "snap", "snap.blob", "snap.circle", "snap.edge", "snap.corridor", "snap.quad",
                                      "snap.rect", "snap.parallelogram"),
                             multi = FALSE,
                             roi = NULL,
                             force = FALSE,
                             sample_id = NULL,
                             roi_dir = NULL,
                             save = TRUE,
                             overlays = NULL,
                             prompt = NULL,
                             allow_empty = FALSE,
                             max_dim = 1024L,
                             viewer = getOption("rfia.viewer", "window"),
                             snap_channel = NULL,
                             ...) {
  caller_env <- parent.frame()
  if (!is.character(name) || length(name) != 1L || !nzchar(name)) {
    stop("`name` must be a non-empty character string")
  }
  parsed_t <- if (missing(type)) list(tools = "polygon", hints = list()) else .normalize_roi_types(type)
  allowed_types <- parsed_t$tools
  snap_defaults <- .parse_snap_defaults(list(...), snap_channel = snap_channel)
  for (hk in names(parsed_t$hints)) {
    # Apply type submode hint (e.g. snap.rect -> constraint="rectangle") unless overridden in ...
    if (!(hk %in% names(list(...)))) snap_defaults[[hk]] <- parsed_t$hints[[hk]]
  }

  # Unwrap length-1 list column element from data.table if passed directly as `roi = roi_col`
  if (is.list(roi) && !inherits(roi, "fia_roi") && !inherits(roi, "fia_roi_set") && length(roi) == 1L) {
    roi <- roi[[1L]]
  }

  # 1. Fast path: explicit ROI passed and !force
  if (!is.null(roi) && !isTRUE(force)) {
    if (!inherits(roi, "fia_roi") && !inherits(roi, "fia_roi_set")) {
      stop("`roi` must be a `fia_roi`, `fia_roi_set`, or NULL")
    }
    return(roi)
  }

  # Resolve execution context (sample_id + roi_dir)
  fia_ctx <- .find_fia_ctx(caller_env)
  eff_sid <- NULL
  if (!is.null(sample_id) && nzchar(as.character(sample_id)[1L])) {
    eff_sid <- as.character(sample_id)[1L]
  } else if (!is.null(fia_ctx) && !is.null(fia_ctx$sample_id) && nzchar(fia_ctx$sample_id)) {
    eff_sid <- fia_ctx$sample_id
  } else if (exists("sample_id", envir = caller_env, inherits = FALSE)) {
    sv <- get("sample_id", envir = caller_env, inherits = FALSE)
    if ((is.character(sv) || is.numeric(sv) || is.factor(sv)) && length(sv) == 1L && !is.na(sv) && nzchar(as.character(sv))) {
      eff_sid <- as.character(sv)
    }
  }
  if (is.null(eff_sid)) {
    fp <- NULL
    if (is.character(img) && length(img) == 1L) {
      fp <- img
    } else if (inherits(img, "fia_file_ref") && !is.null(img$path)) {
      fp <- img$path
    } else if (inherits(img, "fia_image") || inherits(img, "fia_mask") || inherits(img, "fia_labels")) {
      m <- fia_meta(img)
      if (!is.null(m$file_path) && nzchar(m$file_path)) fp <- m$file_path
    }
    eff_sid <- if (!is.null(fp) && nzchar(fp)) tools::file_path_sans_ext(basename(fp)) else "sample_001"
  }

  eff_roi_dir <- roi_dir
  if (is.null(eff_roi_dir)) eff_roi_dir <- getOption("rfia.roi_dir", NULL)
  if (is.null(eff_roi_dir) && !is.null(fia_ctx) && !is.null(fia_ctx$out_dir)) {
    eff_roi_dir <- file.path(fia_ctx$out_dir, "rois")
  }
  if (is.null(eff_roi_dir) && isTRUE(save)) {
    eff_roi_dir <- file.path(getwd(), "rfia_rois")
  }

  roi_path <- if (isTRUE(save) && !is.null(eff_roi_dir) && nzchar(eff_roi_dir)) {
    file.path(eff_roi_dir, .sanitize_roi_token(eff_sid, "sample_001"),
              paste0(.sanitize_roi_token(name, "roi"), ".roi.json"))
  } else NULL

  # 2. Fast path: cached JSON exists on disk and !force
  existing_roi <- roi
  if (is.null(existing_roi) && !is.null(roi_path) && file.exists(roi_path)) {
    existing_roi <- fia_read_roi(roi_path)
    if (!isTRUE(force)) {
      return(existing_roi)
    }
  }

  # 3. Launch synchronous interactive Canvas ROI Editor (+ live C++ /api/snap!)
  if (!requireNamespace("httpuv", quietly = TRUE)) {
    stop("The `httpuv` package is required for interactive fia_get_user_roi(). Install it via install.packages('httpuv').")
  }

  owned_img <- FALSE
  img_obj <- img
  if (is.character(img_obj) && length(img_obj) == 1L && file.exists(img_obj)) {
    img_obj <- fia_read_image(img_obj)
    owned_img <- TRUE
  } else if (inherits(img_obj, "fia_file_ref")) {
    img_obj <- fia_load(img_obj)
    owned_img <- TRUE
  }
  on.exit(if (owned_img && !is.null(img_obj)) fia_release(img_obj), add = TRUE)

  img_entries <- .serialize_image_entry("image", img_obj, max_dim = max_dim)
  channels <- .fia_snap_channel_list(img_obj)
  if (is.null(snap_defaults$channel) || !(snap_defaults$channel %in% channels)) {
    snap_defaults$channel <- channels[1L]
  }
  has_snap <- any(grepl("^snap\\.", allowed_types))
  snap_opts_schemas <- if (has_snap) .fia_get_snap_opts_schemas() else list(blob = list(), edge = list())

  guide_ovs <- list()
  if (!is.null(overlays)) {
    if (inherits(overlays, "fia_roi") || inherits(overlays, "fia_roi_set") ||
        inherits(overlays, "fia_blob_snap_result") || inherits(overlays, "fia_four_side_edge_result") ||
        inherits(overlays, "fia_single_edge_result") || inherits(overlays, "fia_corridor_edge_result")) {
      pr <- .extract_overlay_primitives("guide", overlays)
      if (length(pr) > 0L) guide_ovs[[1L]] <- list(name = "guide", primitives = pr)
    } else if (is.list(overlays)) {
      nms <- names(overlays) %||% paste0("guide_", seq_along(overlays))
      for (i in seq_along(overlays)) {
        pr <- .extract_overlay_primitives(nms[i], overlays[[i]])
        if (length(pr) > 0L) guide_ovs[[length(guide_ovs) + 1L]] <- list(name = nms[i], primitives = pr)
      }
    }
  }

  token <- .fia_random_token()
  editor_data <- list(
    token = token,
    name = name,
    sample_id = eff_sid,
    types = as.list(allowed_types),
    multi = isTRUE(multi),
    allow_empty = isTRUE(allow_empty),
    prompt = as.character(prompt %||% ""),
    images = img_entries,
    channels = as.list(channels),
    snap_defaults = snap_defaults,
    snap_opts_schemas = snap_opts_schemas,
    overlays = guide_ovs,
    initial_items = .fia_roi_to_editor_items(existing_roi)
  )
  html <- .render_user_roi_html(editor_data, title = sprintf("rfia ROI: %s (%s)", name, eff_sid))

  done <- FALSE
  res_status <- "cancelled"
  res_payload <- NULL

  app <- list(
    call = function(req) {
      method <- req$REQUEST_METHOD %||% "GET"
      path <- req$PATH_INFO %||% "/"
      if (method == "GET" && (path == "/" || path == "/index.html")) {
        return(list(
          status = 200L,
          headers = list("Content-Type" = "text/html; charset=utf-8", "Cache-Control" = "no-store"),
          body = html
        ))
      }
      if (method == "POST" && path %in% c("/api/save", "/api/cancel", "/api/snap")) {
        hdr_tok <- req$HTTP_X_FIA_TOKEN %||% ""
        if (!identical(hdr_tok, token)) {
          return(list(status = 403L, headers = list("Content-Type" = "application/json"), body = '{"ok":false}'))
        }
        if (path == "/api/snap") {
          body_raw <- req$rook.input$read_lines()
          body_txt <- paste(body_raw, collapse = "\n")
          resp_obj <- tryCatch({
            req_obj <- jsonlite::fromJSON(body_txt, simplifyVector = FALSE)
            .fia_exec_snap_request(img_obj, req_obj)
          }, error = function(e) {
            list(ok = FALSE, error = conditionMessage(e))
          })
          return(list(
            status = 200L,
            headers = list("Content-Type" = "application/json; charset=utf-8", "Cache-Control" = "no-store"),
            body = as.character(jsonlite::toJSON(resp_obj, auto_unbox = TRUE, null = "null", na = "null"))
          ))
        }
        if (path == "/api/save") {
          body_raw <- req$rook.input$read_lines()
          body_txt <- paste(body_raw, collapse = "\n")
          res_payload <<- jsonlite::fromJSON(body_txt, simplifyVector = FALSE)
          res_status <<- "saved"
        } else {
          res_status <<- "cancelled"
        }
        done <<- TRUE
        return(list(status = 200L, headers = list("Content-Type" = "application/json"), body = '{"ok":true}'))
      }
      list(status = 404L, headers = list("Content-Type" = "text/plain"), body = "Not found")
    }
  )

  port <- httpuv::randomPort(min = 10000L, max = 49151L, host = "127.0.0.1")
  srv <- httpuv::startServer("127.0.0.1", port, app)
  on.exit(tryCatch(httpuv::stopServer(srv), error = function(e) NULL), add = TRUE)

  url <- sprintf("http://127.0.0.1:%d/", port)
  message(sprintf("fia_get_user_roi(): Waiting for ROI '%s' on sample '%s' (press Esc to cancel)...", name, eff_sid))
  .fia_open_viewer(url, viewer = viewer, title = sprintf("rfia ROI: %s (%s)", name, eff_sid),
                   width = 1180L, height = 780L, is_url = TRUE)

  while (!done) {
    httpuv::service(50L)
  }
  for (k in 1:4) httpuv::service(25L)

  if (identical(res_status, "saved")) {
    out_roi <- .fia_roi_from_editor_payload(res_payload, name = name, multi = multi, allow_empty = allow_empty)
    if (isTRUE(save) && !is.null(roi_path) && !is.null(out_roi)) {
      fia_write_roi(out_roi, roi_path)
    }
    return(out_roi)
  }

  if (!is.null(existing_roi)) {
    message(sprintf("fia_get_user_roi(): Cancelled edit -- keeping existing ROI '%s' for '%s'.", name, eff_sid))
    return(existing_roi)
  }
  if (isTRUE(allow_empty)) {
    return(if (isTRUE(multi)) fia_roi_set(list()) else NULL)
  }
  stop("ROI selection cancelled by user")
}
