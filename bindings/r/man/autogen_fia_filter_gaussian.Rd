% Auto-generated from tools/include/fia/tools/filter.hpp by tools/autogen_rfia.py
\encoding{UTF-8}
\name{fia_filter_gaussian}
\alias{fia_filter_gaussian}
\title{Separable 2-pass 2D Gaussian blur with edge-replication border padding}
\description{
Separable 2-pass 2D Gaussian blur with edge-replication border padding. If sigma <= 0 and radius > 0, derives OpenCV-compatible sigma from ksize = 2*radius + 1. If radius <= 0 and sigma > 0, uses radius = ceil(3 * sigma).
}
\usage{
fia_filter_gaussian(img, sigma_x, sigma_y = -1.0, radius_x = 0, radius_y = 0)
}
\arguments{
  \item{img}{A 1-channel \code{fia_image} (e.g., \code{img$g}).}
  \item{sigma_x}{Horizontal Gaussian standard deviation in pixels (0 derives from radius_x) (Numeric scalar.) Range: \code{>= 0; slider ..25}.}
  \item{sigma_y}{Vertical Gaussian standard deviation in pixels (<0 copies sigma_x) (Numeric scalar. Default: -1.0.) Range: \code{>= -1; slider ..25}.}
  \item{radius_x}{Horizontal kernel half-width in pixels (0 auto-uses ceil(3 * sigma_x)) (Integer scalar. Default: 0.) Range: \code{>= 0; slider ..50}.}
  \item{radius_y}{Vertical kernel half-width in pixels (0 auto-uses ceil(3 * sigma_y)) (Integer scalar. Default: 0.) Range: \code{>= 0; slider ..50}.}
}
\value{
A 1-channel \code{fia_image} (float32 stored on the C++ heap).
}
\details{
Wraps C++17 \code{fia::tools::gaussianBlur2D()} defined in \code{tools/include/fia/tools/filter.hpp}.
All spatial coordinates use (0, 0) at the upper-left corner with +x right and +y down.
}
\seealso{\code{\link{fia_list_tools}}, \code{\link{fia_workflow}}, \code{\link{fia_inspect}}}
