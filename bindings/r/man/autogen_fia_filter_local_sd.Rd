% Auto-generated from tools/include/fia/tools/background.hpp by tools/autogen_rfia.py
\encoding{UTF-8}
\name{fia_filter_local_sd}
\alias{fia_filter_local_sd}
\title{Circular-neighborhood local standard deviation filter (edge-clamped, matches ImageJ RankFilt...}
\description{
Circular-neighborhood local standard deviation filter (edge-clamped, matches ImageJ RankFilters.STDEV).
}
\usage{
fia_filter_local_sd(img, radius = 2.0)
}
\arguments{
  \item{img}{A 1-channel \code{fia_image} (e.g., \code{img$g}).}
  \item{radius}{Circular neighborhood disk radius in pixels (Numeric scalar. Default: 2.0.) Range: \code{>= 1; slider ..25}.}
}
\value{
A 1-channel \code{fia_image} (float32 stored on the C++ heap).
}
\details{
Wraps C++17 \code{fia::tools::localStdDev2D()} defined in \code{tools/include/fia/tools/background.hpp}.
All spatial coordinates use (0, 0) at the upper-left corner with +x right and +y down.
}
\seealso{\code{\link{fia_list_tools}}, \code{\link{fia_workflow}}, \code{\link{fia_inspect}}}
