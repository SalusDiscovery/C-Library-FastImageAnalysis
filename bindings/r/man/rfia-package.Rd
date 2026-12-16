\name{rfia-package}
\alias{rfia-package}
\alias{rfia}
\docType{package}
\title{Interactive C++17 FastImageAnalysis Workflows from R}
\description{
Zero-copy R interface to \code{C-Library-FastImageAnalysis} (\code{fia::tools} and \code{fia::computers}).
Heavy images (\code{fia_image}), binary masks (\code{fia_mask}), integer label maps (\code{fia_labels}),
gradient fields, integral images, homographies, and calibration models live on the C++17 heap while
you orchestrate workflows line-by-line or via composable DAG pipelines from R.
}
\details{
Key entry points:
\itemize{
  \item \code{\link{fia_list_tools}}: Browse all auto-discovered C++ tools and arguments.
  \item \code{\link{fia_update_tools}}: Auto-scan C++ headers, regenerate wrappers + help docs, and rebuild \code{rfia}.
  \item \code{\link{fia_read_image}}, \code{\link{fia_write_image}}, \code{\link{as_fia_image}}, \code{\link{as_ebimage}}: Lossless PNG & 32-bit TIFF I/O and R interop.
  \item \code{\link{fia_workflow}}, \code{\link{fia_step}}, \code{\link{fia_run}}, \code{\link{fia_run_batch}}, \code{\link{fia_run_table}}: Composable DAG workflows and disk-backed batch runs.
  \item \code{\link{fia_features}}, \code{\link{fia_measure_regions}}: Parallel C++ region feature extraction returning \code{data.table}.
  \item \code{\link{fia_view}}, \code{\link{fia_inspect}}: Static plots with \code{+} overlays and non-blocking 3-level HTML5 Canvas RStudio Viewer.
  \item \code{\link{fia_mem_stats}}, \code{\link{fia_mem_limit}}, \code{\link{fia_release}}, \code{\link{fia_with_scope}}: Live C++ heap telemetry and deterministic memory safeguards.
}
}
