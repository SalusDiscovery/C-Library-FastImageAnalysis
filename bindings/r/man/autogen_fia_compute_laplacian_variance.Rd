% Auto-generated from tools/include/fia/tools/color.hpp by tools/autogen_rfia.py
\encoding{UTF-8}
\name{fia_compute_laplacian_variance}
\alias{fia_compute_laplacian_variance}
\title{Focus/sharpness metric: variance of the discrete 3x3 Laplacian response inside roi (or full ...}
\description{
Focus/sharpness metric: variance of the discrete 3x3 Laplacian response inside roi (or full image).
}
\usage{
fia_compute_laplacian_variance(img, roi = NULL)
}
\arguments{
  \item{img}{A 1-channel \code{fia_image} (e.g., \code{img$g}).}
  \item{roi}{Rectangle \code{c(x, y, width, height)} or \code{list(x, y, width, height)} (optional; default NULL).}
}
\value{
Numeric scalar.
}
\details{
Wraps C++17 \code{fia::tools::computeLaplacianVariance()} defined in \code{tools/include/fia/tools/color.hpp}.
All spatial coordinates use (0, 0) at the upper-left corner with +x right and +y down.
}
\seealso{\code{\link{fia_list_tools}}, \code{\link{fia_workflow}}, \code{\link{fia_inspect}}}
