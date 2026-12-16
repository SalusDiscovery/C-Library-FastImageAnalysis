% Auto-generated from tools/include/fia/tools/snap_engine.hpp by tools/autogen_rfia.py
\encoding{UTF-8}
\name{fia_compute_padded_polygon_roi}
\alias{fia_compute_padded_polygon_roi}
\title{Compute a tight padded ROI in source image coordinates enclosing a polygon in rectified space}
\description{
Compute a tight padded ROI in source image coordinates enclosing a polygon in rectified space.
}
\usage{
fia_compute_padded_polygon_roi(img, poly_rect, margin_rect, margin_px, H = NULL)
}
\arguments{
  \item{img}{A 1-channel \code{fia_image} (e.g., \code{img$g}).}
  \item{poly_rect}{Point table/matrix with columns (x, y).}
  \item{margin_rect}{Numeric scalar.}
  \item{margin_px}{Numeric scalar.}
  \item{H}{A \code{fia_homography} 3x3 projective transform handle (optional; default NULL).}
}
\value{
Named list \code{list(x, y, width, height)}.
}
\details{
Wraps C++17 \code{fia::tools::computePaddedPolygonROI()} defined in \code{tools/include/fia/tools/snap_engine.hpp}.
All spatial coordinates use (0, 0) at the upper-left corner with +x right and +y down.
}
\seealso{\code{\link{fia_list_tools}}, \code{\link{fia_workflow}}, \code{\link{fia_inspect}}}
