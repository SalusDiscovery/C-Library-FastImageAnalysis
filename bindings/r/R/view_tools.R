# Interactive Non-Blocking HTML5 Tool Browser & Workflow Wiring Explorer (`fia_view_tools()`)
# Opens inside RStudio's Viewer pane (matching `fia_inspect()`'s dark slate aesthetic)
# with live search, module/type/currency filters, drill-down wiring cards, expandable
# `opts<json>` default tables, clickable `-> Next tools` chaining, and live `wf = wf` wiring.

.fia_json_safe_script <- function(obj) {
  js <- jsonlite::toJSON(obj, auto_unbox = TRUE, null = "null", na = "null")
  gsub("</", "<\\/", js, fixed = TRUE)
}

.fia_build_tools_viewer_payload <- function(type = "workflow",
                                            header = NULL,
                                            accepts = NULL,
                                            returns = NULL,
                                            wf = NULL,
                                            tool_names = NULL) {
  cat_obj <- .fia_load_catalog()
  tools_list <- cat_obj$all_tools %||% cat_obj$autogen_tools
  schemas <- cat_obj$struct_schemas %||% list()

  wf_outs <- if (!is.null(wf)) .fia_collect_wf_outputs(wf) else list()
  wf_payload <- if (!is.null(wf)) {
    wf_nm <- if (inherits(wf, "fia_workflow")) unclass(wf)$name else "workflow"
    list(
      name = wf_nm,
      outputs = lapply(wf_outs, function(o) {
        list(path = o$path, type = o$type, step = o$step, step_index = o$step_index, doc = o$doc)
      })
    )
  } else {
    NULL
  }

  # Enrich every tool with nested return sub_fields and optional wf_matches per parameter
  enriched_tools <- lapply(tools_list, function(t) {
    params_out <- lapply(t$params_detailed %||% list(), function(p) {
      wf_matches <- if (length(wf_outs) > 0L) {
        ms <- .fia_match_param_outputs(wf_outs, p)
        as.list(vapply(ms, function(m) m$path, character(1)))
      } else {
        list()
      }
      list(
        name = as.character(p$name %||% ""),
        type = as.character(p$type %||% ""),
        default = if (is.null(p$default)) NULL else as.character(p$default),
        required = isTRUE(p$required),
        config_struct = if (!is.null(p$config_struct) && nzchar(p$config_struct)) as.character(p$config_struct) else NULL,
        wf_matches = wf_matches
      )
    })

    rfields_out <- lapply(t$return_fields %||% list(), function(f) {
      ct <- as.character(f$cpp_type %||% "")
      sub_f <- if (nzchar(ct) && ct %in% names(schemas)) {
        lapply(schemas[[ct]]$fields %||% list(), function(sf) {
          list(
            name = as.character(sf$name %||% ""),
            type = as.character(sf$type %||% ""),
            doc  = as.character(sf$doc %||% "")
          )
        })
      } else {
        list()
      }
      list(
        name = as.character(f$name %||% ""),
        type = as.character(f$type %||% ""),
        doc  = as.character(f$doc %||% ""),
        sub_fields = sub_f
      )
    })

    list(
      r_name = as.character(t$r_name %||% ""),
      cpp_name = as.character(t$cpp_name %||% ""),
      header = as.character(t$header %||% ""),
      type = as.character(t$type %||% "workflow"),
      doc = as.character(t$doc %||% ""),
      inputs_sig = as.character(t$inputs_sig %||% ""),
      primary_input_type = as.character(t$primary_input_type %||% ""),
      return_tag = as.character(t$return_tag %||% t$return_type %||% ""),
      params = params_out,
      return_fields = rfields_out
    )
  })

  # Sort by header then r_name for predictable grouping
  ord <- order(
    vapply(enriched_tools, function(x) x$header, character(1)),
    vapply(enriched_tools, function(x) x$r_name, character(1))
  )
  enriched_tools <- enriched_tools[ord]

  # Normalize accepts filter if user passed an R object or wf$step ref
  accepts_str <- if (is.null(accepts)) {
    ""
  } else if (is.character(accepts) && length(accepts) == 1L) {
    accepts
  } else {
    .fia_infer_value_tag(accepts)
  }

  # Compact config struct schemas for expandable opts<json> panels
  cfg_schemas <- list()
  for (sn in names(schemas)) {
    sc <- schemas[[sn]]
    cfg_schemas[[sn]] <- lapply(sc$fields %||% list(), function(f) {
      def_v <- f$default
      def_str <- if (is.null(def_v)) {
        "NULL"
      } else if (is.logical(def_v)) {
        if (isTRUE(def_v)) "TRUE" else "FALSE"
      } else if (is.character(def_v)) {
        paste0('"', def_v, '"')
      } else {
        paste(def_v, collapse = ", ")
      }
      list(
        name = as.character(f$name %||% ""),
        type = as.character(f$type %||% ""),
        default = def_str,
        doc = as.character(f$doc %||% "")
      )
    })
  }

  # Resolve partial header filter like "signal" -> "signal.hpp" if unambiguous
  hdr_str <- as.character(header %||% "")
  if (nzchar(hdr_str)) {
    all_hdrs <- unique(vapply(enriched_tools, function(x) x$header, character(1)))
    if (!(hdr_str %in% all_hdrs)) {
      hits <- all_hdrs[grepl(hdr_str, all_hdrs, ignore.case = TRUE)]
      if (length(hits) == 1L) hdr_str <- hits[1L]
    }
  }

  list(
    tools = enriched_tools,
    struct_schemas = cfg_schemas,
    workflow = wf_payload,
    initial = list(
      type = as.character(type),
      header = hdr_str,
      accepts = as.character(accepts_str %||% ""),
      returns = as.character(returns %||% ""),
      tool_names = if (is.null(tool_names)) list() else as.list(as.character(tool_names))
    )
  )
}

.render_view_tools_html <- function(payload) {
  json_str <- .fia_json_safe_script(payload)

  paste0(
'<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="utf-8" />
<meta name="viewport" content="width=device-width, initial-scale=1" />
<title>rfia Tools Browser</title>
<style>
  :root {
    --bg: #0b1120;
    --panel: #111827;
    --panel2: #162033;
    --border: #24324a;
    --text: #e2e8f0;
    --muted: #94a3b8;
    --accent: #38bdf8;
    --accent-bg: rgba(56, 189, 248, 0.14);
    --green: #34d399;
    --green-bg: rgba(52, 211, 153, 0.14);
    --amber: #fbbf24;
    --amber-bg: rgba(251, 191, 36, 0.14);
    --purple: #c084fc;
    --purple-bg: rgba(192, 132, 252, 0.14);
    --rose: #fb7185;
    --rose-bg: rgba(251, 113, 133, 0.14);
    --indigo: #818cf8;
    --indigo-bg: rgba(129, 140, 248, 0.15);
    --mono: ui-monospace, SFMono-Regular, Menlo, Monaco, Consolas, monospace;
    --sans: -apple-system, BlinkMacSystemFont, "Segoe UI", Roboto, Helvetica, Arial, sans-serif;
  }
  * { box-sizing: border-box; }
  html, body {
    margin: 0; padding: 0; height: 100%; overflow: hidden;
    background: var(--bg); color: var(--text); font-family: var(--sans); font-size: 13px;
  }
  .app { display: flex; flex-direction: column; height: 100vh; }

  /* Top toolbar */
  .topbar {
    background: var(--panel); border-bottom: 1px solid var(--border);
    padding: 8px 12px; display: flex; flex-direction: column; gap: 7px; flex-shrink: 0;
  }
  .row { display: flex; align-items: center; gap: 8px; flex-wrap: wrap; }
  .brand { font-weight: 700; font-size: 14px; color: #f8fafc; letter-spacing: 0.2px; display: flex; align-items: center; gap: 6px; }
  .brand .dot { width: 8px; height: 8px; border-radius: 50%; background: var(--accent); display: inline-block; }
  .count-badge { font-size: 11px; color: var(--muted); background: var(--panel2); border: 1px solid var(--border); padding: 2px 7px; border-radius: 99px; }

  .search-wrap { position: relative; flex: 1; min-width: 180px; max-width: 420px; }
  .search-wrap input {
    width: 100%; background: var(--bg); color: var(--text); border: 1px solid var(--border);
    border-radius: 6px; padding: 5px 26px 5px 9px; font-size: 12.5px; outline: none;
  }
  .search-wrap input:focus { border-color: var(--accent); }
  .search-wrap .clear-x {
    position: absolute; right: 7px; top: 50%; transform: translateY(-50%);
    color: var(--muted); cursor: pointer; font-size: 13px; display: none; user-select: none;
  }
  .search-wrap .clear-x.vis { display: block; }

  .seg { display: inline-flex; background: var(--bg); border: 1px solid var(--border); border-radius: 6px; overflow: hidden; }
  .seg button {
    background: transparent; color: var(--muted); border: none; padding: 4px 9px;
    font-size: 11.5px; cursor: pointer; transition: background 0.12s;
  }
  .seg button:hover { color: var(--text); }
  .seg button.active { background: var(--accent-bg); color: var(--accent); font-weight: 600; }

  select.sel {
    background: var(--bg); color: var(--text); border: 1px solid var(--border);
    border-radius: 6px; padding: 4px 8px; font-size: 12px; outline: none;
  }
  .btn {
    background: var(--panel2); color: var(--text); border: 1px solid var(--border);
    border-radius: 5px; padding: 4px 8px; font-size: 11.5px; cursor: pointer;
    display: inline-flex; align-items: center; gap: 4px;
  }
  .btn:hover { border-color: var(--accent); color: #fff; }
  .btn.primary { background: var(--accent-bg); border-color: rgba(56,189,248,0.45); color: var(--accent); font-weight: 600; }
  .btn.sm { padding: 2px 7px; font-size: 11px; }

  /* Currency & workflow strips */
  .chip-row { display: flex; align-items: center; gap: 5px; flex-wrap: wrap; }
  .chip-label { font-size: 11px; color: var(--muted); font-weight: 600; text-transform: uppercase; letter-spacing: 0.4px; }
  .chip {
    border: 1px solid var(--border); background: var(--bg); color: var(--muted);
    border-radius: 99px; padding: 2px 8px; font-size: 11px; font-family: var(--mono);
    cursor: pointer; transition: all 0.12s; white-space: nowrap;
  }
  .chip:hover { border-color: var(--accent); color: var(--text); }
  .chip.active { background: var(--accent-bg); border-color: var(--accent); color: var(--accent); font-weight: 600; }
  .wf-strip {
    display: flex; align-items: center; gap: 5px; overflow-x: auto; padding-bottom: 2px;
    border-top: 1px dashed var(--border); padding-top: 6px;
  }
  .wf-strip::-webkit-scrollbar { height: 5px; }
  .wf-strip::-webkit-scrollbar-thumb { background: var(--border); border-radius: 3px; }
  .banner {
    background: var(--indigo-bg); border: 1px solid rgba(129,140,248,0.4); color: #c7d2fe;
    padding: 4px 10px; border-radius: 6px; font-size: 12px; display: none;
    align-items: center; justify-content: space-between; gap: 8px;
  }
  .banner.vis { display: flex; }

  /* Master-Detail split */
  .main { display: flex; flex: 1; min-height: 0; overflow: hidden; }
  .list-pane {
    width: 43%; min-width: 280px; border-right: 1px solid var(--border);
    overflow-y: auto; background: var(--bg); padding: 6px;
  }
  .detail-pane {
    flex: 1; overflow-y: auto; background: var(--panel); padding: 14px 16px;
  }
  .back-btn { display: none; margin-bottom: 10px; }

  @media (max-width: 780px) {
    .list-pane { width: 100%; border-right: none; }
    .detail-pane { display: none; width: 100%; }
    .main.show-detail .list-pane { display: none; }
    .main.show-detail .detail-pane { display: block; }
    .main.show-detail .back-btn { display: inline-flex; }
  }

  /* Group headers & tool items */
  .grp-hdr {
    position: sticky; top: -6px; z-index: 2; background: rgba(11, 17, 32, 0.94);
    backdrop-filter: blur(4px); padding: 5px 8px; margin: 6px 0 3px 0;
    font-size: 11px; font-weight: 700; color: var(--accent); text-transform: uppercase;
    letter-spacing: 0.6px; border-bottom: 1px solid var(--border);
    display: flex; justify-content: space-between;
  }
  .tool-card {
    padding: 7px 9px; border-radius: 6px; border: 1px solid transparent;
    cursor: pointer; margin-bottom: 3px; transition: background 0.1s, border-color 0.1s;
  }
  .tool-card:hover { background: var(--panel); border-color: var(--border); }
  .tool-card.selected { background: var(--panel2); border-color: var(--accent); }
  .tc-top { display: flex; align-items: center; justify-content: space-between; gap: 6px; }
  .tc-name { font-family: var(--mono); font-weight: 600; font-size: 12.5px; color: #f8fafc; word-break: break-word; }
  .tc-meta { display: flex; gap: 4px; align-items: center; flex-shrink: 0; }
  .tc-doc { font-size: 11.5px; color: var(--muted); margin-top: 2px; white-space: nowrap; overflow: hidden; text-overflow: ellipsis; }
  .tc-flow { display: flex; align-items: center; gap: 5px; margin-top: 4px; flex-wrap: wrap; }
  .arrow { color: var(--muted); font-size: 11px; }

  /* Currency badges */
  .badge {
    display: inline-block; font-family: var(--mono); font-size: 10.5px;
    padding: 1px 6px; border-radius: 4px; border: 1px solid transparent; line-height: 1.4;
    max-width: 100%; overflow: hidden; text-overflow: ellipsis; vertical-align: middle;
  }
  .b-img   { background: var(--accent-bg); color: var(--accent); border-color: rgba(56,189,248,0.3); }
  .b-mask  { background: var(--green-bg);  color: var(--green);  border-color: rgba(52,211,153,0.3); }
  .b-roi   { background: var(--amber-bg);  color: var(--amber);  border-color: rgba(251,191,36,0.3); }
  .b-vec   { background: var(--purple-bg); color: var(--purple); border-color: rgba(192,132,252,0.3); }
  .b-json  { background: var(--rose-bg);   color: var(--rose);   border-color: rgba(251,113,133,0.3); }
  .b-mat   { background: var(--indigo-bg); color: var(--indigo); border-color: rgba(129,140,248,0.3); }
  .b-muted { background: var(--panel2);    color: var(--muted);  border-color: var(--border); }
  .b-low   { background: rgba(148,163,184,0.12); color: #cbd5e1; border-color: rgba(148,163,184,0.28); font-size: 10px; }
  .b-req   { background: rgba(251,113,133,0.14); color: #fda4af; border-color: rgba(251,113,133,0.3); font-size: 10px; }

  /* Detail sections */
  .det-title { font-family: var(--mono); font-size: 16px; font-weight: 700; color: #fff; margin: 0 0 6px 0; word-break: break-word; }
  .det-sub { display: flex; gap: 6px; align-items: center; flex-wrap: wrap; margin-bottom: 10px; }
  .det-cpp { font-family: var(--mono); font-size: 11px; color: var(--muted); }
  .det-doc { color: #cbd5e1; line-height: 1.5; margin-bottom: 14px; font-size: 13px; }
  .sec-hdr {
    font-size: 11px; font-weight: 700; color: var(--muted); text-transform: uppercase;
    letter-spacing: 0.6px; margin: 16px 0 7px 0; display: flex; align-items: center; justify-content: space-between;
  }
  .code-box {
    background: var(--bg); border: 1px solid var(--border); border-radius: 6px;
    padding: 8px 10px; font-family: var(--mono); font-size: 12px; color: #e2e8f0;
    white-space: pre-wrap; word-break: break-word; line-height: 1.45;
  }
  .code-actions { display: flex; gap: 6px; margin-top: 6px; flex-wrap: wrap; }

  table.tbl { width: 100%; border-collapse: collapse; font-size: 12px; }
  table.tbl th {
    text-align: left; font-size: 10.5px; text-transform: uppercase; letter-spacing: 0.4px;
    color: var(--muted); border-bottom: 1px solid var(--border); padding: 5px 6px;
  }
  table.tbl td { border-bottom: 1px solid rgba(36, 50, 74, 0.55); padding: 6px; vertical-align: top; }
  table.tbl td.mono { font-family: var(--mono); color: #f8fafc; white-space: nowrap; }
  .wf-pick {
    display: inline-block; font-family: var(--mono); font-size: 11px;
    padding: 1px 6px; margin: 2px 3px 0 0; border-radius: 4px;
    background: var(--green-bg); border: 1px solid rgba(52,211,153,0.35); color: var(--green);
    cursor: pointer;
  }
  .wf-pick:hover { background: rgba(52,211,153,0.28); color: #fff; }
  .wf-pick.chosen { background: var(--green); color: #052e16; font-weight: 700; }

  details.opts-box {
    margin-top: 12px; background: var(--bg); border: 1px solid var(--border);
    border-radius: 6px; padding: 8px 10px;
  }
  details.opts-box summary {
    cursor: pointer; font-weight: 600; color: var(--rose); font-size: 12.5px;
    display: flex; align-items: center; justify-content: space-between; list-style: none;
  }
  details.opts-box summary::-webkit-details-marker { display: none; }
  .sub-list { margin: 4px 0 0 12px; padding-left: 8px; border-left: 2px solid var(--border); }
  .sub-item { margin: 3px 0; font-size: 11.5px; }

  .toast {
    position: fixed; bottom: 16px; right: 16px; background: #10b981; color: #052e16;
    font-weight: 700; padding: 6px 12px; border-radius: 6px; font-size: 12px;
    opacity: 0; pointer-events: none; transition: opacity 0.18s; z-index: 99;
  }
  .toast.show { opacity: 1; }
  .empty { padding: 28px 16px; text-align: center; color: var(--muted); }
</style>
</head>
<body>
<div class="app">
  <div class="topbar">
    <div class="row">
      <div class="brand"><span class="dot"></span>rfia Tools</div>
      <span class="count-badge" id="countBadge"></span>
      <div class="search-wrap">
        <input id="searchBox" type="text" placeholder="Search tools, docs, params, $fields...  (press /)" autocomplete="off" />
        <span class="clear-x" id="clearSearch" title="Clear search">&times;</span>
      </div>
      <div class="seg" id="typeSeg">
        <button data-type="workflow">Workflow</button>
        <button data-type="low_level">Low-level</button>
        <button data-type="all">All</button>
      </div>
      <select class="sel" id="headerSel"><option value="">All Headers</option></select>
      <label style="font-size:11.5px;color:var(--muted);display:inline-flex;align-items:center;gap:4px;cursor:pointer;">
        <input type="checkbox" id="groupChk" checked /> Group
      </label>
      <button class="btn" id="resetBtn">Reset</button>
    </div>

    <div class="chip-row">
      <div class="seg" id="currDirSeg">
        <button data-dir="accepts" class="active">Accepts</button>
        <button data-dir="returns">Returns</button>
      </div>
      <div id="currChips" class="chip-row"></div>
    </div>

    <div class="wf-strip" id="wfStrip" style="display:none;"></div>
    <div class="banner" id="chainBanner">
      <span id="chainText"></span>
      <button class="btn sm" id="clearChainBtn">Clear Filter</button>
    </div>
  </div>

  <div class="main" id="mainWrap">
    <div class="list-pane" id="listPane"></div>
    <div class="detail-pane" id="detailPane">
      <div class="empty">Select a tool on the left to inspect its full wiring card, parameters, <code>opts&lt;json&gt;</code> keys, and outputs.</div>
    </div>
  </div>
</div>
<div class="toast" id="toast">Copied!</div>

<script>
const DATA = ', json_str, ';

const CURRENCIES = [
  { id: "fia_image",   label: "fia_image" },
  { id: "fia_mask",    label: "fia_mask" },
  { id: "fia_labels",  label: "fia_labels" },
  { id: "fia_roi",     label: "fia_roi" },
  { id: "vec<num>",    label: "vec<num>" },
  { id: "dt(",         label: "dt(...)" },
  { id: "matrix(3x3)", label: "matrix(3x3)" },
  { id: "c(x,y)",      label: "c(x,y)" },
  { id: "json",        label: "json" }
];

const state = {
  type: DATA.initial.type || "workflow",
  header: DATA.initial.header || "",
  search: "",
  currDir: DATA.initial.returns ? "returns" : "accepts",
  currFilter: DATA.initial.returns || DATA.initial.accepts || "",
  toolNamesFilter: (DATA.initial.tool_names && DATA.initial.tool_names.length) ? new Set(DATA.initial.tool_names) : null,
  chainLabel: (DATA.initial.tool_names && DATA.initial.tool_names.length)
    ? ("Showing " + DATA.initial.tool_names.length + " compatible next tools") : "",
  activeWfOutput: "",
  groupByHeader: true,
  selectedTool: null,
  chosenArgs: {}
};

function esc(s) {
  return String(s == null ? "" : s)
    .replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;").replace(/"/g, "&quot;");
}

function badgeClass(t) {
  const s = String(t || "").toLowerCase();
  if (s.includes("fia_image")) return "b-img";
  if (s.includes("fia_mask") || s.includes("fia_labels")) return "b-mask";
  if (s.includes("fia_roi")) return "b-roi";
  if (s.includes("matrix(")) return "b-mat";
  if (s.includes("vec<") || s.startsWith("dt(") || s.includes("c(x,y")) return "b-vec";
  if (s.startsWith("json") || s.startsWith("list")) return "b-json";
  return "b-muted";
}

function shortTag(t) {
  const s = String(t || "");
  if (s.length <= 36) return s;
  if (s.startsWith("json(")) return "json(...)";
  if (s.startsWith("list(")) return "list(...)";
  if (s.startsWith("dt(")) return "dt(...)";
  return s.slice(0, 34) + "...";
}

function currencyMatches(query, target) {
  const q = String(query || "").toLowerCase().trim();
  const t = String(target || "").toLowerCase().trim();
  if (!q) return true;
  if (!t) return false;
  if (q === "fia_image" || q === "fia_image(1ch)") return t.includes("fia_image");
  if (q === "fia_mask") return t.includes("fia_mask");
  if (q === "fia_labels") return t.includes("fia_labels");
  if (q === "fia_roi" || q === "fia_roi_set") return t.includes("fia_roi");
  if (q === "matrix(3x3)" || q === "matrix(3x3)<num>") return t.includes("matrix(3x3)");
  if (q === "vec<num>") return t.includes("vec<num>") || t.includes("vec<int>");
  if (q === "dt(" || q === "dt") return t.includes("dt(");
  if (q === "c(x,y)" || q === "c(x,y)<num>") return t.includes("c(x,y");
  if (q === "json") return t.startsWith("json") || t.includes("<json") || t === "json";
  return t.includes(q);
}

function toolAcceptsCurrency(tool, curr) {
  if (!curr) return true;
  if (currencyMatches(curr, tool.primary_input_type)) return true;
  for (let i = 0; i < tool.params.length; i++) {
    const p = tool.params[i];
    if (p.config_struct) continue;
    if (i === 0 || p.required) {
      if (currencyMatches(curr, p.type)) return true;
    }
  }
  return false;
}

function toolReturnsCurrency(tool, curr) {
  if (!curr) return true;
  if (currencyMatches(curr, tool.return_tag)) return true;
  for (const f of (tool.return_fields || [])) {
    if (currencyMatches(curr, f.type)) return true;
  }
  return false;
}

function countNextTools(curr) {
  if (!curr) return 0;
  let n = 0;
  for (const t of DATA.tools) {
    if (state.type !== "all" && t.type !== state.type) continue;
    if (toolAcceptsCurrency(t, curr)) n++;
  }
  return n;
}

function filteredTools() {
  const q = state.search.toLowerCase().trim();
  return DATA.tools.filter(t => {
    if (state.toolNamesFilter && !state.toolNamesFilter.has(t.r_name)) return false;
    if (state.type !== "all" && t.type !== state.type) return false;
    if (state.header && !t.header.toLowerCase().includes(state.header.toLowerCase())) return false;
    if (state.currFilter) {
      if (state.currDir === "accepts" && !toolAcceptsCurrency(t, state.currFilter)) return false;
      if (state.currDir === "returns" && !toolReturnsCurrency(t, state.currFilter)) return false;
    }
    if (q) {
      const hay = [
        t.r_name, t.cpp_name, t.header, t.doc, t.inputs_sig, t.return_tag,
        ...(t.params || []).map(p => p.name + " " + p.type),
        ...(t.return_fields || []).map(f => f.name + " " + f.type + " " + f.doc)
      ].join(" ").toLowerCase();
      if (!hay.includes(q)) return false;
    }
    return true;
  });
}

function copyText(txt, label) {
  const done = () => {
    const el = document.getElementById("toast");
    el.textContent = label || "Copied!";
    el.classList.add("show");
    setTimeout(() => el.classList.remove("show"), 1300);
  };
  if (navigator.clipboard && navigator.clipboard.writeText) {
    navigator.clipboard.writeText(txt).then(done).catch(() => fallbackCopy(txt, done));
  } else {
    fallbackCopy(txt, done);
  }
}
function fallbackCopy(txt, cb) {
  const ta = document.createElement("textarea");
  ta.value = txt; ta.style.position = "fixed"; ta.style.opacity = "0";
  document.body.appendChild(ta); ta.select();
  try { document.execCommand("copy"); } catch(e) {}
  document.body.removeChild(ta);
  cb();
}

function buildCallSnippet(tool, asStep) {
  const args = [];
  const chosen = state.chosenArgs[tool.r_name] || {};
  for (const p of (tool.params || [])) {
    if (chosen[p.name]) {
      args.push(p.name + " = " + chosen[p.name]);
    } else if (p.required) {
      const defMatch = (p.wf_matches && p.wf_matches.length) ? p.wf_matches[0] : "...";
      args.push(p.name + " = " + defMatch);
    }
  }
  const callStr = tool.r_name + "(" + args.join(", ") + ")";
  if (!asStep) return callStr;
  const sid = tool.r_name.replace(/^fia_/, "");
  return `fia_step("${sid}", ${callStr})`;
}

function renderTopControls() {
  // Type counts
  const wfCount = DATA.tools.filter(t => t.type === "workflow").length;
  const llCount = DATA.tools.filter(t => t.type === "low_level").length;
  document.querySelectorAll("#typeSeg button").forEach(b => {
    const tp = b.dataset.type;
    if (tp === "workflow") b.textContent = `Workflow (${wfCount})`;
    if (tp === "low_level") b.textContent = `Low-level (${llCount})`;
    if (tp === "all") b.textContent = `All (${DATA.tools.length})`;
    b.classList.toggle("active", tp === state.type);
  });

  // Header dropdown
  const hdrCounts = {};
  DATA.tools.forEach(t => { hdrCounts[t.header] = (hdrCounts[t.header] || 0) + 1; });
  const sel = document.getElementById("headerSel");
  sel.innerHTML = `<option value="">All Headers (${Object.keys(hdrCounts).length})</option>` +
    Object.keys(hdrCounts).sort().map(h =>
      `<option value="${esc(h)}"${h === state.header ? " selected" : ""}>${esc(h)} (${hdrCounts[h]})</option>`
    ).join("");

  // Currency chips
  const cc = document.getElementById("currChips");
  cc.innerHTML = CURRENCIES.map(c =>
    `<button class="chip${state.currFilter === c.id ? " active" : ""}" data-curr="${esc(c.id)}">${esc(c.label)}</button>`
  ).join("");
  cc.querySelectorAll(".chip").forEach(b => {
    b.onclick = () => {
      state.toolNamesFilter = null;
      state.chainLabel = "";
      state.activeWfOutput = "";
      state.currFilter = (state.currFilter === b.dataset.curr) ? "" : b.dataset.curr;
      renderAll();
    };
  });

  document.querySelectorAll("#currDirSeg button").forEach(b => {
    b.classList.toggle("active", b.dataset.dir === state.currDir);
  });

  // Optional workflow output strip
  const wfStrip = document.getElementById("wfStrip");
  if (DATA.workflow && DATA.workflow.outputs && DATA.workflow.outputs.length) {
    wfStrip.style.display = "flex";
    const items = DATA.workflow.outputs.filter(o => o.type && o.type !== "unknown" && !o.path.startsWith("input$"));
    wfStrip.innerHTML = `<span class="chip-label">wf "${esc(DATA.workflow.name)}":</span>` +
      items.map(o =>
        `<button class="chip${state.activeWfOutput === o.path ? " active" : ""}" data-wfp="${esc(o.path)}" data-wft="${esc(o.type)}" title="Filter tools accepting ${esc(o.path)} <${esc(o.type)}>">${esc(o.path)} <span style="opacity:.65">&lt;${esc(shortTag(o.type))}&gt;</span></button>`
      ).join("");
    wfStrip.querySelectorAll(".chip").forEach(b => {
      b.onclick = () => {
        if (state.activeWfOutput === b.dataset.wfp) {
          state.activeWfOutput = ""; state.currFilter = ""; state.chainLabel = "";
        } else {
          state.toolNamesFilter = null;
          state.activeWfOutput = b.dataset.wfp;
          state.currDir = "accepts";
          state.currFilter = b.dataset.wft;
          state.chainLabel = `Tools accepting wf output ${b.dataset.wfp} <${b.dataset.wft}>`;
        }
        renderAll();
      };
    });
  }

  // Banner
  const ban = document.getElementById("chainBanner");
  if (state.chainLabel) {
    document.getElementById("chainText").textContent = state.chainLabel;
    ban.classList.add("vis");
  } else {
    ban.classList.remove("vis");
  }
}

function renderList() {
  const list = filteredTools();
  document.getElementById("countBadge").textContent = `${list.length} / ${DATA.tools.length}`;
  const pane = document.getElementById("listPane");

  if (!list.length) {
    pane.innerHTML = `<div class="empty">No tools match the current filters.<br/><button class="btn" style="margin-top:8px" onclick="resetFilters()">Reset Filters</button></div>`;
    return;
  }

  if (!state.selectedTool || !list.some(t => t.r_name === state.selectedTool)) {
    state.selectedTool = list[0].r_name;
  }

  let html = "";
  if (state.groupByHeader) {
    const groups = new Map();
    for (const t of list) {
      if (!groups.has(t.header)) groups.set(t.header, []);
      groups.get(t.header).push(t);
    }
    for (const [hdr, items] of groups.entries()) {
      html += `<div class="grp-hdr"><span>${esc(hdr)}</span><span>${items.length}</span></div>`;
      for (const t of items) html += renderToolRow(t);
    }
  } else {
    const sorted = [...list].sort((a, b) => a.r_name.localeCompare(b.r_name));
    for (const t of sorted) html += renderToolRow(t);
  }
  pane.innerHTML = html;

  pane.querySelectorAll(".tool-card").forEach(el => {
    el.onclick = () => {
      state.selectedTool = el.dataset.name;
      document.getElementById("mainWrap").classList.add("show-detail");
      renderListSelection();
      renderDetail();
    };
  });
}

function renderToolRow(t) {
  const sel = t.r_name === state.selectedTool ? " selected" : "";
  const pin = t.primary_input_type || "(none)";
  const ret = shortTag(t.return_tag);
  return `<div class="tool-card${sel}" data-name="${esc(t.r_name)}">
    <div class="tc-top">
      <span class="tc-name">${esc(t.r_name)}</span>
      <span class="tc-meta">
        ${t.type === "low_level" ? `<span class="badge b-low">low-level</span>` : ""}
        ${!state.groupByHeader ? `<span class="badge b-muted">${esc(t.header)}</span>` : ""}
      </span>
    </div>
    ${t.doc ? `<div class="tc-doc">${esc(t.doc)}</div>` : ""}
    <div class="tc-flow">
      <span class="badge ${badgeClass(pin)}">${esc(shortTag(pin))}</span>
      <span class="arrow">&rarr;</span>
      <span class="badge ${badgeClass(t.return_tag)}">${esc(ret)}</span>
    </div>
  </div>`;
}

function renderListSelection() {
  document.querySelectorAll(".tool-card").forEach(el => {
    el.classList.toggle("selected", el.dataset.name === state.selectedTool);
  });
}

function renderDetail() {
  const pane = document.getElementById("detailPane");
  const tool = DATA.tools.find(t => t.r_name === state.selectedTool);
  if (!tool) {
    pane.innerHTML = `<div class="empty">Select a tool to inspect its wiring card.</div>`;
    return;
  }

  const chosen = state.chosenArgs[tool.r_name] || {};
  const hasWf = !!(DATA.workflow && DATA.workflow.outputs && DATA.workflow.outputs.length);

  // Inputs table rows
  let cfgStructs = [];
  const paramRows = (tool.params || []).map(p => {
    if (p.config_struct && !cfgStructs.includes(p.config_struct)) cfgStructs.push(p.config_struct);
    const reqBadge = p.required
      ? `<span class="badge b-req">required</span>`
      : `<span class="badge b-muted">${p.default != null ? ("= " + esc(p.default)) : "optional"}</span>`;

    let wfCell = "";
    if (hasWf) {
      if (p.config_struct) {
        wfCell = `<td><span style="color:var(--muted);font-size:11px">use <code>fia_opts(${esc(tool.r_name)})</code></span></td>`;
      } else if (p.wf_matches && p.wf_matches.length) {
        const activePick = chosen[p.name] || (p.required ? p.wf_matches[0] : "");
        const chips = p.wf_matches.slice(0, 8).map(m =>
          `<span class="wf-pick${activePick === m ? " chosen" : ""}" data-param="${esc(p.name)}" data-val="${esc(m)}" title="Click to wire into fia_step() template">${esc(m)}</span>`
        ).join("");
        const more = p.wf_matches.length > 8 ? ` <span style="color:var(--muted);font-size:11px">+${p.wf_matches.length - 8}</span>` : "";
        wfCell = `<td>${chips}${more}</td>`;
      } else {
        wfCell = `<td><span style="color:var(--muted);font-size:11px">&mdash;</span></td>`;
      }
    }

    return `<tr>
      <td class="mono">${esc(p.name)}</td>
      <td><span class="badge ${badgeClass(p.type)}">${esc(p.type)}</span></td>
      <td>${reqBadge}</td>
      ${wfCell}
    </tr>`;
  }).join("");

  // Expandable opts<json> sections
  const optsHtml = cfgStructs.map(cs => {
    const fields = DATA.struct_schemas[cs] || [];
    const rows = fields.map(f =>
      `<tr>
        <td class="mono">${esc(f.name)}</td>
        <td><span class="badge ${badgeClass(f.type)}">${esc(f.type)}</span></td>
        <td class="mono" style="color:var(--amber)">${esc(f.default)}</td>
        <td style="color:var(--muted)">${esc(f.doc)}</td>
      </tr>`
    ).join("");
    return `<details class="opts-box">
      <summary>
        <span>&#9656; Advanced JSON options: <code>${esc(cs)}</code> (${fields.length} keys)</span>
        <button class="btn sm copy-opts-inline">Copy fia_opts()</button>
      </summary>
      <div style="margin-top:8px;overflow-x:auto;">
        <table class="tbl">
          <thead><tr><th>Key</th><th>Type</th><th>Default</th><th>Description</th></tr></thead>
          <tbody>${rows}</tbody>
        </table>
      </div>
    </details>`;
  }).join("");

  // Outputs & $fields table
  const retNextCount = countNextTools(tool.return_tag);
  const retNextBtn = (retNextCount > 0 && !tool.return_tag.startsWith("json(") && !tool.return_tag.startsWith("list("))
    ? `<button class="btn sm primary" data-next-curr="${esc(tool.return_tag)}" data-next-lbl="${esc(tool.r_name + "() output")}">&rarr; Next tools (${retNextCount})</button>`
    : "";

  const isDt = (tool.return_tag || "").startsWith("dt(");
  const fieldRows = (tool.return_fields || []).map(f => {
    const colVecMap = { num: "vec<num>", int: "vec<int>", lgl: "vec<lgl>", chr: "vec<chr>" };
    const nextCurr = (isDt && colVecMap[f.type]) ? colVecMap[f.type] : f.type;
    const nc = countNextTools(nextCurr);
    const isScalar = !isDt && (["num","int","lgl","chr"].includes(f.type) || (f.type && f.type.charCodeAt(0) === 34));
    const nextBtn = (!isScalar && nc > 0)
      ? `<button class="btn sm primary" data-next-curr="${esc(nextCurr)}" data-next-lbl="${esc(tool.r_name + "() $" + f.name)}">&rarr; Next (${nc})</button>`
      : "";
    const subHtml = (f.sub_fields && f.sub_fields.length)
      ? `<div class="sub-list">` + f.sub_fields.map(sf =>
          `<div class="sub-item"><span class="mono">$${esc(f.name)}$${esc(sf.name)}</span> <span class="badge ${badgeClass(sf.type)}">${esc(sf.type)}</span> <span style="color:var(--muted)">${esc(sf.doc)}</span></div>`
        ).join("") + `</div>`
      : "";
    return `<tr>
      <td class="mono">${isDt ? "" : "$"}${esc(f.name)}</td>
      <td><span class="badge ${badgeClass(f.type)}">${esc(f.type)}</span></td>
      <td style="color:var(--muted)">${esc(f.doc)}${subHtml}</td>
      <td style="text-align:right;white-space:nowrap">${nextBtn}</td>
    </tr>`;
  }).join("");

  const stepSnippet = buildCallSnippet(tool, true);
  const callSnippet = buildCallSnippet(tool, false);

  pane.innerHTML = `
    <button class="btn back-btn" id="backBtn">&larr; Back to Tools</button>
    <h2 class="det-title">${esc(tool.r_name)}()</h2>
    <div class="det-sub">
      <span class="badge b-muted">${esc(tool.header)}</span>
      <span class="badge ${tool.type === "workflow" ? "b-img" : "b-low"}">${esc(tool.type)}</span>
      ${tool.cpp_name ? `<span class="det-cpp">C++: ${esc(tool.cpp_name)}</span>` : ""}
    </div>
    ${tool.doc ? `<div class="det-doc">${esc(tool.doc)}</div>` : ""}

    <div class="sec-hdr">
      <span>Quick Copy</span>
      <span style="font-weight:400;text-transform:none;font-size:11px">Run <code>?${esc(tool.r_name)}</code> in R for full help</span>
    </div>
    <div class="code-box" id="snippetBox">${esc(stepSnippet)}</div>
    <div class="code-actions">
      <button class="btn primary" id="copyStepBtn">Copy fia_step()</button>
      <button class="btn" id="copyCallBtn">Copy Call</button>
      ${cfgStructs.length ? `<button class="btn" id="copyOptsBtn">Copy fia_opts()</button>` : ""}
    </div>

    <div class="sec-hdr"><span>Inputs (${(tool.params || []).length})</span></div>
    ${(tool.params && tool.params.length) ? `
      <table class="tbl">
        <thead><tr><th>Param</th><th>Currency</th><th>Default</th>${hasWf ? "<th>Compatible wf Outputs (click to wire)</th>" : ""}</tr></thead>
        <tbody>${paramRows}</tbody>
      </table>` : `<div style="color:var(--muted)">(no parameters)</div>`}
    ${optsHtml}

    <div class="sec-hdr">
      <span>Returns</span>
      ${retNextBtn}
    </div>
    <div style="margin-bottom:8px;"><span class="badge ${badgeClass(tool.return_tag)}" style="font-size:12px;padding:3px 8px;">${esc(tool.return_tag)}</span></div>
    ${(tool.return_fields && tool.return_fields.length) ? `
      <table class="tbl">
        <thead><tr><th>${isDt ? "Column" : "Field"}</th><th>Currency</th><th>Description</th><th></th></tr></thead>
        <tbody>${fieldRows}</tbody>
      </table>` : ""}
  `;

  document.getElementById("backBtn").onclick = () => {
    document.getElementById("mainWrap").classList.remove("show-detail");
  };
  document.getElementById("copyStepBtn").onclick = () => copyText(buildCallSnippet(tool, true), "Copied fia_step()!");
  document.getElementById("copyCallBtn").onclick = () => copyText(buildCallSnippet(tool, false), "Copied R call!");
  const co = document.getElementById("copyOptsBtn");
  if (co) co.onclick = () => copyText(`opts <- fia_opts(${tool.r_name})`, "Copied fia_opts()!");
  pane.querySelectorAll(".copy-opts-inline").forEach(btn => {
    btn.onclick = (e) => {
      e.preventDefault(); e.stopPropagation();
      copyText(`opts <- fia_opts(${tool.r_name})`, "Copied fia_opts()!");
    };
  });

  // Interactive wf output chips
  pane.querySelectorAll(".wf-pick").forEach(chip => {
    chip.onclick = () => {
      if (!state.chosenArgs[tool.r_name]) state.chosenArgs[tool.r_name] = {};
      state.chosenArgs[tool.r_name][chip.dataset.param] = chip.dataset.val;
      renderDetail();
    };
  });

  // -> Next tools buttons
  pane.querySelectorAll("[data-next-curr]").forEach(btn => {
    btn.onclick = () => {
      state.toolNamesFilter = null;
      state.activeWfOutput = "";
      state.currDir = "accepts";
      state.currFilter = btn.dataset.nextCurr;
      state.chainLabel = `Next tools accepting ${btn.dataset.nextLbl} <${btn.dataset.nextCurr}>`;
      document.getElementById("mainWrap").classList.remove("show-detail");
      renderAll();
    };
  });
}

function resetFilters() {
  state.type = "workflow";
  state.header = "";
  state.search = "";
  state.currDir = "accepts";
  state.currFilter = "";
  state.toolNamesFilter = null;
  state.chainLabel = "";
  state.activeWfOutput = "";
  document.getElementById("searchBox").value = "";
  document.getElementById("clearSearch").classList.remove("vis");
  renderAll();
}

function renderAll() {
  renderTopControls();
  renderList();
  renderDetail();
}

// Wire toolbar events
document.querySelectorAll("#typeSeg button").forEach(b => {
  b.onclick = () => { state.type = b.dataset.type; renderAll(); };
});
document.querySelectorAll("#currDirSeg button").forEach(b => {
  b.onclick = () => { state.currDir = b.dataset.dir; renderAll(); };
});
document.getElementById("headerSel").onchange = e => { state.header = e.target.value; renderAll(); };
document.getElementById("groupChk").onchange = e => { state.groupByHeader = e.target.checked; renderList(); };
document.getElementById("resetBtn").onclick = resetFilters;
document.getElementById("clearChainBtn").onclick = () => {
  state.toolNamesFilter = null; state.chainLabel = ""; state.activeWfOutput = ""; state.currFilter = "";
  renderAll();
};

const sb = document.getElementById("searchBox");
const cx = document.getElementById("clearSearch");
sb.oninput = () => {
  state.search = sb.value;
  cx.classList.toggle("vis", sb.value.length > 0);
  renderList();
  renderDetail();
};
cx.onclick = () => { sb.value = ""; state.search = ""; cx.classList.remove("vis"); renderList(); renderDetail(); sb.focus(); };

document.addEventListener("keydown", e => {
  if (e.key === "/" && document.activeElement !== sb) {
    e.preventDefault(); sb.focus(); sb.select(); return;
  }
  if (e.key === "Escape" && document.activeElement === sb) {
    sb.value = ""; state.search = ""; cx.classList.remove("vis"); sb.blur(); renderList(); renderDetail(); return;
  }
  if (document.activeElement === sb) return;
  if (e.key === "ArrowDown" || e.key === "ArrowUp") {
    const list = filteredTools();
    if (!list.length) return;
    const idx = list.findIndex(t => t.r_name === state.selectedTool);
    const next = e.key === "ArrowDown" ? Math.min(list.length - 1, idx + 1) : Math.max(0, idx - 1);
    if (next !== idx) {
      e.preventDefault();
      state.selectedTool = list[next].r_name;
      renderListSelection();
      renderDetail();
      const card = document.querySelector(`.tool-card[data-name="${CSS.escape(state.selectedTool)}"]`);
      if (card) card.scrollIntoView({ block: "nearest" });
    }
  }
});

renderAll();
</script>
</body>
</html>'
  )
}

#' Open Interactive HTML5 Tool Browser & Workflow Wiring Explorer in RStudio Viewer
#'
#' Non-blocking HTML5 companion to `fia_list_tools()` that renders all 140+ `rfia` tools
#' cleanly inside RStudio's Viewer pane with live search, category/header/currency filters,
#' a drill-down wiring card for every tool, expandable `opts<json>` default tables, clickable
#' `-> Next tools` chaining buttons on every output and `$field`, and 1-click Copy buttons.
#'
#' Pass `wf = wf` to also highlight **compatible pre-existing workflow outputs** next to
#' every input parameter as clickable chips that wire straight into the copyable `fia_step()` template!
#'
#' @param type Initial category tab: `"workflow"` (default), `"all"`, or `"low_level"`.
#' @param header Optional initial header filter (e.g. `"signal.hpp"`, `"morphology.hpp"`, `"blob_snap.hpp"`).
#' @param accepts Optional initial currency filter (e.g. `"vec<num>"`, `"fia_mask"`) or a live
#'   R object / `wf$step$field` reference (e.g. `accepts = wf$prof$signal`).
#' @param returns Optional initial return currency filter (e.g. `"fia_mask"`, `"matrix(3x3)"`).
#' @param all Logical shortcut; if `TRUE`, sets `type = "all"`.
#' @param wf Optional `fia_workflow` or `fia_run_result` to enable live per-parameter compatible output chips!
#' @param tool_names Optional character vector of tool names to restrict the initial view (used by `fia_get_next(..., view = TRUE)`).
#' @param viewer Where to display the HTML5 app: `"window"` (default -- RStudio's non-blocking internal pop-up window,
#'   never opens Chrome/Firefox), `"pane"` (RStudio docked Viewer pane), `"dialog"` (RStudio internal dialog),
#'   or `"browser"` (system browser). Controlled globally via `options(rfia.viewer = ...)`.
#' @param open Logical; if `TRUE` (default in interactive sessions), opens in the selected viewer.
#' @return Invisibly returns the path to the generated self-contained HTML5 file.
#' @export
fia_view_tools <- function(type = c("workflow", "all", "low_level"),
                           header = NULL,
                           accepts = NULL,
                           returns = NULL,
                           all = FALSE,
                           wf = NULL,
                           tool_names = NULL,
                           viewer = getOption("rfia.viewer", "window"),
                           open = interactive()) {
  type <- if (isTRUE(all)) "all" else match.arg(type)
  payload <- .fia_build_tools_viewer_payload(
    type = type,
    header = header,
    accepts = accepts,
    returns = returns,
    wf = wf,
    tool_names = tool_names
  )
  html <- .render_view_tools_html(payload)
  tf <- tempfile(pattern = "fia_tools_", fileext = ".html")
  writeLines(html, tf, useBytes = TRUE)

  if (isTRUE(open)) {
    .fia_open_viewer(tf, viewer = viewer, title = "rfia Tools Browser",
                     width = 1180L, height = 780L, is_url = FALSE,
                     html_str = html, static_slot = "tools_server")
  }
  invisible(tf)
}
