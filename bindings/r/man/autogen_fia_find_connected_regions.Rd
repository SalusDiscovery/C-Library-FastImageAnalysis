% Auto-generated from tools/include/fia/tools/filter.hpp by tools/autogen_rfia.py
\encoding{UTF-8}
\name{fia_find_connected_regions}
\alias{fia_find_connected_regions}
\title{Full-image connected-component segmentation over pixels >= threshold (or <= threshold if inv...}
\description{
Full-image connected-component segmentation over pixels >= threshold (or <= threshold if invert=true). Returns regions with area >= min_area, sorted descending by area.
}
\usage{
fia_find_connected_regions(img, threshold, min_area = 10, eight_connected = TRUE, invert = FALSE)
}
\arguments{
  \item{img}{A 1-channel \code{fia_image} (e.g., \code{img$g}).}
  \item{threshold}{Intensity cutoff separating foreground from background (Numeric scalar.)}
  \item{min_area}{Minimum region area in pixels required to keep a component (Integer scalar. Default: 10.) Range: \code{>= 1; slider ..10000}.}
  \item{eight_connected}{TRUE uses 8-neighbor connectivity; FALSE uses 4-neighbor connectivity (Logical scalar. Default: TRUE.)}
  \item{invert}{TRUE selects dark regions (<= threshold); FALSE selects bright regions (>= threshold) (Logical scalar. Default: FALSE.)}
}
\value{
A \code{data.table} with columns derived from \code{RegionStats} (\code{valid, area, centroid_x, centroid_y, weighted_cx, weighted_cy, bbox, angle_deg, major_length, minor_length, mean_value, max_value}).
}
\details{
Wraps C++17 \code{fia::tools::findConnectedRegions()} defined in \code{tools/include/fia/tools/filter.hpp}.
All spatial coordinates use (0, 0) at the upper-left corner with +x right and +y down.
}
\seealso{\code{\link{fia_list_tools}}, \code{\link{fia_workflow}}, \code{\link{fia_inspect}}}
