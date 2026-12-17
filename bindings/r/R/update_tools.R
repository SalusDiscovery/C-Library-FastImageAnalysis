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

.fia_infer_value_tag <- function(x) {
  if (is.null(x)) return("NULL")
  if (inherits(x, "fia_step_ref")) {
    return(unclass(x)$type %||% "unknown")
  }
  if (inherits(x, "fia_image")) {
    return(if (length(x) == 1L) "img:1ch" else "img")
  }
  if (inherits(x, "fia_mask")) return("mask")
  if (inherits(x, "fia_labels")) return("labels")
  if (inherits(x, "fia_roi")) return("roi")
  if (inherits(x, "fia_roi_set")) return("rois")
  if (inherits(x, "fia_grad_field")) return("grad_field")
  if (inherits(x, "fia_homography")) return("homography")
  if (inherits(x, "fia_fiducial_model")) return("fiducial_model")
  if (inherits(x, "fia_file_ref")) return(paste0("file_ref(", x$kind %||% "img", ")"))
  if (data.table::is.data.table(x) || is.data.frame(x)) {
    cols <- names(x)
    shown <- paste(utils::head(cols, 5L), collapse = ", ")
    if (length(cols) > 5L) shown <- paste0(shown, ", ...")
    return(paste0("dt(", shown, ")"))
  }
  if (is.numeric(x)) {
    if (length(x) == 1L) return(if (is.integer(x)) "int" else "num")
    if (length(x) == 2L) return("pt(x,y)")
    return(if (is.integer(x)) "vec:int" else "vec:num")
  }
  if (is.logical(x)) return(if (length(x) == 1L) "bool" else "vec:bool")
  if (is.character(x)) return(if (length(x) == 1L) "str" else "vec:str")
  if (is.list(x)) return("list")
  paste(class(x), collapse = "/")
}

.fia_currency_matches <- function(query, target) {
  q <- tolower(trimws(as.character(query)))
  t <- tolower(trimws(as.character(target)))
  if (!nzchar(q) || !nzchar(t)) return(FALSE)
  # Exact or substring match, plus img <-> img:1ch compatibility
  if (q == "img" && grepl("^img", t)) return(TRUE)
  if (q == "img:1ch" && (t == "img" || grepl("img", t))) return(TRUE)
  if (q == "vec:num" && grepl("vec:num", t, fixed = TRUE)) return(TRUE)
  if (q == "vec:int" && grepl("vec:int", t, fixed = TRUE)) return(TRUE)
  grepl(q, t, fixed = TRUE)
}

#' List Available fia::tools With 5-Currency Input/Output Signatures
#'
#' Shows all auto-discovered C++17 `fia::tools` and high-level `rfia` tools with
#' typed input parameters (`name<type=default>`) and expanded return structures
#' (`list{field<type>, ...}` or `dt(col1, col2, ...)`), making it immediately clear
#' how outputs from one tool wire into inputs of the next.
#'
#' @param type Filter by tool category: `"workflow"` (default, ~112 workflow-ready tools),
#'   `"low_level"` (internal math/snap helpers), or `"all"` (every exposed tool).
#' @param header Optional substring filter on source header (e.g. `"morphology"`, `"signal"`, `"roi"`, `"io"`).
#' @param accepts Optional filter for tools whose primary input accepts a given currency tag
#'   (e.g. `"vec:num"`, `"img:1ch"`, `"mask"`, `"labels"`, `"rois"`), OR pass an actual R object /
#'   `wf$step` reference (e.g. `fia_list_tools(accepts = prof$signal)` or `fia_list_tools(accepts = wf$prof$signal)`).
#' @param returns Optional substring filter on return currency tag (e.g. `"mask"`, `"labels"`, `"vec:num"`, `"img"`).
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

#' Inspect Detailed Input/Output Wiring Card for Any rfia Tool
#'
#' Displays the C++ description, typed input parameters with defaults, expanded
#' return `$field` names and currency types, and compatible downstream tools.
#'
#' @param tool A tool name string (e.g. `"fia_extract_line_profile"`) or bare function (`fia_extract_line_profile`).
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
  if (length(t$params_detailed) == 0L) {
    cat("  (none)\n")
  } else {
    for (p in t$params_detailed) {
      def_txt <- if (!is.null(p$default)) paste0(" = ", p$default) else if (!isTRUE(p$required)) " (optional)" else ""
      cat(sprintf("  %-18s <%s>%s\n", p$name, p$type, def_txt))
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
  invisible(t)
}

#' Inspect the 5-Currency Schema of Any rfia Object, Result, Tool, or Workflow
#'
#' Works uniformly on:
#' - A `fia_workflow`: returns a `data.table` of every step, its inferred output currency, and available `$fields`.
#' - A `fia_step_ref` (`wf$als`): shows its inferred currency and available `$fields`.
#' - A `fia_result` (e.g. `prof`, `als`) or any R/rfia object: returns a `data.table` of `$field` names, currency tags, and sizes.
#' - A `fia_*` tool name or function: delegates to `fia_tool_info()`.
#'
#' @param x A `fia_workflow`, `fia_step_ref`, `fia_result`, `fia_image`, tool function/name, or R list.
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
