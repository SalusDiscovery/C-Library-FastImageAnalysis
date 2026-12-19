# Package startup staleness check, one-command updater, and auto-discovered tool catalog

.fia_read_stamp <- function() {
  p <- system.file("build_stamp.txt", package = "rfia")
  if (!nzchar(p) || !file.exists(p)) return(NULL)
  tryCatch(jsonlite::fromJSON(p), error = function(e) NULL)
}

.fia_newest_cpp_mtime <- function(fia_root) {
  dirs <- file.path(fia_root, c("tools/include", "tools/src", "computers/lfa"))
  dirs <- dirs[dir.exists(dirs)]
  if (length(dirs) == 0) return(0)
  files <- unlist(lapply(dirs, list.files, pattern = "\\.(hpp|h|cpp)$", recursive = TRUE, full.names = TRUE))
  if (length(files) == 0) return(0)
  max(as.numeric(file.info(files)$mtime), na.rm = TRUE)
}

.onAttach <- function(libname, pkgname) {
  stamp <- .fia_read_stamp()
  if (is.null(stamp) || is.null(stamp$fia_root) || !dir.exists(stamp$fia_root)) return(invisible())
  newest <- .fia_newest_cpp_mtime(stamp$fia_root)
  built <- as.numeric(stamp$cpp_mtime %||% 0)
  if (newest > built + 1.0) {
    packageStartupMessage(
      "i fia::tools has newer C++ changes than this rfia build.\n",
      "  Run rfia::fia_update_tools() (or click 'Install' in RStudio) to auto-wrap & rebuild."
    )
  }
}

.onUnload <- function(libpath) {
  tryCatch(fia_inspect_stop(quiet = TRUE), error = function(e) NULL)
}

`%||%` <- function(a, b) if (!is.null(a)) a else b

#' Rebuild & Auto-Wrap Updated C++ fia::tools into rfia
#'
#' Automatically updates `rfia` with the latest C++17 `fia::tools` wrappers and `?help` pages:
#' - If `pkg_dir` is supplied (or a valid local checkout is found via the last local build stamp,
#'   `getOption("rfia.pkg_dir")`, or `./bindings/r`), rebuilds directly from that local source directory.
#' - Otherwise (e.g., when installed from GitHub), automatically pulls and rebuilds the latest
#'   `SalusDiscovery/C-Library-FastImageAnalysis` (`subdir = "bindings/r"`, `build = FALSE`) via `remotes`.
#'
#' @param pkg_dir Optional local path to `bindings/r`. Auto-detected if omitted.
#' @param from_github Optional logical; set `TRUE` to force updating from GitHub even when a local
#'   checkout exists, or `FALSE` to require a local checkout.
#' @param repo GitHub repository spec (default `"SalusDiscovery/C-Library-FastImageAnalysis"`).
#' @param ref GitHub branch/tag/commit (default `"HEAD"`).
#' @param restart_rstudio If TRUE and running inside RStudio, cleanly restarts R and runs `library(rfia)`.
#' @export
fia_update_tools <- function(pkg_dir = NULL,
                             from_github = NULL,
                             repo = "SalusDiscovery/C-Library-FastImageAnalysis",
                             ref = "HEAD",
                             restart_rstudio = interactive()) {
  # Resolve local checkout if not forcing GitHub
  if (!isTRUE(from_github) && is.null(pkg_dir)) {
    stamp <- .fia_read_stamp()
    cands <- c(
      getOption("rfia.pkg_dir"),
      if (!is.null(stamp$pkg_dir)) stamp$pkg_dir else NULL,
      if (file.exists("DESCRIPTION") && file.exists("tools/autogen_rfia.py")) getwd() else NULL,
      if (file.exists("bindings/r/DESCRIPTION")) normalizePath("bindings/r", mustWork = FALSE) else NULL
    )
    cands <- unique(cands[!is.na(cands) & nzchar(cands)])
    for (cand in cands) {
      if (dir.exists(cand) && file.exists(file.path(cand, "DESCRIPTION")) &&
          dir.exists(file.path(cand, "..", "..", "tools", "include", "fia", "tools"))) {
        pkg_dir <- cand
        break
      }
    }
  }

  if (!isTRUE(from_github) && !is.null(pkg_dir)) {
    if (!dir.exists(pkg_dir)) stop("Local rfia directory not found: ", pkg_dir)
    r_bin <- file.path(R.home("bin"), "R")
    message("Rebuilding rfia from local checkout: ", pkg_dir)
    status <- system2(r_bin, c("CMD", "INSTALL", "--no-multiarch", "--with-keep.source", shQuote(pkg_dir)))
    if (status != 0L) stop("rfia rebuild failed with exit status ", status)
  } else {
    if (identical(from_github, FALSE)) {
      stop("Could not locate local rfia source directory. Pass `pkg_dir = '.../bindings/r'` or set `from_github = TRUE`.")
    }
    if (!requireNamespace("remotes", quietly = TRUE)) {
      stop("Package 'remotes' is required to update rfia from GitHub. Install it with install.packages('remotes').")
    }
    message("Updating rfia from GitHub: ", repo, "@", ref)
    remotes::install_github(repo, subdir = "bindings/r", ref = ref, build = FALSE, force = TRUE)
  }

  message("rfia rebuilt & installed successfully!")
  if (isTRUE(restart_rstudio) && requireNamespace("rstudioapi", quietly = TRUE) && rstudioapi::isAvailable()) {
    message("Restarting RStudio session to load fresh C++ binary...")
    rstudioapi::restartSession(command = "library(rfia)")
  } else {
    message("Restart R and run library(rfia) to use the updated C++ tools.")
  }
  invisible(TRUE)
}

# Cached catalog loader (parsed once per R session)
.fia_catalog_cache <- new.env(parent = emptyenv())

.fia_load_catalog <- function(force = FALSE) {
  if (!isTRUE(force) && exists("cat", envir = .fia_catalog_cache, inherits = FALSE)) {
    return(get("cat", envir = .fia_catalog_cache, inherits = FALSE))
  }
  p <- system.file("tools_catalog.json", package = "rfia")
  if (!nzchar(p) || !file.exists(p)) {
    stop("tools_catalog.json not found. Reinstall rfia with fia_update_tools().")
  }
  cat_obj <- jsonlite::fromJSON(p, simplifyVector = FALSE)
  assign("cat", cat_obj, envir = .fia_catalog_cache)
  # Index tools by r_name for O(1) lookup by workflow schema inference & fia_tool_info()
  tools_list <- cat_obj$all_tools %||% cat_obj$autogen_tools
  by_name <- list()
  for (t in tools_list) by_name[[t$r_name]] <- t
  assign("by_name", by_name, envir = .fia_catalog_cache)
  cat_obj
}

.fia_tool_entry <- function(r_name) {
  .fia_load_catalog()
  by_name <- get("by_name", envir = .fia_catalog_cache, inherits = FALSE)
  by_name[[r_name]]
}

.fia_infer_col_tag <- function(col) {
  if (is.list(col) && !is.object(col)) {
    non_null <- Filter(Negate(is.null), col)
    if (length(non_null) == 0L) return("list<NULL>")
    el <- non_null[[1L]]
    inner <- if (inherits(el, "fia_result")) {
      class(el)[1L]
    } else if (data.table::is.data.table(el) || is.data.frame(el)) {
      "data.table"
    } else {
      .fia_infer_value_tag(el)
    }
    return(paste0("list<", inner, ">"))
  }
  if (is.integer(col)) return("int")
  if (is.numeric(col)) return("num")
  if (is.logical(col)) return("lgl")
  if (is.character(col)) return("chr")
  paste(class(col), collapse = "/")
}

.fia_infer_value_tag <- function(x) {
  if (is.null(x)) return("NULL")
  if (inherits(x, "fia_step_ref")) {
    return(unclass(x)$type %||% "unknown")
  }
  if (inherits(x, "fia_image")) {
    return(if (length(x) == 1L) "fia_image(1ch)" else "fia_image")
  }
  if (inherits(x, "fia_mask")) return("fia_mask")
  if (inherits(x, "fia_labels")) return("fia_labels")
  if (inherits(x, "fia_roi")) return("fia_roi")
  if (inherits(x, "fia_roi_set")) return("fia_roi_set")
  if (inherits(x, "fia_grad_field")) return("fia_grad_field")
  if (inherits(x, "fia_homography")) return("matrix(3x3)<num>")
  if (inherits(x, "fia_fiducial_model")) return("fia_fiducial_model")
  if (inherits(x, "fia_file_ref")) return(paste0("file_ref(", x$kind %||% "fia_image", ")"))
  if (is.matrix(x)) {
    d <- dim(x)
    et <- if (is.integer(x)) "int" else if (is.numeric(x)) "num" else if (is.logical(x)) "lgl" else "chr"
    return(sprintf("matrix(%dx%d)<%s>", d[1L], d[2L], et))
  }
  if (data.table::is.data.table(x) || is.data.frame(x)) {
    cols <- names(x)
    parts <- vapply(utils::head(cols, 5L), function(cn) paste0(cn, "<", .fia_infer_col_tag(x[[cn]]), ">"), character(1))
    shown <- paste(parts, collapse = ", ")
    if (length(cols) > 5L) shown <- paste0(shown, ", ...")
    return(paste0("dt(", shown, ")"))
  }
  if (is.numeric(x)) {
    if (length(x) == 1L) return(if (is.integer(x)) "int" else "num")
    if (length(x) == 2L) return("c(x,y)<num>")
    return(if (is.integer(x)) "vec<int>" else "vec<num>")
  }
  if (is.logical(x)) return(if (length(x) == 1L) "lgl" else "vec<lgl>")
  if (is.character(x)) return(if (length(x) == 1L) "chr" else "vec<chr>")
  if (inherits(x, "fia_result")) return(class(x)[1L])
  if (is.list(x)) return("json")
  paste(class(x), collapse = "/")
}

.fia_currency_matches <- function(query, target) {
  q <- tolower(trimws(as.character(query)))
  t <- tolower(trimws(as.character(target)))
  if (!nzchar(q) || !nzchar(t)) return(FALSE)
  # Normalize friendly aliases (vec:num -> vec<num>, img -> fia_image, mask -> fia_mask, etc.)
  q <- sub("^vec:num$", "vec<num>", q)
  q <- sub("^vec:int$", "vec<int>", q)
  q <- sub("^vec:bool$", "vec<lgl>", q)
  if (q %in% c("img", "img:1ch", "fia_image", "fia_image(1ch)") && grepl("fia_image", t, fixed = TRUE)) return(TRUE)
  if (q %in% c("mask", "fia_mask") && grepl("fia_mask", t, fixed = TRUE)) return(TRUE)
  if (q %in% c("labels", "fia_labels") && grepl("fia_labels", t, fixed = TRUE)) return(TRUE)
  if (q %in% c("rois", "fia_roi_set") && grepl("fia_roi", t, fixed = TRUE)) return(TRUE)
  if (q %in% c("matrix", "homography", "matrix(3x3)", "matrix(3x3)<num>") && grepl("matrix(3x3)", t, fixed = TRUE)) return(TRUE)
  grepl(q, t, fixed = TRUE)
}

#' List Available fia::tools With Uniform R-Native 5-Currency Signatures
#'
#' Shows all auto-discovered C++17 `fia::tools` and high-level `rfia` tools using
#' copy-pasteable R-native `name<type>` notation (`fia_image(1ch)`, `c(x,y)<num>`,
#' `vec<num>`, `matrix(3x3)<num>`, `dt(x<num>, y<num>)`, `opts<json = NULL>`,
#' `json(...)`, `list(...)`).
#'
#' @param type Filter by tool category: `"workflow"` (default), `"low_level"` (internal math/patch helpers), or `"all"`.
#' @param header Optional substring filter on source header (e.g. `"morphology"`, `"signal"`, `"geometry"`, `"blob_snap"`, `"io"`).
#' @param accepts Optional filter for tools whose primary input accepts a given currency tag
#'   (e.g. `"vec<num>"`, `"fia_image"`, `"fia_mask"`, `"fia_labels"`, `"matrix(3x3)"`), OR pass an actual
#'   R object / `wf$step` reference (e.g. `fia_list_tools(accepts = wf$prof$signal)`).
#' @param returns Optional substring filter on return currency tag (e.g. `"fia_mask"`, `"matrix(3x3)"`, `"vec<num>"`).
#' @param all Logical shortcut; if `TRUE`, overrides `type` to `"all"` and also includes `cpp_name`.
#' @return A `data.table` of matching tools with `r_name`, `header`, `inputs`, `returns`, and `type`.
#' @export
fia_list_tools <- function(type = c("workflow", "all", "low_level"),
                           header = NULL,
                           accepts = NULL,
                           returns = NULL,
                           all = FALSE) {
  type <- if (isTRUE(all)) "all" else match.arg(type)
  cat_obj <- .fia_load_catalog()
  tools_list <- cat_obj$all_tools %||% cat_obj$autogen_tools

  dt <- data.table::rbindlist(lapply(tools_list, function(t) {
    data.table::data.table(
      r_name = as.character(t$r_name %||% ""),
      header = as.character(t$header %||% ""),
      type = as.character(t$type %||% "workflow"),
      inputs = as.character(t$inputs_sig %||% paste(unlist(t$params), collapse = ", ")),
      returns = as.character(t$return_tag %||% t$return_type %||% ""),
      primary_in = as.character(t$primary_input_type %||% ""),
      cpp_name = as.character(t$cpp_name %||% "")
    )
  }))

  if (!identical(type, "all")) {
    target_type <- type
    dt <- dt[type == target_type]
  }
  if (!is.null(header) && nzchar(header)) {
    h_pat <- header
    dt <- dt[grepl(h_pat, header, ignore.case = TRUE)]
  }
  if (!is.null(accepts)) {
    acc_tag <- if (is.character(accepts) && length(accepts) == 1L) accepts else .fia_infer_value_tag(accepts)
    keep_idx <- vapply(dt$primary_in, function(pin) .fia_currency_matches(acc_tag, pin), logical(1))
    dt <- dt[keep_idx]
  }
  if (!is.null(returns) && nzchar(returns)) {
    r_pat <- returns
    dt <- dt[grepl(r_pat, returns, ignore.case = TRUE)]
  }

  data.table::setorderv(dt, c("header", "r_name"))
  keep_cols <- if (isTRUE(all)) {
    c("r_name", "header", "type", "inputs", "returns", "cpp_name")
  } else {
    c("r_name", "header", "inputs", "returns", "type")
  }
  dt[, keep_cols, with = FALSE][]
}

.fia_resolve_config_struct_name <- function(target_str) {
  cat_obj <- .fia_load_catalog()
  schemas <- cat_obj$struct_schemas %||% list()
  # Direct struct name match (case-insensitive)
  if (target_str %in% names(schemas)) return(target_str)
  low <- tolower(gsub("[^a-z0-9]", "", target_str))
  for (sn in names(schemas)) {
    if (tolower(gsub("[^a-z0-9]", "", sn)) == low) return(sn)
    if (tolower(gsub("[^a-z0-9]", "", sub("Config$", "", sn))) == low) return(sn)
  }
  # Tool name match -> find first param with config_struct
  t <- .fia_tool_entry(target_str)
  if (!is.null(t)) {
    for (p in t$params_detailed) {
      if (!is.null(p$config_struct) && nzchar(p$config_struct)) return(p$config_struct)
    }
  }
  NULL
}

#' Build a Pre-Filled, Validated Options List (`json`) for Any rfia Tool
#'
#' Returns a real named R list pre-populated with C++ defaults for any tool that
#' accepts an `opts<json>` / `cfg<json>` parameter (e.g. `fia_snap_blob_from_seed`,
#' `fia_snap_single_edge`, `fia_detect_smart_fiducial_from_seed`).
#' Supports RStudio `$` Tab-completion (`cfg$`) and catches unknown option typos immediately!
#'
#' @param target A bare tool function (`fia_snap_blob_from_seed`), tool name string,
#'   or config name (`"BlobSnapConfig"`, `"blob_snap"`, `"edge_snap"`).
#' @param ... Optional named overrides (e.g. `use_interior_guard = FALSE, grad_sigma = 1.5`).
#' @return A named `fia_opts` list ready to pass to `opts = ...` / `cfg = ...`.
#' @export
fia_opts <- function(target, ...) {
  expr <- substitute(target)
  t_str <- if (is.character(expr) && length(expr) == 1L) {
    expr
  } else if (is.symbol(expr)) {
    nm <- as.character(expr)
    if (!is.null(.fia_resolve_config_struct_name(nm))) nm else as.character(target)
  } else {
    as.character(target)
  }
  sname <- .fia_resolve_config_struct_name(t_str)
  if (is.null(sname)) {
    stop("No json option schema found for '", t_str, "'. Try e.g. fia_opts(fia_snap_blob_from_seed) or fia_opts(fia_snap_single_edge).")
  }
  cat_obj <- .fia_load_catalog()
  sc <- cat_obj$struct_schemas[[sname]]
  fields <- sc$fields %||% list()

  out <- list()
  field_meta <- list()
  for (f in fields) {
    out[[f$name]] <- f$default
    field_meta[[f$name]] <- f
  }
  overrides <- list(...)
  if (length(overrides) > 0L) {
    ov_nms <- names(overrides)
    if (is.null(ov_nms) || any(!nzchar(ov_nms))) stop("All overrides to fia_opts() must be named")
    bad <- setdiff(ov_nms, names(out))
    if (length(bad) > 0L) {
      stop("Unknown option(s) for ", t_str, ": ", paste(bad, collapse = ", "),
           "\nValid options: ", paste(names(out), collapse = ", "))
    }
    for (nm in ov_nms) out[[nm]] <- overrides[[nm]]
  }
  structure(out, struct_name = sname, field_meta = field_meta, class = c("fia_opts", "list"))
}

#' @export
print.fia_opts <- function(x, ...) {
  sn <- attr(x, "struct_name") %||% "options"
  fm <- attr(x, "field_meta") %||% list()
  raw <- unclass(x)
  cat(sprintf("<fia_opts: %s> (%d options -- pass to opts = / cfg =; Tab-complete with $)\n", sn, length(raw)))
  for (nm in names(raw)) {
    val <- raw[[nm]]
    val_txt <- if (is.null(val)) "NULL" else if (is.character(val)) paste0('"', val, '"') else paste(val, collapse = ", ")
    meta <- fm[[nm]]
    t_txt <- if (!is.null(meta$type)) paste0("<", meta$type, ">") else ""
    doc_txt <- if (!is.null(meta$doc) && nzchar(meta$doc)) paste0("  ", meta$doc) else ""
    cat(sprintf("  %-26s = %-16s # %s%s\n", nm, val_txt, t_txt, doc_txt))
  }
  invisible(x)
}

.format_param_range_str <- function(p) {
  if (is.null(p) || !is.list(p)) return("")
  has_min <- !is.null(p$min) && is.finite(as.numeric(p$min))
  has_max <- !is.null(p$max) && is.finite(as.numeric(p$max))
  if (!has_min && !has_max) return("")
  smin <- isTRUE(p$strict_min)
  smax <- isTRUE(p$strict_max)
  emin <- isTRUE(p$excl_min)
  emax <- isTRUE(p$excl_max)
  fmt <- function(x) trimws(formatC(as.numeric(x), digits = 10, format = "g"))
  lo_s <- if (has_min) fmt(p$min) else ""
  hi_s <- if (has_max) fmt(p$max) else ""
  if (has_min && has_max && smin && smax) {
    return(paste0(if (emin) "(" else "[", lo_s, ", ", hi_s, if (emax) ")" else "]"))
  }
  parts <- character(0)
  if (has_min && smin) parts <- c(parts, paste0(if (emin) "> " else ">= ", lo_s))
  if (has_max && smax) parts <- c(parts, paste0(if (emax) "< " else "<= ", hi_s))
  if (has_min && !smin && has_max && !smax) {
    parts <- c(parts, paste0("slider ", lo_s, "..", hi_s))
  } else if (has_max && !smax) {
    parts <- c(parts, paste0("slider ..", hi_s))
  } else if (has_min && !smin) {
    parts <- c(parts, paste0("slider ", lo_s, ".."))
  }
  paste(parts, collapse = "; ")
}

#' Inspect Detailed Input/Output Wiring Card for Any rfia Tool
#'
#' Displays the C++ description, typed input parameters with defaults, expanded
#' `opts<json>` keys/defaults (if any), and return `$field` names and currency types.
#'
#' @param tool A tool name string (e.g. `"fia_signal_profile"`) or bare function (`fia_signal_profile`).
#' @return Invisibly returns the catalog entry list for `tool`.
#' @export
fia_tool_info <- function(tool) {
  nm <- if (is.character(tool) && length(tool) == 1L) {
    tool
  } else {
    expr <- substitute(tool)
    if (is.symbol(expr)) as.character(expr) else stop("Pass a tool name string or bare fia_* function")
  }
  t <- .fia_tool_entry(nm)
  if (is.null(t)) stop("Tool not found in rfia catalog: ", nm)

  cat(sprintf("%s()  [%s | %s]\n", t$r_name, t$header, t$type %||% "workflow"))
  if (!is.null(t$doc) && nzchar(t$doc)) cat("  ", t$doc, "\n", sep = "")
  cat("\nInputs:\n")
  cfg_structs <- character(0)
  if (length(t$params_detailed) == 0L) {
    cat("  (none)\n")
  } else {
    for (p in t$params_detailed) {
      def_txt <- if (!is.null(p$default)) paste0(" = ", p$default) else if (!isTRUE(p$required)) " (optional)" else ""
      rng_txt <- .format_param_range_str(p)
      rng_sfx <- if (nzchar(rng_txt)) paste0("   (", rng_txt, ")") else ""
      cat(sprintf("  %-18s <%s%s>%s\n", p$name, p$type, def_txt, rng_sfx))
      if (!is.null(p$config_struct) && nzchar(p$config_struct)) {
        cfg_structs <- unique(c(cfg_structs, p$config_struct))
      }
    }
  }
  cat("\nReturns:\n")
  cat("  ", t$return_tag %||% t$return_type, "\n", sep = "")
  if (length(t$return_fields) > 0L) {
    is_dt <- grepl("^dt\\(", t$return_tag %||% "")
    prefix <- if (is_dt) "  col " else "  $"
    for (f in t$return_fields) {
      fdoc <- if (!is.null(f$doc) && nzchar(f$doc)) paste0("  # ", f$doc) else ""
      cat(sprintf("%s%-18s <%s>%s\n", prefix, f$name, f$type, fdoc))
    }
  }
  if (length(t$return_meta_fields) > 0L) {
    for (mf in t$return_meta_fields) {
      mdoc <- if (!is.null(mf$doc) && nzchar(mf$doc)) paste0("  # ", mf$doc) else ""
      cat(sprintf("  meta %-17s <%s>  (via fia_meta())%s\n", paste0("$", mf$name), mf$type, mdoc))
    }
  }
  if (length(cfg_structs) > 0L) {
    cat_obj <- .fia_load_catalog()
    for (cs in cfg_structs) {
      sc <- cat_obj$struct_schemas[[cs]]
      if (is.null(sc) || length(sc$fields) == 0L) next
      cat(sprintf("\nOptional json keys (build with `opts <- fia_opts(%s)`):\n", t$r_name))
      for (f in sc$fields) {
        def_txt <- if (is.null(f$default)) "" else if (is.character(f$default)) paste0(' = "', f$default, '"') else paste0(" = ", f$default)
        rng_txt <- .format_param_range_str(f)
        rng_sfx <- if (nzchar(rng_txt)) paste0(" (", rng_txt, ")") else ""
        fdoc <- if (!is.null(f$doc) && nzchar(f$doc)) paste0("  # ", f$doc) else ""
        cat(sprintf("  %-26s <%s%s>%s%s\n", f$name, f$type, def_txt, rng_sfx, fdoc))
      }
    }
  }
  invisible(t)
}

#' Inspect the 5-Currency Schema of Any rfia Object, data.table, Result, Tool, or Workflow
#'
#' Works uniformly on:
#' - A `fia_workflow`: returns a `data.table` of every step, its inferred output currency, and available `$fields`.
#' - A `fia_step_ref` (`wf$als`): shows its inferred currency and available `$fields`.
#' - A `data.table` / `data.frame`: shows every column's atomic type (`num`, `int`, `chr`, `lgl`)
#'   AND inspects element `[[1]]` of non-atomic list-columns (`list<fia_image(1ch)>`, `list<data.table>`, `list<fia_roi_set>`).
#' - A `fia_result` (e.g. `prof`, `als`) or plain named list: returns `$field` names, currency tags, and sizes.
#' - A `fia_*` tool name or function: delegates to `fia_tool_info()`.
#'
#' @param x A `fia_workflow`, `fia_step_ref`, `data.table`, `fia_result`, `fia_image`, tool function/name, or R list.
#' @export
fia_schema <- function(x) {
  if (is.function(x)) {
    nm <- deparse1(substitute(x))
    return(fia_tool_info(nm))
  }
  if (is.character(x) && length(x) == 1L && !is.null(.fia_tool_entry(x))) {
    return(fia_tool_info(x))
  }
  if (inherits(x, "fia_workflow")) {
    steps <- unclass(x)$steps
    if (length(steps) == 0L) return(data.table::data.table(step = character(), output_type = character(), fields = character()))
    return(data.table::rbindlist(lapply(steps, function(st) {
      fnames <- if (length(st$return_fields) > 0L) {
        paste(vapply(st$return_fields, function(f) paste0("$", f$name, "<", f$type, ">"), character(1)), collapse = ", ")
      } else ""
      data.table::data.table(
        step = st$id,
        output_type = st$return_tag %||% "unknown",
        fields = fnames
      )
    }))[])
  }
  if (inherits(x, "fia_step_ref")) {
    u <- unclass(x)
    if (length(u$fields) == 0L) {
      return(data.table::data.table(path = paste(c(u$step, u$path), collapse = "$"), type = u$type %||% "unknown"))
    }
    return(data.table::rbindlist(lapply(u$fields, function(f) {
      data.table::data.table(field = paste0("$", f$name), type = f$type %||% "unknown", doc = f$doc %||% "")
    }))[])
  }
  if (data.table::is.data.table(x) || is.data.frame(x)) {
    return(data.table::rbindlist(lapply(names(x), function(cn) {
      data.table::data.table(column = cn, type = .fia_infer_col_tag(x[[cn]]))
    }))[])
  }
  if (inherits(x, "fia_result") || (is.list(x) && !is.object(x) && !is.null(names(x)))) {
    raw <- unclass(x)
    return(data.table::rbindlist(lapply(names(raw), function(nm) {
      el <- raw[[nm]]
      sz <- if (data.table::is.data.table(el) || is.data.frame(el)) {
        paste0(nrow(el), "x", ncol(el))
      } else if (inherits(el, "fia_image") || inherits(el, "fia_mask") || inherits(el, "fia_labels")) {
        d <- dim(el)
        paste0(d["width"], "x", d["height"])
      } else {
        as.character(length(el))
      }
      data.table::data.table(field = paste0("$", nm), type = .fia_infer_value_tag(el), size = sz)
    }))[])
  }
  data.table::data.table(class = paste(class(x), collapse = "/"), type = .fia_infer_value_tag(x))
}

# ============================================================================
# Type-Compatibility Engine, Workflow Output Collector, fia_get_params() & fia_get_next()
# ============================================================================

.fia_is_scalar_currency <- function(tag) {
  t <- trimws(as.character(tag %||% ""))
  if (!nzchar(t) || t %in% c("num", "int", "lgl", "chr", "NULL", "unknown")) return(TRUE)
  if (startsWith(t, "\"")) return(TRUE) # enum string literal union
  FALSE
}

.fia_split_union_types <- function(param_type) {
  pt <- trimws(as.character(param_type %||% ""))
  if (!nzchar(pt)) return(character(0))
  # Enum literal unions like `"start_any"|"start_light"|"start_dark"` stay intact as one enum token
  if (startsWith(pt, "\"")) return(pt)
  # Split on `|` outside parentheses/angle-brackets/quotes
  chars <- strsplit(pt, "", fixed = TRUE)[[1L]]
  parts <- character(0)
  buf <- character(0)
  depth <- 0L
  in_q <- FALSE
  for (ch in chars) {
    if (ch == "\"") {
      in_q <- !in_q
      buf <- c(buf, ch)
    } else if (!in_q && ch %in% c("(", "<", "[")) {
      depth <- depth + 1L
      buf <- c(buf, ch)
    } else if (!in_q && ch %in% c(")", ">", "]")) {
      depth <- max(0L, depth - 1L)
      buf <- c(buf, ch)
    } else if (!in_q && depth == 0L && ch == "|") {
      parts <- c(parts, trimws(paste(buf, collapse = "")))
      buf <- character(0)
    } else {
      buf <- c(buf, ch)
    }
  }
  if (length(buf) > 0L) parts <- c(parts, trimws(paste(buf, collapse = "")))
  parts[nzchar(parts)]
}

.fia_type_compatible <- function(out_type, param_type, is_config_param = FALSE) {
  ot <- trimws(as.character(out_type %||% ""))
  pt_raw <- trimws(as.character(param_type %||% ""))
  if (!nzchar(ot) || ot %in% c("unknown", "NULL") || !nzchar(pt_raw)) return(FALSE)

  # Do not match arbitrary workflow json(...) results into opts<json> / cfg<json> solver config parameters
  if (isTRUE(is_config_param)) {
    return(identical(ot, "fia_opts"))
  }

  alts <- .fia_split_union_types(pt_raw)
  for (pt in alts) {
    pt <- trimws(sub("\\s*=.*$", "", pt))
    if (!nzchar(pt) || pt == "NULL") next
    if (identical(ot, pt)) return(TRUE)

    # Image hierarchy: fia_image(1ch) satisfies fia_image and fia_image(1ch)
    if (pt == "fia_image" && ot %in% c("fia_image", "fia_image(1ch)")) return(TRUE)
    if (pt == "fia_image(1ch)" && ot == "fia_image(1ch)") return(TRUE)

    # Numeric & vector widening
    if (pt == "num" && ot %in% c("num", "int")) return(TRUE)
    if (pt == "vec<num>" && ot %in% c("vec<num>", "vec<int>")) return(TRUE)

    # Enum literals accept chr
    if (startsWith(pt, "\"") && ot == "chr") return(TRUE)

    # Tables: dt(x<num>, y<num>)[4] satisfies dt(x<num>, y<num>); generic "dt" matches any dt(...)
    if (pt == "dt" && startsWith(ot, "dt(")) return(TRUE)
    if (pt == "dt(x<num>, y<num>)" && ot %in% c("dt(x<num>, y<num>)", "dt(x<num>, y<num>)[4]")) return(TRUE)

    # Matrices: generic "matrix" matches any matrix(...)
    if (pt == "matrix" && startsWith(ot, "matrix(")) return(TRUE)

    # JSON maps & lists
    if (pt == "json" && (ot == "json" || startsWith(ot, "json("))) return(TRUE)
    if (pt == "list" && (ot == "list" || startsWith(ot, "list(") || startsWith(ot, "list{"))) return(TRUE)
  }
  FALSE
}

.fia_currency_buckets <- function() {
  list(
    .img    = list(target = "fia_image",                        label = "Images (fia_image / fia_image(1ch))"),
    .mask   = list(target = "fia_mask",                         label = "Binary masks (fia_mask)"),
    .labels = list(target = "fia_labels",                       label = "Label images (fia_labels)"),
    .roi    = list(target = "fia_roi|fia_roi_set",              label = "Vector ROIs (fia_roi / fia_roi_set)"),
    .vec    = list(target = "vec<num>|vec<int>|vec<lgl>",       label = "1D vectors (vec<num> / vec<int> / vec<lgl>)"),
    .dt     = list(target = "dt",                               label = "Tables & point sets (dt(...))"),
    .mat    = list(target = "matrix(3x3)<num>",                 label = "Homography matrices (matrix(3x3)<num>)"),
    .pt     = list(target = "c(x,y)<num>|c(x,y,w,h)<int>",      label = "Points & rects (c(x,y) / c(x,y,w,h))"),
    .json   = list(target = "json",                             label = "JSON key-value maps (json)"),
    .num    = list(target = "num|int",                          label = "Scalars (num / int)")
  )
}

.fia_resolve_nested_fields <- function(fields) {
  if (length(fields) == 0L) return(list())
  cat_obj <- tryCatch(.fia_load_catalog(), error = function(e) NULL)
  schemas <- if (!is.null(cat_obj)) (cat_obj$struct_schemas %||% list()) else list()
  lapply(fields, function(f) {
    ct <- f$cpp_type %||% ""
    if (nzchar(ct) && ct %in% names(schemas)) {
      f$sub_fields <- schemas[[ct]]$fields %||% list()
    }
    f
  })
}

.fia_col_to_vec_type <- function(tp) {
  switch(as.character(tp %||% ""),
         "num" = "vec<num>",
         "int" = "vec<int>",
         "lgl" = "vec<lgl>",
         "chr" = "vec<chr>",
         as.character(tp %||% "unknown"))
}

# Flatten every output & $sub-output currently available in a fia_workflow or fia_run_result
# Ordered most-recent step first so the newest relevant match is suggested first.
.fia_collect_wf_outputs <- function(wf) {
  if (inherits(wf, "fia_run_result")) {
    wf_attr <- attr(wf, "workflow")
    if (inherits(wf_attr, "fia_workflow")) {
      wf <- wf_attr
    } else {
      # Fallback: inspect live runtime values
      raw <- unclass(wf)
      out <- list()
      nms <- rev(names(raw))
      for (i in seq_along(nms)) {
        nm <- nms[i]
        val <- raw[[nm]]
        out[[length(out) + 1L]] <- list(
          path = nm, parts = nm, step = nm, step_index = length(nms) - i + 1L,
          type = .fia_infer_value_tag(val), doc = ""
        )
      }
      return(out)
    }
  }
  if (!inherits(wf, "fia_workflow")) {
    stop("`wf` must be a fia_workflow or fia_run_result object")
  }

  steps <- unclass(wf)$steps
  cat_obj <- tryCatch(.fia_load_catalog(), error = function(e) NULL)
  schemas <- if (!is.null(cat_obj)) (cat_obj$struct_schemas %||% list()) else list()

  out <- list()
  add_item <- function(parts, step_idx, type, doc = "") {
    out[[length(out) + 1L]] <<- list(
      path = paste(parts, collapse = "$"),
      parts = parts,
      step = parts[1L],
      step_index = step_idx,
      type = as.character(type %||% "unknown"),
      doc = as.character(doc %||% "")
    )
  }

  # Steps in reverse order (most recent step first!)
  if (length(steps) > 0L) {
    for (idx in rev(seq_along(steps))) {
      st <- steps[[idx]]
      st_rt <- as.character(st$return_tag %||% "unknown")
      st_is_dt <- startsWith(st_rt, "dt(")
      add_item(st$id, idx, st_rt)
      fields <- st$return_fields %||% list()
      if (length(fields) > 0L) {
        for (f in fields) {
          ft <- if (st_is_dt) .fia_col_to_vec_type(f$type) else (f$type %||% "unknown")
          add_item(c(st$id, f$name), idx, ft, f$doc %||% "")
          # 2nd-level nested struct fields (e.g. corr$left$p0_img)
          ct <- f$cpp_type %||% ""
          if (nzchar(ct) && ct %in% names(schemas)) {
            sub_fields <- schemas[[ct]]$fields %||% list()
            for (sf in sub_fields) {
              add_item(c(st$id, f$name, sf$name), idx, sf$type %||% "unknown", sf$doc %||% "")
            }
          }
        }
      }
    }
  }

  # Workflow input + channels (step_index = 0)
  add_item("input", 0L, "fia_image", "Workflow input image")
  for (ch in c("r", "g", "b", "m")) {
    add_item(c("input", ch), 0L, "fia_image(1ch)", paste0("Input channel '", ch, "'"))
  }

  out
}

# Lightweight recursive `$`-completable tree of compatible workflow outputs (ZERO backticks!)
.fia_build_filtered_steps <- function(matches, label = "compatible outputs", target_type = "", prefix_parts = character(0)) {
  structure(
    list(
      matches = matches,
      label = label,
      target_type = target_type,
      prefix_parts = prefix_parts
    ),
    class = "fia_filtered_steps"
  )
}

#' @export
.DollarNames.fia_filtered_steps <- function(x, pattern = "") {
  u <- unclass(x)
  depth <- length(u$prefix_parts) + 1L
  keys <- character(0)
  for (m in u$matches) {
    if (length(m$parts) >= depth) {
      k <- m$parts[depth]
      if (!(k %in% keys)) keys <- c(keys, k)
    }
  }
  grep(pattern, keys, value = TRUE)
}

#' @export
`$.fia_filtered_steps` <- function(x, name) {
  u <- unclass(x)
  depth <- length(u$prefix_parts) + 1L
  sub_matches <- Filter(function(m) length(m$parts) >= depth && identical(m$parts[depth], name), u$matches)
  new_prefix <- c(u$prefix_parts, name)
  # Check if any deeper sub-fields exist
  has_deeper <- any(vapply(sub_matches, function(m) length(m$parts) > depth, logical(1)))
  if (has_deeper) {
    return(.fia_build_filtered_steps(sub_matches, label = u$label, target_type = u$target_type, prefix_parts = new_prefix))
  }
  # Leaf match -> return a fia_step_ref so fia_get_next() / print() work naturally!
  m1 <- if (length(sub_matches) > 0L) sub_matches[[1L]] else NULL
  structure(
    list(
      step = new_prefix[1L],
      path = if (length(new_prefix) > 1L) new_prefix[-1L] else character(0),
      type = if (!is.null(m1)) m1$type else u$target_type,
      fields = list()
    ),
    class = "fia_step_ref"
  )
}

#' @export
print.fia_filtered_steps <- function(x, ...) {
  u <- unclass(x)
  hdr <- if (nzchar(u$target_type)) sprintf("<%s: %s>", u$label, u$target_type) else sprintf("<%s>", u$label)
  if (length(u$matches) == 0L) {
    cat(hdr, " (no matching outputs in workflow)\n", sep = "")
    return(invisible(x))
  }
  cat(sprintf("%s (%d matching output%s):\n", hdr, length(u$matches), if (length(u$matches) == 1L) "" else "s"))
  for (m in u$matches) {
    cat(sprintf("  %-24s <%s>\n", m$path, m$type))
  }
  invisible(x)
}

.fia_resolve_tool_name <- function(expr, val_getter) {
  if (is.character(expr) && length(expr) == 1L) return(expr)
  if (is.symbol(expr)) {
    nm <- as.character(expr)
    if (!is.null(.fia_tool_entry(nm))) return(nm)
  }
  v <- val_getter()
  if (is.character(v) && length(v) == 1L) return(v)
  stop("Pass a bare fia_* tool function or tool name string (e.g., fia_signal_baseline_als)")
}

.fia_match_param_outputs <- function(wf_outs, p) {
  is_cfg <- !is.null(p$config_struct) && nzchar(p$config_struct)
  is_sc  <- .fia_is_scalar_currency(p$type)
  Filter(function(o) {
    if (!.fia_type_compatible(o$type, p$type, is_config_param = is_cfg)) return(FALSE)
    # For scalar params (num/int/lgl/chr), suggest top-level scalar steps (e.g. `thresh`),
    # not nested struct diagnostic fields like `als$iterations` or `prof$band_samples`.
    if (is_sc && length(o$parts) > 1L) return(FALSE)
    TRUE
  }, wf_outs)
}

#' Find Compatible Pre-Existing Workflow Outputs for Every Parameter of a Tool
#'
#' Inspects all steps and `$sub-outputs` already defined in `wf` (most-recent step first)
#' and matches them by 5-currency type against every parameter of `tool`.
#'
#' Prints a parameter-by-parameter wiring card plus a ready-to-copy `fia_step(...)` template.
#' When assigned to a variable (`p <- fia_get_params(wf, fia_signal_baseline_als)`), supports
#' native RStudio `$` Tab-completion: `p$<Tab>` lists parameter names, and `p$x$<Tab>`
#' lists ONLY the compatible workflow steps and `$fields` for parameter `x`.
#'
#' Tip: You can also Tab-complete compatible inputs directly on `wf` without calling
#' `fia_get_params()` by typing `wf$.for$<tool>$<param>$<Tab>` or `wf$.vec$<Tab>`!
#'
#' @param wf A `fia_workflow` (or `fia_run_result`) object.
#' @param tool A bare `fia_*` tool function (e.g. `fia_signal_baseline_als`) or tool name string.
#' @param param Optional single parameter name string to return only that parameter's matches.
#' @return A `fia_param_suggestions` object (or `fia_filtered_steps` when `param` is supplied).
#' @export
fia_get_params <- function(wf, tool, param = NULL) {
  t_nm <- .fia_resolve_tool_name(substitute(tool), function() tool)
  t_entry <- .fia_tool_entry(t_nm)
  if (is.null(t_entry)) stop("Tool not found in rfia catalog: ", t_nm)

  wf_outs <- .fia_collect_wf_outputs(wf)
  wf_name <- if (inherits(wf, "fia_workflow")) unclass(wf)$name else "workflow"

  by_param <- list()
  param_meta <- list()
  for (p in t_entry$params_detailed) {
    matches <- .fia_match_param_outputs(wf_outs, p)
    by_param[[p$name]] <- .fia_build_filtered_steps(
      matches = matches,
      label = paste0(t_entry$r_name, "$", p$name),
      target_type = p$type
    )
    param_meta[[p$name]] <- p
  }

  if (!is.null(param)) {
    if (!(param %in% names(by_param))) {
      stop("Parameter '", param, "' not found on ", t_entry$r_name,
           ". Valid parameters: ", paste(names(by_param), collapse = ", "))
    }
    return(by_param[[param]])
  }

  structure(
    list(
      tool = t_entry$r_name,
      wf_name = wf_name,
      params = by_param,
      param_meta = param_meta,
      return_tag = t_entry$return_tag %||% t_entry$return_type %||% "unknown"
    ),
    class = "fia_param_suggestions"
  )
}

#' @export
`$.fia_param_suggestions` <- function(x, name) {
  unclass(x)$params[[name]]
}

#' @export
.DollarNames.fia_param_suggestions <- function(x, pattern = "") {
  grep(pattern, names(unclass(x)$params), value = TRUE)
}

#' @export
print.fia_param_suggestions <- function(x, ...) {
  u <- unclass(x)
  cat(sprintf("Compatible outputs in workflow '%s' for %s():\n", u$wf_name, u$tool))
  call_args <- character(0)
  for (nm in names(u$params)) {
    pm <- u$param_meta[[nm]]
    fs <- unclass(u$params[[nm]])
    is_cfg <- !is.null(pm$config_struct) && nzchar(pm$config_struct)
    def_txt <- if (!is.null(pm$default)) paste0(" = ", pm$default) else ""
    sig_txt <- paste0("<", pm$type, def_txt, ">")

    if (is_cfg) {
      rhs <- sprintf("(optional json -- build with fia_opts(%s))", u$tool)
    } else if (length(fs$matches) > 0L) {
      paths <- vapply(fs$matches, function(m) m$path, character(1))
      shown <- if (length(paths) > 8L) c(paths[1:8], sprintf("... (+%d more)", length(paths) - 8L)) else paths
      rhs <- paste("<- ", paste(shown, collapse = ", "))
      if (isTRUE(pm$required)) {
        call_args <- c(call_args, paste0(nm, " = ", paths[1L]))
      }
    } else if (!isTRUE(pm$required)) {
      rhs <- if (!is.null(pm$default)) paste0("(default: ", pm$default, ")") else "(optional)"
    } else {
      rhs <- "(no matching workflow output yet -- pass literal value)"
      call_args <- c(call_args, paste0(nm, " = ..."))
    }
    cat(sprintf("  %-14s %-24s %s\n", nm, sig_txt, rhs))
  }
  step_guess <- sub("^fia_", "", u$tool)
  cat(sprintf("\nSuggested step:\n  fia_step(\"%s\", %s(%s))\n",
              step_guess, u$tool, paste(call_args, collapse = ", ")))
  invisible(x)
}

#' Discover Compatible Downstream Tools for Any Tool, Step Output, Workflow, or Object
#'
#' Polymorphic downstream discovery: pass any of:
#' - A bare tool function or tool name (`fia_get_next(fia_signal_profile)`) -- inspects
#'   both its return currency and all structural `$fields` (e.g. `$signal <vec<num>>`).
#' - A workflow step or field ref (`fia_get_next(wf$prof)` or `fia_get_next(wf$prof$signal)`).
#' - A `fia_workflow` (`fia_get_next(wf)`) -- inspects the most recent step.
#' - Any live R object (`fia_get_next(img)`, `fia_get_next(mask)`, `fia_get_next(H)`).
#'
#' @param x A `fia_*` tool function/name, `fia_step_ref`, `fia_workflow`, `fia_run_result`, or live R object.
#' @param type Filter candidate tools: `"workflow"` (default), `"all"`, or `"low_level"`.
#' @param include_scalars Logical; if `FALSE` (default), ignores plain scalar `$fields` (`num`, `int`, `lgl`, `chr`)
#'   when structural outputs are present so results stay focused on meaningful data chains.
#' @param view Logical; if `TRUE`, opens `fia_view_tools()` in the RStudio Viewer pane pre-filtered to these tools.
#' @return A `data.table` of compatible downstream tools with `r_name`, `header`, `via_output`,
#'   `into_param`, `inputs`, `returns`, and `type`.
#' @export
fia_get_next <- function(x,
                         type = c("workflow", "all", "low_level"),
                         include_scalars = FALSE,
                         view = FALSE) {
  type <- match.arg(type)
  expr <- substitute(x)
  cat_obj <- .fia_load_catalog()
  schemas <- cat_obj$struct_schemas %||% list()

  # Extract candidate (label, currency_type) pairs from `x`
  outs <- list()
  add_out <- function(lbl, tp) {
    tp <- as.character(tp %||% "")
    if (nzchar(tp) && tp != "unknown" && tp != "NULL") {
      outs[[length(outs) + 1L]] <<- list(label = lbl, type = tp)
    }
  }

  # Case 1: bare tool symbol or tool name string
  tool_nm <- NULL
  if (is.symbol(expr) && !is.null(.fia_tool_entry(as.character(expr)))) {
    tool_nm <- as.character(expr)
  } else if (is.character(x) && length(x) == 1L && !is.null(.fia_tool_entry(x))) {
    tool_nm <- x
  }

  if (!is.null(tool_nm)) {
    t_entry <- .fia_tool_entry(tool_nm)
    rt <- as.character(t_entry$return_tag %||% t_entry$return_type %||% "")
    is_dt <- startsWith(rt, "dt(")
    rfields <- t_entry$return_fields %||% list()
    if (length(rfields) == 0L || !(startsWith(rt, "json(") || startsWith(rt, "list("))) {
      add_out("output", rt)
    }
    for (f in rfields) {
      ft <- if (is_dt) .fia_col_to_vec_type(f$type) else f$type
      add_out(paste0("$", f$name), ft)
      ct <- f$cpp_type %||% ""
      if (nzchar(ct) && ct %in% names(schemas)) {
        for (sf in schemas[[ct]]$fields %||% list()) {
          add_out(paste0("$", f$name, "$", sf$name), sf$type)
        }
      }
    }
  } else if (inherits(x, "fia_step_ref")) {
    u <- unclass(x)
    base_lbl <- paste(c(u$step, u$path), collapse = "$")
    ut <- as.character(u$type %||% "")
    is_dt <- startsWith(ut, "dt(")
    ufields <- u$fields %||% list()
    if (length(ufields) == 0L || !(startsWith(ut, "json(") || startsWith(ut, "list("))) {
      add_out(base_lbl, ut)
    }
    for (f in ufields) {
      ft <- if (is_dt) .fia_col_to_vec_type(f$type) else f$type
      add_out(paste0(base_lbl, "$", f$name), ft)
      ct <- f$cpp_type %||% ""
      if (nzchar(ct) && ct %in% names(schemas)) {
        for (sf in schemas[[ct]]$fields %||% list()) {
          add_out(paste0(base_lbl, "$", f$name, "$", sf$name), sf$type)
        }
      }
    }
  } else if (inherits(x, "fia_workflow")) {
    steps <- unclass(x)$steps
    if (length(steps) == 0L) {
      add_out("input", "fia_image")
      add_out("input$g", "fia_image(1ch)")
    } else {
      st <- steps[[length(steps)]]
      st_rt <- as.character(st$return_tag %||% "unknown")
      st_is_dt <- startsWith(st_rt, "dt(")
      st_fields <- st$return_fields %||% list()
      if (length(st_fields) == 0L || !(startsWith(st_rt, "json(") || startsWith(st_rt, "list("))) {
        add_out(st$id, st_rt)
      }
      for (f in st_fields) {
        ft <- if (st_is_dt) .fia_col_to_vec_type(f$type) else f$type
        add_out(paste0(st$id, "$", f$name), ft)
      }
    }
  } else if (data.table::is.data.table(x) || is.data.frame(x)) {
    add_out("output", .fia_infer_value_tag(x))
    for (cn in names(x)) add_out(paste0("$", cn), .fia_col_to_vec_type(.fia_infer_col_tag(x[[cn]])))
  } else if (inherits(x, "fia_result") || (is.list(x) && !is.object(x) && !is.null(names(x)))) {
    add_out("output", .fia_infer_value_tag(x))
    raw <- unclass(x)
    for (nm in names(raw)) add_out(paste0("$", nm), .fia_infer_value_tag(raw[[nm]]))
  } else {
    add_out("output", .fia_infer_value_tag(x))
  }

  # If structural outputs exist and include_scalars is FALSE, drop scalar fields
  if (!isTRUE(include_scalars) && length(outs) > 1L) {
    non_sc <- Filter(function(o) !.fia_is_scalar_currency(o$type), outs)
    if (length(non_sc) > 0L) outs <- non_sc
  }

  tools_list <- cat_obj$all_tools %||% cat_obj$autogen_tools
  rows <- list()

  for (t in tools_list) {
    t_type <- as.character(t$type %||% "workflow")
    if (!identical(type, "all") && !identical(t_type, type)) next

    matched_vias <- character(0)
    matched_params <- character(0)
    params <- t$params_detailed %||% list()
    if (length(params) == 0L) next

    # Match against parameter #1 OR any required structural parameter (e.g., labels in fia_measure_regions, H in fia_apply_homography)
    for (pi in seq_along(params)) {
      p <- params[[pi]]
      is_cfg <- !is.null(p$config_struct) && nzchar(p$config_struct)
      if (is_cfg) next
      eligible <- (pi == 1L) || (isTRUE(p$required) && !.fia_is_scalar_currency(p$type))
      if (!eligible) next

      hits <- Filter(function(o) .fia_type_compatible(o$type, p$type, is_config_param = FALSE), outs)
      if (length(hits) > 0L) {
        # Group by type cleanly
        lbls <- unique(vapply(hits, function(h) h$label, character(1)))
        tps  <- unique(vapply(hits, function(h) h$type, character(1)))
        lbl_str <- if (length(lbls) > 3L) paste0(paste(lbls[1:3], collapse = ", "), ", ...") else paste(lbls, collapse = ", ")
        matched_vias <- c(matched_vias, paste0(lbl_str, " <", tps[1L], ">"))
        matched_params <- c(matched_params, p$name)
      }
    }

    if (length(matched_params) > 0L) {
      rows[[length(rows) + 1L]] <- data.table::data.table(
        r_name     = as.character(t$r_name %||% ""),
        header     = as.character(t$header %||% ""),
        via_output = paste(unique(matched_vias), collapse = "; "),
        into_param = paste(unique(matched_params), collapse = ", "),
        inputs     = as.character(t$inputs_sig %||% ""),
        returns    = as.character(t$return_tag %||% t$return_type %||% ""),
        type       = t_type
      )
    }
  }

  dt <- if (length(rows) > 0L) {
    res <- data.table::rbindlist(rows)
    data.table::setorderv(res, c("header", "r_name"))
    res[]
  } else {
    data.table::data.table(
      r_name = character(), header = character(), via_output = character(),
      into_param = character(), inputs = character(), returns = character(), type = character()
    )[]
  }

  if (isTRUE(view)) {
    fia_view_tools(type = type, tool_names = dt$r_name)
    return(invisible(dt))
  }
  dt
}
