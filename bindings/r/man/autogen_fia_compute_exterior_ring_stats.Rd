% Auto-generated from tools/include/fia/tools/tube_analysis.hpp by tools/autogen_rfia.py
\encoding{UTF-8}
\name{fia_compute_exterior_ring_stats}
\alias{fia_compute_exterior_ring_stats}
\title{Sample median, MAD (1.4826-scaled with IQR fallback), and annulus mask outside circle (cx, c...}
\description{
Sample median, MAD (1.4826-scaled with IQR fallback), and annulus mask outside circle (cx, cy, radius).
}
\usage{
fia_compute_exterior_ring_stats(img, cx, cy, radius, ext_gap_px, ext_width_px)
}
\arguments{
  \item{img}{A 1-channel \code{fia_image} (e.g., \code{img$g}).}
  \item{cx}{Numeric scalar.}
  \item{cy}{Numeric scalar.}
  \item{radius}{Numeric scalar.}
  \item{ext_gap_px}{Numeric scalar.}
  \item{ext_width_px}{Numeric scalar.}
}
\value{
Named \code{list} (class \code{fia_exterior_stats_result}) with fields: \code{median, mad, mask}.
}
\details{
Wraps C++17 \code{fia::tools::computeExteriorRingStats()} defined in \code{tools/include/fia/tools/tube_analysis.hpp}.
All spatial coordinates use (0, 0) at the upper-left corner with +x right and +y down.
}
\seealso{\code{\link{fia_list_tools}}, \code{\link{fia_workflow}}, \code{\link{fia_inspect}}}
