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

#' List All Auto-Discovered C++ fia::tools Available in rfia
#'
#' @param header Optional substring filter on header name (e.g. `"morphology"`, `"signal"`, `"snap"`).
#' @return A `data.table` of available `fia_*()` tools, their C++ names, source headers, and arguments.
#' @export
fia_list_tools <- function(header = NULL) {
  p <- system.file("tools_catalog.json", package = "rfia")
  if (!nzchar(p) || !file.exists(p)) {
    stop("tools_catalog.json not found. Reinstall rfia with fia_update_tools().")
  }
  cat_obj <- jsonlite::fromJSON(p, simplifyDataFrame = TRUE)
  dt <- data.table::as.data.table(cat_obj$autogen_tools)
  if ("params" %in% names(dt)) {
    dt[, params := vapply(params, function(x) paste(x, collapse = ", "), character(1))]
  }
  if (!is.null(header) && nzchar(header)) {
    dt <- dt[grepl(header, header, ignore.case = TRUE)]
  }
  data.table::setorderv(dt, c("header", "r_name"))
  dt[]
}
