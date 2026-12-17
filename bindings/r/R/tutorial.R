# Open the Bundled Illustrated `rfia` PDF Tutorial in the System Default PDF Viewer

#' Open the Illustrated rfia Tutorial PDF
#'
#' Opens the bundled illustrated `rfia` PDF tutorial (clickable Table of Contents,
#' coordinate system & 5 data currencies, branching `fia_workflow() + fia_step()` examples,
#' `Cmd+Enter` live `wf$` / `wf$.` autocompletion walkthrough, `fia_view_tools()` &
#' `fia_inspect()` captures, `data.table` batching, disk storage, and memory safeguards)
#' in your operating system's default PDF viewer (Preview on macOS, default PDF app on
#' Windows/Linux).
#'
#' @param open Logical; if `TRUE` (default), launches the PDF in the system default PDF viewer.
#'   Set `FALSE` to only return the path to the bundled PDF file.
#' @return Invisibly returns the path to `rfia_tutorial.pdf`.
#' @export
fia_tutorial <- function(open = TRUE) {
  pdf_path <- system.file("doc", "rfia_tutorial.pdf", package = "rfia")
  if (!nzchar(pdf_path) || !file.exists(pdf_path)) {
    stop("Bundled rfia_tutorial.pdf not found. Reinstall rfia with fia_update_tools().")
  }
  if (isTRUE(open)) {
    sysname <- Sys.info()[["sysname"]]
    if (identical(sysname, "Darwin")) {
      system2("open", shQuote(pdf_path), wait = FALSE)
    } else if (identical(sysname, "Windows")) {
      shell.exec(normalizePath(pdf_path, winslash = "\\"))
    } else if (nzchar(Sys.which("xdg-open"))) {
      system2("xdg-open", shQuote(pdf_path), wait = FALSE)
    } else {
      utils::browseURL(pdf_path)
    }
  }
  invisible(pdf_path)
}
