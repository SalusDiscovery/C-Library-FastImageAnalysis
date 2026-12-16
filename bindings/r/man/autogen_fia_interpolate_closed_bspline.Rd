% Auto-generated from tools/include/fia/tools/blob_snap.hpp by tools/autogen_rfia.py
\encoding{UTF-8}
\name{fia_interpolate_closed_bspline}
\alias{fia_interpolate_closed_bspline}
\title{Exact O(K) periodic cubic B-spline interpolation: find control points P_k such that the clos...}
\description{
Exact O(K) periodic cubic B-spline interpolation: find control points P_k such that the closed uniform cubic B-spline passes EXACTLY through every input point Q_k (zero shrinkage).
}
\usage{
fia_interpolate_closed_bspline(curve_points)
}
\arguments{
  \item{curve_points}{Point table/matrix with columns (x, y).}
}
\value{
A \code{data.table} with columns \code{x} and \code{y}.
}
\details{
Wraps C++17 \code{fia::tools::interpolateClosedBSpline()} defined in \code{tools/include/fia/tools/blob_snap.hpp}.
All spatial coordinates use (0, 0) at the upper-left corner with +x right and +y down.
}
\seealso{\code{\link{fia_list_tools}}, \code{\link{fia_workflow}}, \code{\link{fia_inspect}}}
