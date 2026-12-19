% Auto-generated from tools/include/fia/tools/geometry.hpp by tools/autogen_rfia.py
\encoding{UTF-8}
\name{fia_fit_robust_line_x_of_y}
\alias{fia_fit_robust_line_x_of_y}
\title{Robustly fit x(y) = intercept + slope * y using ordinary least squares followed by MAD-based...}
\description{
Robustly fit x(y) = intercept + slope * y using ordinary least squares followed by MAD-based outlier rejection and refit. Ideal for multi-band sub-degree stripe tilt refinement.
}
\usage{
fia_fit_robust_line_x_of_y(pts, mad_thresh = 2.5)
}
\arguments{
  \item{pts}{Point table/matrix with columns (x, y).}
  \item{mad_thresh}{Outlier rejection cutoff in MAD units from the initial OLS line (Numeric scalar. Default: 2.5.) Range: \code{> 0; slider ..10}.}
}
\value{
Named \code{list} (class \code{fia_line_fit_result}) with fields: \code{valid, slope, intercept, tilt_deg, inliers}.
}
\details{
Wraps C++17 \code{fia::tools::fitRobustLineXofY()} defined in \code{tools/include/fia/tools/geometry.hpp}.
All spatial coordinates use (0, 0) at the upper-left corner with +x right and +y down.
}
\seealso{\code{\link{fia_list_tools}}, \code{\link{fia_workflow}}, \code{\link{fia_inspect}}}
