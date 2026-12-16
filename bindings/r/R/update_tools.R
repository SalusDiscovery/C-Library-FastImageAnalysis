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
#' Automatically scans C-Library-FastImageAnalysis/tools/include/fia/tools/*.hpp,
#' regenerates Rcpp bindings for any new or modified C++ tools/configs/enums,
#' compiles the updated C++17 library, and installs rfia.
#'
#' @param pkg_dir Optional path to `bindings/r`. Auto-detected from the last build stamp if omitted.
#' @param restart_rstudio If TRUE and running inside RStudio, cleanly restarts R and runs `library(rfia)`.
#' @export
fia_update_tools <- function(pkg_dir = NULL, restart_rstudio = interactive()) {
  if (is.null(pkg_dir)) {
    stamp <- .fia_read_stamp()
    pkg_dir <- stamp$pkg_dir
  }
  if (is.null(pkg_dir) || !dir.exists(pkg_dir)) {
    stop("Could not locate rfia source directory. Pass `pkg_dir = '.../bindings/r'`.")
  }
  r_bin <- file.path(R.home("bin"), "R")
  message("Rebuilding rfia from: ", pkg_dir)
  status <- system2(r_bin, c("CMD", "INSTALL", "--no-multiarch", "--with-keep.source", shQuote(pkg_dir)))
  if (status != 0L) {
    stop("rfia rebuild failed with exit status ", status)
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
