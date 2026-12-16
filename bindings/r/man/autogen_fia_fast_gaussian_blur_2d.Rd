% Auto-generated from tools/include/fia/tools/filter.hpp by tools/autogen_rfia.py
\encoding{UTF-8}
\name{fia_fast_gaussian_blur_2d}
\alias{fia_fast_gaussian_blur_2d}
\title{Fast O(1)/pixel 3-pass box approximation to a 2D Gaussian blur (Wells/Kovesi)}
\description{
Fast O(1)/pixel 3-pass box approximation to a 2D Gaussian blur (Wells/Kovesi). Runtime is independent of sigma — ideal for large smoothing kernels in real-time video.
}
\usage{
fia_fast_gaussian_blur_2d(img, sigma_x, sigma_y = -1.0)
}
\arguments{
  \item{img}{A 1-channel \code{fia_image} (e.g., \code{img$g}).}
  \item{sigma_x}{Numeric scalar.}
  \item{sigma_y}{Numeric scalar. Default: -1.0.}
}
\value{
A 1-channel \code{fia_image} (float32 stored on the C++ heap).
}
\details{
Wraps C++17 \code{fia::tools::fastGaussianBlur2D()} defined in \code{tools/include/fia/tools/filter.hpp}.
All spatial coordinates use (0, 0) at the upper-left corner with +x right and +y down.
}
\seealso{\code{\link{fia_list_tools}}, \code{\link{fia_workflow}}, \code{\link{fia_inspect}}}
