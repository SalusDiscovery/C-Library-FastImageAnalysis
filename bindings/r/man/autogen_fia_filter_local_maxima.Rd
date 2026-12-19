% Auto-generated from tools/include/fia/tools/filter.hpp by tools/autogen_rfia.py
\encoding{UTF-8}
\name{fia_filter_local_maxima}
\alias{fia_filter_local_maxima}
\title{Find 2D local maxima separated by at least `min_spacing` pixels (Chebyshev / Euclidean NMS),...}
\description{
Find 2D local maxima separated by at least `min_spacing` pixels (Chebyshev / Euclidean NMS), with value >= min_value, excluding pixels within `border_margin` of image borders. Returned sorted in descending order of `value`.
}
\usage{
fia_filter_local_maxima(img, min_spacing, min_value = 0.0, border_margin = 0)
}
\arguments{
  \item{img}{A 1-channel \code{fia_image} (e.g., \code{img$g}).}
  \item{min_spacing}{Minimum pixel separation between accepted local maxima (Integer scalar.) Range: \code{>= 1; slider ..100}.}
  \item{min_value}{Minimum pixel intensity required for a local maximum to be kept (Numeric scalar. Default: 0.0.)}
  \item{border_margin}{Width in pixels excluded along all four image borders (Integer scalar. Default: 0.) Range: \code{>= 0; slider ..100}.}
}
\value{
A \code{data.table} with columns derived from \code{Peak2D} (\code{x, y, value}).
}
\details{
Wraps C++17 \code{fia::tools::findLocalMaxima2D()} defined in \code{tools/include/fia/tools/filter.hpp}.
All spatial coordinates use (0, 0) at the upper-left corner with +x right and +y down.
}
\seealso{\code{\link{fia_list_tools}}, \code{\link{fia_workflow}}, \code{\link{fia_inspect}}}
