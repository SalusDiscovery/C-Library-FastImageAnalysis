% Auto-generated from tools/include/fia/tools/filter.hpp by tools/autogen_rfia.py
\encoding{UTF-8}
\name{fia_measure_connected_region_bfs}
\alias{fia_measure_connected_region_bfs}
\title{Fast single-seed BFS flood-fill starting at (seed_x, seed_y) over pixels >= threshold}
\description{
Fast single-seed BFS flood-fill starting at (seed_x, seed_y) over pixels >= threshold. Computes exact geometric centroid, intensity-weighted centroid, bbox, and 2nd-moment pose.
}
\usage{
fia_measure_connected_region_bfs(img, seed_x, seed_y, threshold, eight_connected = TRUE)
}
\arguments{
  \item{img}{A 1-channel \code{fia_image} (e.g., \code{img$g}).}
  \item{seed_x}{Starting pixel x-coordinate for flood-fill (Integer scalar.)}
  \item{seed_y}{Starting pixel y-coordinate for flood-fill (Integer scalar.)}
  \item{threshold}{Minimum pixel intensity included in the connected region (Numeric scalar.)}
  \item{eight_connected}{TRUE uses 8-neighbor connectivity (including diagonals); FALSE uses 4-neighbor connectivity (Logical scalar. Default: TRUE.)}
}
\value{
Named \code{list} (class \code{fia_region_stats}) with fields: \code{valid, area, centroid_x, centroid_y, weighted_cx, weighted_cy, bbox, angle_deg, major_length, minor_length, mean_value, max_value}.
}
\details{
Wraps C++17 \code{fia::tools::measureConnectedRegionBFS()} defined in \code{tools/include/fia/tools/filter.hpp}.
All spatial coordinates use (0, 0) at the upper-left corner with +x right and +y down.
}
\seealso{\code{\link{fia_list_tools}}, \code{\link{fia_workflow}}, \code{\link{fia_inspect}}}
