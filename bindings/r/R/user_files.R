# Interactive Image Folder Browser & Grouping Table Builder (`fia_get_user_files()`)
# Launches an HTML5 File Organizer inside RStudio's internal window ONLY when
# no non-empty table exists in the workspace or disk cache (or `force = TRUE`).

.fia_list_subdirs <- function(dir_path, max_dirs = 60L) {
  if (!is.character(dir_path) || length(dir_path) != 1L || !dir.exists(dir_path)) {
    return(list(dir = as.character(dir_path)[1L], parent = NULL, subdirs = list()))
  }
  dn <- normalizePath(dir_path, winslash = "/", mustWork = FALSE)
  par <- dirname(dn)
  if (identical(par, dn)) par <- NULL
  entries <- list.dirs(dn, full.names = TRUE, recursive = FALSE)
  if (length(entries) > 0L) {
    bns <- basename(entries)
    keep <- !startsWith(bns, ".")
    entries <- entries[keep]
    bns <- bns[keep]
    ord <- order(.fia_natural_sort_key(bns))
    entries <- utils::head(entries[ord], max_dirs)
    bns <- utils::head(bns[ord], max_dirs)
    subs <- lapply(seq_along(entries), function(i) list(name = bns[i], path = entries[i]))
  } else {
    subs <- list()
  }
  list(dir = dn, parent = par, subdirs = subs)
}

.fia_spec_from_ui_payload <- function(payload) {
  dir_val <- as.character(payload$dir %||% ".")
  if (length(dir_val) == 0L || !nzchar(dir_val[1L])) dir_val <- "."

  grp_list <- list()
  if (is.list(payload$grp) && length(payload$grp) > 0L) {
    for (g in payload$grp) {
      nm <- trimws(as.character(g$name %||% ""))
      rl <- as.character(g$rule %||% "")
      if (nzchar(nm) && nzchar(trimws(rl))) {
        grp_list[[nm]] <- rl
      }
    }
  }

  raw_filt <- trimws(as.character(payload$filters %||% ""))
  filt_vec <- if (nzchar(raw_filt)) {
    v <- trimws(strsplit(raw_filt, "[,;\\s]+", perl = TRUE)[[1L]])
    v <- v[nzchar(v)]
    if (length(v) > 0L) v else NULL
  } else NULL

  inc_val <- trimws(as.character(payload$include %||% ""))
  if (!nzchar(inc_val)) inc_val <- NULL
  exc_val <- trimws(as.character(payload$exclude %||% ""))
  if (!nzchar(exc_val)) exc_val <- NULL

  rep_list <- list()
  if (is.list(payload$replace) && length(payload$replace) > 0L) {
    for (rp in payload$replace) {
      fr <- as.character(rp$from %||% "")
      to <- as.character(rp$to %||% "")
      if (nzchar(fr)) rep_list[[fr]] <- to
    }
  }
  if (length(rep_list) == 0L) rep_list <- NULL

  del_val <- as.character(payload$delete %||% "")
  if (length(del_val) == 0L || !nzchar(del_val[1L])) del_val <- NULL

  list(
    dir = dir_val,
    grp = grp_list,
    filters = filt_vec,
    include = inc_val,
    exclude = exc_val,
    replace = rep_list,
    delete = del_val,
    recursive = isTRUE(if (is.null(payload$recursive)) TRUE else payload$recursive),
    match_on = as.character(payload$match_on %||% "filename"),
    drop_unmatched = isTRUE(payload$drop_unmatched %||% FALSE),
    natural_sort = isTRUE(if (is.null(payload$natural_sort)) TRUE else payload$natural_sort),
    sort = isTRUE(if (is.null(payload$sort)) TRUE else payload$sort),
    sample_id = isTRUE(if (is.null(payload$sample_id)) TRUE else payload$sample_id)
  )
}

.fia_eval_files_spec <- function(spec, excluded_paths = character(0)) {
  dt <- fia_image_table(
    dir = spec$dir,
    grp = spec$grp %||% list(),
    filters = spec$filters,
    include = spec$include,
    exclude = spec$exclude,
    replace = spec$replace,
    delete = spec$delete,
    recursive = isTRUE(if (is.null(spec$recursive)) TRUE else spec$recursive),
    match_on = spec$match_on %||% "filename",
    drop_unmatched = isTRUE(spec$drop_unmatched),
    natural_sort = isTRUE(if (is.null(spec$natural_sort)) TRUE else spec$natural_sort),
    sort = isTRUE(if (is.null(spec$sort)) TRUE else spec$sort),
    sample_id = isTRUE(if (is.null(spec$sample_id)) TRUE else spec$sample_id)
  )
  if (length(excluded_paths) > 0L && nrow(dt) > 0L) {
    dt <- dt[!(path %in% excluded_paths)]
  }
  r_call <- .fia_format_image_table_call(
    dir = spec$dir, grp = spec$grp %||% list(), filters = spec$filters,
    include = spec$include, exclude = spec$exclude, replace = spec$replace,
    delete = spec$delete, recursive = isTRUE(if (is.null(spec$recursive)) TRUE else spec$recursive),
    match_on = spec$match_on %||% "filename", drop_unmatched = isTRUE(spec$drop_unmatched),
    natural_sort = isTRUE(if (is.null(spec$natural_sort)) TRUE else spec$natural_sort),
    sort = isTRUE(if (is.null(spec$sort)) TRUE else spec$sort),
    sample_id = isTRUE(if (is.null(spec$sample_id)) TRUE else spec$sample_id)
  )
  spec_out <- spec
  spec_out$excluded_paths <- as.character(excluded_paths)
  spec_out$r_call <- r_call
  attr(dt, "fia_files_spec") <- spec_out
  dt
}

# Testable live preview handler called by POST /api/preview
.fia_preview_user_files <- function(payload, max_preview_rows = 500L) {
  spec <- .fia_spec_from_ui_payload(payload)
  nav <- .fia_list_subdirs(spec$dir[1L])
  res <- tryCatch({
    dt <- .fia_eval_files_spec(spec)
    r_call <- attr(dt, "fia_files_spec")$r_call
    grp_cols <- names(spec$grp)
    na_count <- 0L
    for (gc in grp_cols) {
      if (gc %in% names(dt)) na_count <- na_count + sum(is.na(dt[[gc]]))
    }
    nr <- nrow(dt)
    sub_dt <- if (nr > max_preview_rows) dt[seq_len(max_preview_rows)] else dt
    cols <- names(sub_dt)
    rows <- if (nrow(sub_dt) > 0L) {
      lapply(seq_len(nrow(sub_dt)), function(i) {
        vals <- lapply(cols, function(cn) {
          v <- sub_dt[[cn]][i]
          if (is.na(v)) NULL else if (is.factor(v)) as.character(v) else v
        })
        list(path = as.character(sub_dt$path[i]), cells = vals)
      })
    } else list()

    list(
      ok = TRUE,
      dir = nav$dir,
      parent_dir = nav$parent,
      subdirs = nav$subdirs,
      total_rows = nr,
      truncated = nr > max_preview_rows,
      na_count = na_count,
      cols = as.list(cols),
      grp_cols = as.list(grp_cols),
      rows = rows,
      r_call = r_call
    )
  }, error = function(e) {
    list(
      ok = FALSE,
      dir = nav$dir,
      parent_dir = nav$parent,
      subdirs = nav$subdirs,
      error = conditionMessage(e)
    )
  })
  res
}

.fia_write_files_cache <- function(dt, cache_path) {
  spec <- attr(dt, "fia_files_spec") %||% list()
  dir.create(dirname(cache_path), showWarnings = FALSE, recursive = TRUE)
  # Store both the full reproducible spec and materialized rows/col_types for fast lossless reload!
  col_types <- vapply(dt, function(col) {
    if (is.ordered(col)) "ordered_factor"
    else if (is.factor(col)) "factor"
    else if (is.integer(col)) "integer"
    else if (is.numeric(col)) "numeric"
    else if (is.logical(col)) "logical"
    else "character"
  }, character(1))
  col_levels <- lapply(dt, function(col) if (is.factor(col)) as.list(levels(col)) else NULL)
  cols_data <- lapply(dt, function(col) {
    v <- if (is.factor(col)) as.character(col) else col
    as.list(v)
  })
  payload <- list(
    schema = "rfia_files_v1",
    saved_at = format(Sys.time(), "%Y-%m-%dT%H:%M:%S%z"),
    spec = spec,
    col_names = as.list(names(dt)),
    col_types = as.list(col_types),
    col_levels = col_levels,
    cols = cols_data
  )
  txt <- jsonlite::toJSON(payload, auto_unbox = TRUE, pretty = TRUE, digits = NA, null = "null", na = "null")
  writeLines(as.character(txt), cache_path, useBytes = TRUE)
  invisible(cache_path)
}

.fia_read_files_cache <- function(cache_path) {
  raw <- jsonlite::fromJSON(cache_path, simplifyVector = FALSE)
  if (!is.list(raw) || !is.list(raw$cols)) stop("Invalid rfia files cache: ", cache_path)
  col_names <- unlist(raw$col_names, use.names = FALSE)
  out_cols <- list()
  for (cn in col_names) {
    ctype <- as.character(raw$col_types[[cn]] %||% "character")
    raw_v <- raw$cols[[cn]]
    if (length(raw_v) == 0L) {
      out_cols[[cn]] <- switch(ctype, integer = integer(0), numeric = numeric(0), logical = logical(0), character(0))
      next
    }
    if (ctype == "integer") {
      out_cols[[cn]] <- vapply(raw_v, function(z) if (is.null(z)) NA_integer_ else as.integer(z), integer(1))
    } else if (ctype == "numeric") {
      out_cols[[cn]] <- vapply(raw_v, function(z) if (is.null(z)) NA_real_ else as.numeric(z), numeric(1))
    } else if (ctype == "logical") {
      out_cols[[cn]] <- vapply(raw_v, function(z) if (is.null(z)) NA else as.logical(z), logical(1))
    } else {
      chr_v <- vapply(raw_v, function(z) if (is.null(z)) NA_character_ else as.character(z), character(1))
      if (ctype %in% c("factor", "ordered_factor")) {
        lvls <- unlist(raw$col_levels[[cn]], use.names = FALSE)
        out_cols[[cn]] <- factor(chr_v, levels = lvls, ordered = (ctype == "ordered_factor"))
      } else {
        out_cols[[cn]] <- chr_v
      }
    }
  }
  dt <- data.table::as.data.table(out_cols)
  if (is.list(raw$spec)) attr(dt, "fia_files_spec") <- raw$spec
  dt
}

.fia_native_choose_dir <- function(cur_dir = ".") {
  start_dir <- if (!is.null(cur_dir) && dir.exists(cur_dir)) cur_dir else getwd()
  if (requireNamespace("rstudioapi", quietly = TRUE) &&
      isTRUE(tryCatch(rstudioapi::isAvailable(), error = function(e) FALSE))) {
    chosen <- tryCatch(rstudioapi::selectDirectory(caption = "Select Image Folder", path = start_dir),
                       error = function(e) NULL)
    if (!is.null(chosen) && nzchar(chosen)) return(normalizePath(chosen, winslash = "/", mustWork = FALSE))
    return(NULL)
  }
  if (Sys.info()[["sysname"]] == "Darwin") {
    scpt <- sprintf('POSIX path of (choose folder with prompt "Select Image Folder" default location POSIX file "%s")',
                    gsub('"', '\\"', start_dir, fixed = TRUE))
    chosen <- tryCatch(system2("osascript", c("-e", scpt), stdout = TRUE, stderr = FALSE), error = function(e) character(0))
    if (length(chosen) == 1L && nzchar(chosen)) return(normalizePath(chosen, winslash = "/", mustWork = FALSE))
  }
  NULL
}

.render_user_files_html <- function(init_data, title = "rfia File Organizer") {
  data_json <- as.character(jsonlite::toJSON(init_data, auto_unbox = TRUE, null = "null", na = "null"))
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
         display: flex; flex-wrap: wrap; align-items: center; gap: 7px; font-size: 12px; }
  .bar-top { justify-content: space-between; background: #131c2e; }
  .bar-group { display: flex; flex-wrap: wrap; align-items: center; gap: 6px; }
  .ctx-badge { background: #0f172a; border: 1px solid #334155; border-radius: 5px; padding: 3px 8px;
               font-family: ui-monospace, SFMono-Regular, Menlo, monospace; font-size: 11.5px; color: #93c5fd; }
  .btn { background: #334155; color: #f8fafc; border: 1px solid #475569; border-radius: 4px;
         padding: 4px 9px; cursor: pointer; font-size: 12px; }
  .btn:hover:not(:disabled) { background: #475569; }
  .btn:disabled { opacity: 0.42; cursor: not-allowed; }
  .btn-save { background: #10b981; color: #052e16; border-color: #34d399; font-weight: 700;
              box-shadow: 0 0 0 2px rgba(16,185,129,0.22); }
  .btn-save:hover:not(:disabled) { background: #34d399; color: #022c22; }
  .btn-cancel { background: #1e293b; color: #cbd5e1; border-color: #475569; }
  .btn-cancel:hover { background: #7f1d1d; color: #fff; border-color: #f87171; }
  .btn-mini { padding: 2px 6px; font-size: 11px; }
  .btn-del:hover { background: #be123c; color: #fff; border-color: #fb7185; }
  .chip { background: #0f172a; color: #93c5fd; border: 1px solid #334155; border-radius: 12px;
          padding: 2px 8px; font-size: 11px; cursor: pointer; }
  .chip:hover { background: #1e3a5f; border-color: #38bdf8; color: #fff; }
  .main { flex: 1; display: flex; overflow: hidden; min-height: 0; }
  .side { width: 325px; background: #162033; border-right: 1px solid #334155; padding: 10px;
          overflow-y: auto; display: flex; flex-direction: column; gap: 10px; font-size: 12px; flex-shrink: 0; }
  .sec-title { font-size: 11px; font-weight: 700; text-transform: uppercase; letter-spacing: 0.05em; color: #94a3b8; }
  .row-ctrl { display: flex; align-items: center; justify-content: space-between; gap: 6px; }
  input[type="text"], select { background: #0f172a; color: #e2e8f0; border: 1px solid #475569;
                               border-radius: 4px; padding: 3px 6px; font-size: 12px; }
  input[type="text"]:focus, select:focus { outline: none; border-color: #38bdf8; }
  .rule-row { display: flex; align-items: center; gap: 4px; }
  .hint-txt { font-size: 10.5px; color: #64748b; line-height: 1.35; }
  .content { flex: 1; display: flex; flex-direction: column; min-width: 0; overflow: hidden; }
  .status-bar { background: #131c2e; border-bottom: 1px solid #334155; padding: 6px 10px;
                display: flex; flex-wrap: wrap; align-items: center; justify-content: space-between; gap: 8px; font-size: 12px; }
  .err-box { background: rgba(190,18,60,0.18); border-bottom: 1px solid #f43f5e; color: #fda4af;
             padding: 6px 10px; font-size: 12px; display: none; }
  .tbl-wrap { flex: 1; overflow: auto; }
  table.dt { border-collapse: collapse; width: 100%; font-size: 12px; }
  table.dt th, table.dt td { border-bottom: 1px solid #1e293b; border-right: 1px solid #1e293b;
                             padding: 4px 8px; text-align: left; white-space: nowrap; }
  table.dt th { background: #0f172a; position: sticky; top: 0; color: #93c5fd; z-index: 2; }
  table.dt th.grp-col { color: #34d399; }
  table.dt tr:hover td { background: #1e293b; }
  table.dt tr.unchecked td { opacity: 0.42; }
  .na-cell { background: rgba(245,158,11,0.18); color: #fbbf24; font-style: italic; }
  .path-cell { color: #64748b; font-size: 11px; max-width: 280px; overflow: hidden; text-overflow: ellipsis; }
  .rcall-bar { background: #020617; border-top: 1px solid #334155; padding: 6px 10px;
               font-family: ui-monospace, SFMono-Regular, Menlo, monospace; font-size: 11px; color: #7dd3fc;
               white-space: nowrap; overflow-x: auto; user-select: text; }
  .thumb-box { background: #0f172a; border: 1px solid #334155; border-radius: 6px; padding: 6px;
               display: none; flex-direction: column; gap: 5px; }
  .thumb-box.vis { display: flex; }
  #thumbCanvas { width: 100%; max-height: 170px; object-fit: contain; background: #020617; border-radius: 4px; }
  .toast-msg { position: fixed; bottom: 14px; right: 14px; background: #10b981; color: #052e16; font-weight: 700;
               padding: 6px 12px; border-radius: 6px; font-size: 12px; opacity: 0; pointer-events: none; transition: opacity 0.18s; z-index: 99; }
  .toast-msg.show { opacity: 1; }
  .done-mask { position: fixed; inset: 0; background: rgba(2,6,23,0.88); display: none;
               align-items: center; justify-content: center; z-index: 999; }
  .done-mask.show { display: flex; }
  .done-box { background: #1e293b; border: 1px solid #34d399; border-radius: 10px; padding: 20px 28px;
              text-align: center; max-width: 420px; }
  .done-box.cancel { border-color: #f87171; }
</style>
</head>
<body>
<div class="bar bar-top">
  <div class="bar-group">
    <span id="ctxBadge" class="ctx-badge"></span>
    <span id="sortBadge" style="font-size:11.5px; color:#94a3b8;"></span>
  </div>
  <div class="bar-group">
    <button id="btnCopyCall" class="btn" title="Copy reproducible fia_image_table() R call">Copy R Call</button>
    <button id="btnCancel" class="btn btn-cancel" title="Cancel (Esc)">Cancel (Esc)</button>
    <button id="btnSave" class="btn btn-save" disabled title="Use selected files (Enter)">&#10003; Use 0 Files (Enter)</button>
  </div>
</div>

<div class="bar">
  <span style="color:#94a3b8; font-weight:600;">Folder:</span>
  <input id="dirInput" type="text" style="flex:1; min-width:220px;" />
  <button id="btnGoDir" class="btn btn-mini">Open</button>
  <button id="btnUpDir" class="btn btn-mini" title="Go to parent folder">Up (..)</button>
  <button id="btnBrowseDir" class="btn btn-mini" style="background:#0284c7; border-color:#38bdf8;">Browse...</button>
  <label style="display:flex; align-items:center; gap:4px; cursor:pointer;">
    <input id="cbRecursive" type="checkbox" checked /> Recursive
  </label>
</div>
<div id="subDirBar" class="bar" style="background:#0f172a; padding:4px 10px; display:none;"></div>

<div class="main">
  <div class="side">
    <div class="row-ctrl">
      <span class="sec-title" style="color:#34d399;">Grouping Columns (Sort Order)</span>
      <button id="btnAddGrp" class="btn btn-mini">+ Add</button>
    </div>
    <div id="grpList" style="display:flex; flex-direction:column; gap:5px;"></div>
    <div class="hint-txt">
      Syntax: <code>hand|auto|pump</code>, <code>standard|!standard:lowercase</code>,
      <code>!std=&gt;sample</code>, <code>(\\d+)ng:num</code>, <code>:word</code>,
      <code>:folder</code>, <code>:number</code>, <code>:desc</code>, <code>:drop</code>
    </div>

    <div class="sec-title">Filters</div>
    <div class="row-ctrl"><span>Extensions</span><input id="inFilters" type="text" style="width:185px;" placeholder="png, tif, tiff" /></div>
    <div class="row-ctrl"><span>Include</span><input id="inInclude" type="text" style="width:185px;" placeholder="e.g. day1|day2:i" /></div>
    <div class="row-ctrl"><span>Exclude</span><input id="inExclude" type="text" style="width:185px;" placeholder="e.g. _preview|blank:i" /></div>
    <div class="row-ctrl">
      <span>Match on</span>
      <select id="selMatchOn" style="width:185px;">
        <option value="filename">filename</option>
        <option value="relpath">relpath (subfolders + name)</option>
        <option value="path">full path</option>
      </select>
    </div>
    <div class="row-ctrl">
      <label style="display:flex; align-items:center; gap:5px; cursor:pointer;"><input id="cbDropUnm" type="checkbox" /> Drop unmatched</label>
      <label style="display:flex; align-items:center; gap:5px; cursor:pointer;"><input id="cbNatSort" type="checkbox" checked /> Natural sort</label>
    </div>

    <div class="sec-title">Clean Filenames (Match Only)</div>
    <div class="row-ctrl"><span>Delete</span><input id="inDelete" type="text" style="width:185px;" placeholder="e.g. *&amp;^%" /></div>
    <div class="row-ctrl">
      <span>Replace</span>
      <button id="btnAddRep" class="btn btn-mini">+ Add</button>
    </div>
    <div id="repList" style="display:flex; flex-direction:column; gap:4px;"></div>

    <div id="thumbBox" class="thumb-box">
      <div class="row-ctrl">
        <span id="thumbTitle" class="sec-title" style="text-transform:none; color:#e2e8f0; overflow:hidden; text-overflow:ellipsis;">Preview</span>
        <button id="btnCloseThumb" class="btn btn-mini">&times;</button>
      </div>
      <canvas id="thumbCanvas"></canvas>
    </div>
  </div>

  <div class="content">
    <div class="status-bar">
      <div class="bar-group">
        <span id="summaryTxt" style="font-weight:600;">Scanning...</span>
        <button id="btnSelAll" class="btn btn-mini">Select All</button>
        <button id="btnSelNone" class="btn btn-mini">Select None</button>
      </div>
      <div class="bar-group">
        <input id="inSearch" type="text" style="width:190px;" placeholder="Filter table preview..." />
      </div>
    </div>
    <div id="errBox" class="err-box"></div>
    <div class="tbl-wrap">
      <table class="dt">
        <thead id="tblHead"></thead>
        <tbody id="tblBody"></tbody>
      </table>
    </div>
    <div id="rcallBar" class="rcall-bar"></div>
  </div>
</div>

<div id="toastMsg" class="toast-msg">Copied!</div>
<div id="doneMask" class="done-mask">
  <div id="doneBox" class="done-box">
    <div id="doneTitle" style="font-size:16px; font-weight:700; margin-bottom:6px;"></div>
    <div id="doneSub" style="font-size:12px; color:#94a3b8;"></div>
  </div>
</div>

<script>
const INIT = ', data_json, ';
const st = {
  dir: INIT.dir || ".",
  parentDir: null,
  subdirs: [],
  grp: (INIT.grp || []).map(g => ({ name: g.name || "", rule: g.rule || "" })),
  filters: INIT.filters || "png, tif, tiff",
  include: INIT.include || "",
  exclude: INIT.exclude || "",
  replace: (INIT.replace || []).map(r => ({ from: r.from || "", to: r.to || "" })),
  deleteStr: INIT.delete || "",
  recursive: INIT.recursive !== false,
  matchOn: INIT.match_on || "filename",
  dropUnmatched: !!INIT.drop_unmatched,
  naturalSort: INIT.natural_sort !== false,
  sort: INIT.sort !== false,
  sampleId: INIT.sample_id !== false,
  excludedPaths: new Set(INIT.excluded_paths || []),
  cols: [],
  grpCols: [],
  rows: [],
  totalRows: 0,
  naCount: 0,
  rCall: "",
  search: "",
  previewTimer: null,
  seq: 0,
  submitted: false
};

function showToast(msg) {
  const t = document.getElementById("toastMsg");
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

function buildPayload() {
  return {
    dir: st.dir,
    grp: st.grp,
    filters: st.filters,
    include: st.include,
    exclude: st.exclude,
    replace: st.replace,
    delete: st.deleteStr,
    recursive: st.recursive,
    match_on: st.matchOn,
    drop_unmatched: st.dropUnmatched,
    natural_sort: st.naturalSort,
    sort: st.sort,
    sample_id: st.sampleId
  };
}

function schedulePreview(delay = 140) {
  if (st.previewTimer) clearTimeout(st.previewTimer);
  st.previewTimer = setTimeout(() => { st.previewTimer = null; runPreview(); }, delay);
}

async function runPreview() {
  const mySeq = ++st.seq;
  let res;
  try {
    const resp = await fetch("/api/preview", {
      method: "POST",
      headers: { "Content-Type": "application/json", "X-FIA-Token": INIT.token },
      body: JSON.stringify(buildPayload())
    });
    res = await resp.json();
  } catch (err) {
    if (mySeq !== st.seq) return;
    showError("Server unreachable: " + String(err));
    return;
  }
  if (mySeq !== st.seq) return;
  if (res.dir) { st.dir = res.dir; document.getElementById("dirInput").value = st.dir; }
  st.parentDir = res.parent_dir || null;
  st.subdirs = res.subdirs || [];
  renderSubDirs();

  if (!res.ok) {
    showError(res.error || "Preview error");
    return;
  }
  showError("");
  st.cols = res.cols || [];
  st.grpCols = res.grp_cols || [];
  st.rows = res.rows || [];
  st.totalRows = res.total_rows || 0;
  st.naCount = res.na_count || 0;
  st.rCall = res.r_call || "";
  renderTable();
}

function showError(msg) {
  const el = document.getElementById("errBox");
  if (msg) { el.style.display = "block"; el.textContent = msg; }
  else { el.style.display = "none"; el.textContent = ""; }
}

function renderSubDirs() {
  const bar = document.getElementById("subDirBar");
  document.getElementById("btnUpDir").disabled = !st.parentDir;
  if (!st.subdirs || st.subdirs.length === 0) {
    bar.style.display = "none"; bar.innerHTML = ""; return;
  }
  bar.style.display = "flex";
  bar.innerHTML = "";
  const lbl = document.createElement("span");
  lbl.style.color = "#64748b"; lbl.textContent = "Subfolders:";
  bar.appendChild(lbl);
  for (const sd of st.subdirs) {
    const b = document.createElement("button");
    b.className = "chip";
    b.textContent = sd.name + "/";
    b.onclick = () => { st.dir = sd.path; document.getElementById("dirInput").value = st.dir; runPreview(); };
    bar.appendChild(b);
  }
}

function renderGrpEditor() {
  const box = document.getElementById("grpList");
  box.innerHTML = "";
  if (st.grp.length === 0) {
    const m = document.createElement("div");
    m.style.color = "#64748b"; m.textContent = "No grouping columns yet. Click + Add.";
    box.appendChild(m);
    return;
  }
  st.grp.forEach((g, idx) => {
    const row = document.createElement("div"); row.className = "rule-row";
    const nm = document.createElement("input"); nm.type = "text"; nm.placeholder = "col";
    nm.style.width = "76px"; nm.value = g.name;
    nm.oninput = () => { g.name = nm.value; schedulePreview(); };

    const rl = document.createElement("input"); rl.type = "text"; rl.placeholder = "hand|auto:lowercase";
    rl.style.flex = "1"; rl.style.minWidth = "0"; rl.value = g.rule;
    rl.oninput = () => { g.rule = rl.value; schedulePreview(); };

    const up = document.createElement("button"); up.className = "btn btn-mini"; up.innerHTML = "&#9650;";
    up.title = "Move up (higher sort priority)"; up.disabled = idx === 0;
    up.onclick = () => {
      const tmp = st.grp[idx - 1]; st.grp[idx - 1] = st.grp[idx]; st.grp[idx] = tmp;
      renderGrpEditor(); schedulePreview(20);
    };

    const dn = document.createElement("button"); dn.className = "btn btn-mini"; dn.innerHTML = "&#9660;";
    dn.title = "Move down (lower sort priority)"; dn.disabled = idx === st.grp.length - 1;
    dn.onclick = () => {
      const tmp = st.grp[idx + 1]; st.grp[idx + 1] = st.grp[idx]; st.grp[idx] = tmp;
      renderGrpEditor(); schedulePreview(20);
    };

    const del = document.createElement("button"); del.className = "btn btn-mini btn-del"; del.innerHTML = "&times;";
    del.title = "Remove group";
    del.onclick = () => { st.grp.splice(idx, 1); renderGrpEditor(); schedulePreview(20); };

    row.appendChild(nm); row.appendChild(rl); row.appendChild(up); row.appendChild(dn); row.appendChild(del);
    box.appendChild(row);
  });
}

function renderRepEditor() {
  const box = document.getElementById("repList");
  box.innerHTML = "";
  st.replace.forEach((rp, idx) => {
    const row = document.createElement("div"); row.className = "rule-row";
    const fr = document.createElement("input"); fr.type = "text"; fr.placeholder = "from";
    fr.style.flex = "1"; fr.style.minWidth = "0"; fr.value = rp.from;
    fr.oninput = () => { rp.from = fr.value; schedulePreview(); };
    const ar = document.createElement("span"); ar.style.color = "#64748b"; ar.innerHTML = "&rarr;";
    const to = document.createElement("input"); to.type = "text"; to.placeholder = "to";
    to.style.flex = "1"; to.style.minWidth = "0"; to.value = rp.to;
    to.oninput = () => { rp.to = to.value; schedulePreview(); };
    const del = document.createElement("button"); del.className = "btn btn-mini btn-del"; del.innerHTML = "&times;";
    del.onclick = () => { st.replace.splice(idx, 1); renderRepEditor(); schedulePreview(20); };
    row.appendChild(fr); row.appendChild(ar); row.appendChild(to); row.appendChild(del);
    box.appendChild(row);
  });
}

function selectedCount() {
  let c = 0;
  for (const r of st.rows) if (!st.excludedPaths.has(r.path)) c++;
  return c;
}

function updateSaveBtn() {
  const nSel = selectedCount();
  const btn = document.getElementById("btnSave");
  btn.innerHTML = "&#10003; Use " + nSel + " File" + (nSel === 1 ? "" : "s") + " (Enter)";
  btn.disabled = nSel === 0 || st.submitted;
  const naTxt = st.naCount > 0 ? ("  |  " + st.naCount + " unmatched NA") : "";
  document.getElementById("summaryTxt").textContent = st.totalRows + " matched  |  " + nSel + " selected" + naTxt;
}

function renderTable() {
  const sortCols = [...st.grpCols, "folder", "filename"];
  document.getElementById("sortBadge").textContent = "Sort: " + sortCols.join(" -> ");
  document.getElementById("rcallBar").textContent = st.rCall;

  const thead = document.getElementById("tblHead");
  thead.innerHTML = "";
  const htr = document.createElement("tr");
  const thChk = document.createElement("th"); thChk.style.width = "28px"; htr.appendChild(thChk);
  const thEye = document.createElement("th"); thEye.style.width = "30px"; htr.appendChild(thEye);
  const grpSet = new Set(st.grpCols);
  for (const c of st.cols) {
    const th = document.createElement("th");
    th.textContent = c;
    if (grpSet.has(c)) th.className = "grp-col";
    htr.appendChild(th);
  }
  thead.appendChild(htr);

  const q = st.search.trim().toLowerCase();
  const tbody = document.getElementById("tblBody");
  tbody.innerHTML = "";

  for (const r of st.rows) {
    if (q) {
      const hay = r.cells.map(v => v === null ? "" : String(v)).join(" ").toLowerCase();
      if (!hay.includes(q)) continue;
    }
    const tr = document.createElement("tr");
    const checked = !st.excludedPaths.has(r.path);
    if (!checked) tr.className = "unchecked";

    const tdChk = document.createElement("td");
    const cb = document.createElement("input"); cb.type = "checkbox"; cb.checked = checked;
    cb.onchange = () => {
      if (cb.checked) st.excludedPaths.delete(r.path);
      else st.excludedPaths.add(r.path);
      tr.classList.toggle("unchecked", !cb.checked);
      updateSaveBtn();
    };
    tdChk.appendChild(cb);
    tr.appendChild(tdChk);

    const tdEye = document.createElement("td");
    const eye = document.createElement("button"); eye.className = "btn btn-mini";
    eye.textContent = "Img"; eye.title = "Quick thumbnail preview";
    eye.onclick = () => loadThumb(r.path);
    tdEye.appendChild(eye);
    tr.appendChild(tdEye);

    r.cells.forEach((v, ci) => {
      const td = document.createElement("td");
      const cn = st.cols[ci];
      if (v === null || v === undefined) {
        td.textContent = "NA";
        if (grpSet.has(cn)) td.className = "na-cell";
      } else {
        td.textContent = String(v);
        if (cn === "path") { td.className = "path-cell"; td.title = String(v); }
      }
      tr.appendChild(td);
    });
    tbody.appendChild(tr);
  }
  updateSaveBtn();
}

async function loadThumb(pathStr) {
  const box = document.getElementById("thumbBox");
  const title = document.getElementById("thumbTitle");
  box.classList.add("vis");
  title.textContent = "Loading...";
  try {
    const resp = await fetch("/api/thumb", {
      method: "POST",
      headers: { "Content-Type": "application/json", "X-FIA-Token": INIT.token },
      body: JSON.stringify({ path: pathStr })
    });
    const res = await resp.json();
    if (!res.ok || !res.image) { title.textContent = res.error || "Preview failed"; return; }
    const im = res.image;
    title.textContent = pathStr.split("/").pop() + " (" + im.orig_width + "x" + im.orig_height + ")";
    const bin = atob(im.b64);
    const u8 = new Uint8Array(bin.length);
    for (let i = 0; i < bin.length; i++) u8[i] = bin.charCodeAt(i);
    const cv = document.getElementById("thumbCanvas");
    cv.width = im.width; cv.height = im.height;
    const ctx = cv.getContext("2d");
    const imgData = ctx.createImageData(im.width, im.height);
    const d = imgData.data;
    const n = im.width * im.height;
    if (im.kind === "rgb8") {
      for (let i = 0; i < n; i++) {
        d[i*4] = u8[i*3]; d[i*4+1] = u8[i*3+1]; d[i*4+2] = u8[i*3+2]; d[i*4+3] = 255;
      }
    } else if (im.kind === "f32") {
      const f32 = new Float32Array(u8.buffer, u8.byteOffset, u8.byteLength / 4);
      const lo = im.min, span = Math.max(im.max - lo, 1e-6);
      for (let i = 0; i < n; i++) {
        const g = Math.max(0, Math.min(255, Math.round((f32[i] - lo) / span * 255)));
        d[i*4] = g; d[i*4+1] = g; d[i*4+2] = g; d[i*4+3] = 255;
      }
    } else {
      for (let i = 0; i < n; i++) {
        const g = u8[i] ? 255 : 0;
        d[i*4] = g; d[i*4+1] = g; d[i*4+2] = g; d[i*4+3] = 255;
      }
    }
    ctx.putImageData(imgData, 0, 0);
  } catch (e) {
    title.textContent = String(e);
  }
}

function showDone(title, sub, isCancel) {
  document.getElementById("doneTitle").textContent = title;
  document.getElementById("doneSub").textContent = sub;
  document.getElementById("doneBox").classList.toggle("cancel", !!isCancel);
  document.getElementById("doneMask").classList.add("show");
}

async function submitSave() {
  if (st.submitted || selectedCount() === 0) return;
  st.submitted = true;
  updateSaveBtn();
  const excluded = [...st.excludedPaths];
  try {
    await fetch("/api/save", {
      method: "POST",
      headers: { "Content-Type": "application/json", "X-FIA-Token": INIT.token },
      body: JSON.stringify({ spec: buildPayload(), excluded_paths: excluded })
    });
    showDone("File List Ready!", "Returning " + selectedCount() + " files to R. You can close this window.", false);
    setTimeout(() => { try { window.close(); } catch (e) {} }, 250);
  } catch (err) {
    st.submitted = false; updateSaveBtn(); showError(String(err));
  }
}

async function submitCancel() {
  if (st.submitted) return;
  st.submitted = true;
  try {
    await fetch("/api/cancel", {
      method: "POST",
      headers: { "Content-Type": "application/json", "X-FIA-Token": INIT.token },
      body: "{}"
    });
  } catch (e) {}
  showDone("Cancelled", "Returning to R. You can close this window.", true);
  setTimeout(() => { try { window.close(); } catch (e) {} }, 250);
}

// Bindings
document.getElementById("ctxBadge").textContent = "Files: " + INIT.name;
document.getElementById("dirInput").value = st.dir;
document.getElementById("inFilters").value = st.filters;
document.getElementById("inInclude").value = st.include;
document.getElementById("inExclude").value = st.exclude;
document.getElementById("inDelete").value = st.deleteStr;
document.getElementById("selMatchOn").value = st.matchOn;
document.getElementById("cbRecursive").checked = st.recursive;
document.getElementById("cbDropUnm").checked = st.dropUnmatched;
document.getElementById("cbNatSort").checked = st.naturalSort;

document.getElementById("btnGoDir").onclick = () => { st.dir = document.getElementById("dirInput").value; runPreview(); };
document.getElementById("dirInput").onkeydown = e => { if (e.key === "Enter") { st.dir = e.target.value; runPreview(); } };
document.getElementById("btnUpDir").onclick = () => { if (st.parentDir) { st.dir = st.parentDir; document.getElementById("dirInput").value = st.dir; runPreview(); } };
document.getElementById("btnBrowseDir").onclick = async () => {
  try {
    const resp = await fetch("/api/browse", {
      method: "POST",
      headers: { "Content-Type": "application/json", "X-FIA-Token": INIT.token },
      body: JSON.stringify({ dir: st.dir })
    });
    const res = await resp.json();
    if (res.ok && res.dir) { st.dir = res.dir; document.getElementById("dirInput").value = st.dir; runPreview(); }
  } catch (e) {}
};
document.getElementById("cbRecursive").onchange = e => { st.recursive = e.target.checked; runPreview(); };
document.getElementById("inFilters").oninput = e => { st.filters = e.target.value; schedulePreview(); };
document.getElementById("inInclude").oninput = e => { st.include = e.target.value; schedulePreview(); };
document.getElementById("inExclude").oninput = e => { st.exclude = e.target.value; schedulePreview(); };
document.getElementById("inDelete").oninput = e => { st.deleteStr = e.target.value; schedulePreview(); };
document.getElementById("selMatchOn").onchange = e => { st.matchOn = e.target.value; runPreview(); };
document.getElementById("cbDropUnm").onchange = e => { st.dropUnmatched = e.target.checked; runPreview(); };
document.getElementById("cbNatSort").onchange = e => { st.naturalSort = e.target.checked; runPreview(); };
document.getElementById("inSearch").oninput = e => { st.search = e.target.value; renderTable(); };

document.getElementById("btnAddGrp").onclick = () => {
  st.grp.push({ name: "grp" + (st.grp.length + 1), rule: "" });
  renderGrpEditor();
};
document.getElementById("btnAddRep").onclick = () => {
  st.replace.push({ from: "", to: "" });
  renderRepEditor();
};
document.getElementById("btnSelAll").onclick = () => { st.excludedPaths.clear(); renderTable(); };
document.getElementById("btnSelNone").onclick = () => { for (const r of st.rows) st.excludedPaths.add(r.path); renderTable(); };
document.getElementById("btnCloseThumb").onclick = () => document.getElementById("thumbBox").classList.remove("vis");
document.getElementById("btnCopyCall").onclick = () => { if (st.rCall) copyClip(st.rCall, "Copied fia_image_table() call!"); };
document.getElementById("btnSave").onclick = submitSave;
document.getElementById("btnCancel").onclick = submitCancel;

window.addEventListener("keydown", e => {
  const tag = (e.target && e.target.tagName) ? e.target.tagName.toLowerCase() : "";
  if (e.key === "Escape") { e.preventDefault(); submitCancel(); return; }
  if (tag === "input" || tag === "select" || tag === "textarea") return;
  if (e.key === "Enter") { e.preventDefault(); submitSave(); }
});

renderGrpEditor();
renderRepEditor();
runPreview();
</script>
</body>
</html>')
}

#' Interactively Browse, Filter, and Group Image Files into a Cached `data.table`
#'
#' Drop right at the top of an analysis script just like `fia_get_user_roi()`:
#' opens an interactive HTML5 File Organizer inside RStudio's internal window
#' **only** when:
#' 1. No non-empty `data.table` named `name` already exists in the calling workspace
#'    (`parent.frame()`) **AND** no cached `<files_dir>/<name>.files.json` exists on disk, **OR**
#' 2. `force = TRUE` is explicitly passed (pre-loading your previous folder, rules,
#'    and unchecked rows so you can tweak without starting over!).
#'
#' Features a native RStudio/OS folder picker (**Browse...**), clickable subfolder chips,
#' live-editable `filters`, `include`, `exclude`, `delete`, `replace`, and reorderable
#' (`Up`/`Down`) `grp` sort-order rules with instant live `data.table` preview, amber
#' highlights on unmatched `NA` cells, per-row checkboxes, thumbnail peek, and 1-click
#' **Copy R Call**!
#'
#' @param name Character identifier for this file set (checked in `parent.frame()` and
#'   used as `<files_dir>/<name>.files.json` cache filename).
#' @param dir Initial folder path (default `"."`).
#' @param grp Named list of grouping shorthand rules (passed to `fia_image_table()`).
#'   List order defines the primary row sort order.
#' @param filters Case-insensitive extension whitelist (default `c("png", "tif", "tiff")`).
#' @param include Optional shorthand include filter.
#' @param exclude Optional shorthand exclude filter.
#' @param replace Optional named list/vector of match-string replacements.
#' @param delete Optional characters/tokens deleted from match string.
#' @param recursive Logical; scan subfolders recursively (default `TRUE`).
#' @param match_on Default target for matching (`"filename"`, `"relpath"`, or `"path"`).
#' @param unmatched Fill value for unmatched group entries (default `NA_character_`).
#' @param drop_unmatched Logical; drop rows where any `grp` column is `NA`.
#' @param natural_sort Logical; natural numeric sorting on `folder` and `filename`.
#' @param sort Logical; sort rows by `names(grp)` then `folder`, `filename`.
#' @param sample_id Logical; include unique `sample_id` column (default `TRUE`).
#' @param force Logical; if `TRUE`, always opens the interactive UI (pre-loaded with
#'   your saved spec/exclusions if available) and overwrites the cache on Save.
#' @param save Logical; if `TRUE` (default), caches the selected table & rules to
#'   `<files_dir>/<name>.files.json` so subsequent runs & R restarts skip the UI.
#' @param files_dir Cache directory (defaults to `getOption("rfia.files_dir")` or
#'   `file.path(getwd(), "rfia_files")`).
#' @param assign Logical; if `TRUE`, also assigns the resulting `data.table` to `name`
#'   in `parent.frame()`. Default `FALSE` (standard R `dt <- fia_get_user_files(...)`).
#' @param viewer Where to open the UI: `"window"` (default -- RStudio internal window),
#'   `"dialog"`, `"pane"`, or `"browser"`.
#' @return A grouped, sorted `data.table` (identical structure to `fia_image_table()`,
#'   with `attr(dt, "fia_files_spec")` containing the exact config and `r_call`).
#' @export
fia_get_user_files <- function(name = "files",
                               dir = ".",
                               grp = list(),
                               filters = c("png", "tif", "tiff"),
                               include = NULL,
                               exclude = NULL,
                               replace = NULL,
                               delete = NULL,
                               recursive = TRUE,
                               match_on = c("filename", "relpath", "path"),
                               unmatched = NA_character_,
                               drop_unmatched = FALSE,
                               natural_sort = TRUE,
                               sort = TRUE,
                               sample_id = TRUE,
                               force = FALSE,
                               save = TRUE,
                               files_dir = NULL,
                               assign = FALSE,
                               viewer = getOption("rfia.viewer", "window")) {
  caller_env <- parent.frame()
  match_on <- match.arg(match_on)
  if (!is.character(name) || length(name) != 1L || !nzchar(name)) {
    stop("`name` must be a non-empty character string")
  }

  eff_dir <- files_dir %||% getOption("rfia.files_dir", NULL)
  if (is.null(eff_dir) && isTRUE(save)) eff_dir <- file.path(getwd(), "rfia_files")
  cache_path <- if (isTRUE(save) && !is.null(eff_dir) && nzchar(eff_dir)) {
    file.path(eff_dir, paste0(.sanitize_roi_token(name, "files"), ".files.json"))
  } else NULL

  # 1. Fast path: existing non-empty data.table in workspace (`parent.frame()`)
  existing_dt <- NULL
  if (exists(name, envir = caller_env, inherits = FALSE)) {
    cand <- get(name, envir = caller_env, inherits = FALSE)
    if ((data.table::is.data.table(cand) || is.data.frame(cand)) && nrow(cand) > 0L) {
      existing_dt <- data.table::as.data.table(cand)
      attr(existing_dt, "fia_files_spec") <- attr(cand, "fia_files_spec")
      if (!isTRUE(force)) return(existing_dt)
    }
  }

  # 2. Fast path: existing JSON cache on disk
  if (is.null(existing_dt) && !is.null(cache_path) && file.exists(cache_path)) {
    existing_dt <- .fia_read_files_cache(cache_path)
    if (!isTRUE(force) && nrow(existing_dt) > 0L) {
      if (isTRUE(assign)) assign(name, existing_dt, envir = caller_env)
      return(existing_dt)
    }
  }

  # 3. Launch synchronous interactive File Organizer UI
  if (!requireNamespace("httpuv", quietly = TRUE)) {
    stop("The `httpuv` package is required for interactive fia_get_user_files(). Install it via install.packages('httpuv').")
  }

  # Merge any previously saved spec when force = TRUE (explicit call args take priority)
  prev_spec <- if (!is.null(existing_dt)) attr(existing_dt, "fia_files_spec") else NULL
  eff_dir_init <- if (!missing(dir) || is.null(prev_spec$dir)) dir else prev_spec$dir
  eff_grp <- if (!missing(grp) || is.null(prev_spec$grp)) grp else prev_spec$grp
  eff_filt <- if (!missing(filters) || is.null(prev_spec$filters)) filters else prev_spec$filters
  eff_inc <- if (!missing(include) || is.null(prev_spec$include)) include else prev_spec$include
  eff_exc <- if (!missing(exclude) || is.null(prev_spec$exclude)) exclude else prev_spec$exclude
  eff_rep <- if (!missing(replace) || is.null(prev_spec$replace)) replace else prev_spec$replace
  eff_del <- if (!missing(delete) || is.null(prev_spec$delete)) delete else prev_spec$delete
  eff_rec <- if (!missing(recursive) || is.null(prev_spec$recursive)) recursive else prev_spec$recursive
  eff_mo <- if (!missing(match_on) || is.null(prev_spec$match_on)) match_on else prev_spec$match_on
  eff_du <- if (!missing(drop_unmatched) || is.null(prev_spec$drop_unmatched)) drop_unmatched else prev_spec$drop_unmatched
  eff_ns <- if (!missing(natural_sort) || is.null(prev_spec$natural_sort)) natural_sort else prev_spec$natural_sort
  prev_excl <- if (is.list(prev_spec) && !is.null(prev_spec$excluded_paths)) as.character(unlist(prev_spec$excluded_paths)) else character(0)

  grp_rows <- if (length(eff_grp) > 0L) {
    lapply(names(eff_grp), function(k) {
      v <- eff_grp[[k]]
      rl <- if (is.character(v)) paste(v, collapse = "|") else ""
      list(name = k, rule = rl)
    })
  } else list()

  rep_rows <- if (!is.null(eff_rep) && length(eff_rep) > 0L) {
    lapply(names(eff_rep), function(k) list(from = k, to = as.character(eff_rep[[k]])[1L]))
  } else list()

  token <- .fia_random_token()
  init_data <- list(
    token = token,
    name = name,
    dir = normalizePath(as.character(eff_dir_init)[1L], winslash = "/", mustWork = FALSE),
    grp = grp_rows,
    filters = if (is.null(eff_filt)) "" else paste(as.character(eff_filt), collapse = ", "),
    include = if (is.null(eff_inc)) "" else paste(as.character(eff_inc), collapse = "|"),
    exclude = if (is.null(eff_exc)) "" else paste(as.character(eff_exc), collapse = "|"),
    replace = rep_rows,
    delete = if (is.null(eff_del)) "" else paste(as.character(eff_del), collapse = ""),
    recursive = isTRUE(eff_rec),
    match_on = as.character(eff_mo),
    drop_unmatched = isTRUE(eff_du),
    natural_sort = isTRUE(eff_ns),
    sort = isTRUE(sort),
    sample_id = isTRUE(sample_id),
    excluded_paths = as.list(prev_excl)
  )

  html <- .render_user_files_html(init_data, title = sprintf("rfia Files: %s", name))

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
      if (method == "POST" && path %in% c("/api/preview", "/api/browse", "/api/thumb", "/api/save", "/api/cancel")) {
        hdr_tok <- req$HTTP_X_FIA_TOKEN %||% ""
        if (!identical(hdr_tok, token)) {
          return(list(status = 403L, headers = list("Content-Type" = "application/json"), body = '{"ok":false}'))
        }
        body_raw <- req$rook.input$read_lines()
        body_txt <- paste(body_raw, collapse = "\n")
        if (path == "/api/preview") {
          p_obj <- tryCatch(jsonlite::fromJSON(body_txt, simplifyVector = FALSE), error = function(e) list())
          out <- .fia_preview_user_files(p_obj)
          return(list(
            status = 200L,
            headers = list("Content-Type" = "application/json; charset=utf-8", "Cache-Control" = "no-store"),
            body = as.character(jsonlite::toJSON(out, auto_unbox = TRUE, null = "null", na = "null"))
          ))
        }
        if (path == "/api/browse") {
          p_obj <- tryCatch(jsonlite::fromJSON(body_txt, simplifyVector = FALSE), error = function(e) list())
          chosen <- .fia_native_choose_dir(p_obj$dir %||% ".")
          out <- list(ok = !is.null(chosen), dir = chosen)
          return(list(
            status = 200L,
            headers = list("Content-Type" = "application/json; charset=utf-8"),
            body = as.character(jsonlite::toJSON(out, auto_unbox = TRUE, null = "null"))
          ))
        }
        if (path == "/api/thumb") {
          p_obj <- tryCatch(jsonlite::fromJSON(body_txt, simplifyVector = FALSE), error = function(e) list())
          tp <- as.character(p_obj$path %||% "")
          out <- tryCatch({
            if (!nzchar(tp) || !file.exists(tp)) stop("File not found")
            imgs <- .serialize_image_entry("thumb", tp, max_dim = 240L)
            list(ok = TRUE, image = imgs[[1L]])
          }, error = function(e) list(ok = FALSE, error = conditionMessage(e)))
          return(list(
            status = 200L,
            headers = list("Content-Type" = "application/json; charset=utf-8"),
            body = as.character(jsonlite::toJSON(out, auto_unbox = TRUE, null = "null"))
          ))
        }
        if (path == "/api/save") {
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
  message(sprintf("fia_get_user_files(): Waiting for file selection '%s' (press Esc to cancel)...", name))
  .fia_open_viewer(url, viewer = viewer, title = sprintf("rfia Files: %s", name),
                   width = 1180L, height = 760L, is_url = TRUE)

  while (!done) {
    httpuv::service(50L)
  }
  for (k in 1:4) httpuv::service(25L)

  if (identical(res_status, "saved")) {
    final_spec <- .fia_spec_from_ui_payload(res_payload$spec %||% list())
    excl <- as.character(unlist(res_payload$excluded_paths %||% list(), use.names = FALSE))
    dt_out <- .fia_eval_files_spec(final_spec, excluded_paths = excl)
    if (isTRUE(save) && !is.null(cache_path)) {
      .fia_write_files_cache(dt_out, cache_path)
    }
    if (isTRUE(assign)) assign(name, dt_out, envir = caller_env)
    return(dt_out)
  }

  if (!is.null(existing_dt)) {
    message(sprintf("fia_get_user_files(): Cancelled -- keeping existing file table '%s'.", name))
    return(existing_dt)
  }
  stop("File selection cancelled by user")
}
