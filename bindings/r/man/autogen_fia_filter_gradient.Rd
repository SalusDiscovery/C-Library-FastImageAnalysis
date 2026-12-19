% Auto-generated from tools/include/fia/tools/filter.hpp by tools/autogen_rfia.py
\encoding{UTF-8}
\name{fia_filter_gradient}
\alias{fia_filter_gradient}
\title{Compute isotropic 2D GradientField2D on `roi` (or full image if `roi.empty()`)}
\description{
Compute isotropic 2D GradientField2D on `roi` (or full image if `roi.empty()`). Internally pads by ceil(3*sigma)+1 inside `img` so ROI borders have no smoothing artifacts.
}
\usage{
fia_filter_gradient(img, sigma = 1.1, roi = NULL)
}
\arguments{
  \item{img}{A 1-channel \code{fia_image} (e.g., \code{img$g}).}
  \item{sigma}{Isotropic Gaussian pre-smoothing sigma (px) applied before Scharr gradient differentiation (Numeric scalar. Default: 1.1.) Range: \code{> 0; slider ..15}.}
  \item{roi}{Rectangle \code{c(x, y, width, height)} or \code{list(x, y, width, height)} (optional; default NULL).}
}
\value{
A \code{fia_grad_field} C++ handle (access \code{$gx}, \code{$gy}, \code{$smooth}).
}
\details{
Wraps C++17 \code{fia::tools::computeGradientField2D()} defined in \code{tools/include/fia/tools/filter.hpp}.
All spatial coordinates use (0, 0) at the upper-left corner with +x right and +y down.
}
\seealso{\code{\link{fia_list_tools}}, \code{\link{fia_workflow}}, \code{\link{fia_inspect}}}
