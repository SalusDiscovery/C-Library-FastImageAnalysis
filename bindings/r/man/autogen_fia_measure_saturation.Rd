% Auto-generated from tools/include/fia/tools/color.hpp by tools/autogen_rfia.py
\encoding{UTF-8}
\name{fia_measure_saturation}
\alias{fia_measure_saturation}
\title{Glare/saturation metric: fraction of pixels >= thresh inside roi (or full image), in [0, 1]}
\description{
Glare/saturation metric: fraction of pixels >= thresh inside roi (or full image), in [0, 1].
}
\usage{
fia_measure_saturation(img, thresh = 252.0, roi = NULL)
}
\arguments{
  \item{img}{A 1-channel \code{fia_image} (e.g., \code{img$g}).}
  \item{thresh}{Intensity threshold at or above which pixels count as saturated (Numeric scalar. Default: 252.0.)}
  \item{roi}{Rectangle \code{c(x, y, width, height)} or \code{list(x, y, width, height)} (optional; default NULL).}
}
\value{
Numeric scalar.
}
\details{
Wraps C++17 \code{fia::tools::computeSaturationFraction()} defined in \code{tools/include/fia/tools/color.hpp}.
All spatial coordinates use (0, 0) at the upper-left corner with +x right and +y down.
}
\seealso{\code{\link{fia_list_tools}}, \code{\link{fia_workflow}}, \code{\link{fia_inspect}}}
