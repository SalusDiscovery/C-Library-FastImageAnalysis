% Auto-generated from tools/include/fia/tools/signal.hpp by tools/autogen_rfia.py
\encoding{UTF-8}
\name{fia_find_peaks_1d}
\alias{fia_find_peaks_1d}
\title{Detect all local peaks (or valleys if valleys=true) separated by >= neigh_lim samples with h...}
\description{
Detect all local peaks (or valleys if valleys=true) separated by >= neigh_lim samples with height >= (min_h_rel ? min_h * max(y) : min_h) (matches .Rprofile::getPeaks).
}
\usage{
fia_find_peaks_1d(x, y, neigh_lim = 5, min_h = 0.1, min_h_rel = TRUE, valleys = FALSE)
}
\arguments{
  \item{x}{Numeric 1D vector.}
  \item{y}{Numeric 1D vector.}
  \item{neigh_lim}{Integer scalar. Default: 5.}
  \item{min_h}{Numeric scalar. Default: 0.1.}
  \item{min_h_rel}{Logical scalar. Default: TRUE.}
  \item{valleys}{Logical scalar. Default: FALSE.}
}
\value{
A \code{data.table} with columns derived from \code{Peak1D} (\code{index, x, y}).
}
\details{
Wraps C++17 \code{fia::tools::findPeaks1D()} defined in \code{tools/include/fia/tools/signal.hpp}.
All spatial coordinates use (0, 0) at the upper-left corner with +x right and +y down.
}
\seealso{\code{\link{fia_list_tools}}, \code{\link{fia_workflow}}, \code{\link{fia_inspect}}}
