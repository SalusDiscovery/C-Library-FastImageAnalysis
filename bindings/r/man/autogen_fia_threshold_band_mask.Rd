% Auto-generated from tools/include/fia/tools/morphology.hpp by tools/autogen_rfia.py
\encoding{UTF-8}
\name{fia_threshold_band_mask}
\alias{fia_threshold_band_mask}
\title{C++ fia::tools::thresholdBandMask wrapper}
\description{
Auto-wrapped C++17 primitive fia::tools::thresholdBandMask() from tools/include/fia/tools/morphology.hpp.
}
\usage{
fia_threshold_band_mask(img, lo, hi, invert = FALSE)
}
\arguments{
  \item{img}{A 1-channel \code{fia_image} (e.g., \code{img$g}).}
  \item{lo}{Numeric scalar.}
  \item{hi}{Numeric scalar.}
  \item{invert}{Logical scalar. Default: FALSE.}
}
\value{
A binary \code{fia_mask} (0/1 uint8 stored on the C++ heap).
}
\details{
Wraps C++17 \code{fia::tools::thresholdBandMask()} defined in \code{tools/include/fia/tools/morphology.hpp}.
All spatial coordinates use (0, 0) at the upper-left corner with +x right and +y down.
}
\seealso{\code{\link{fia_list_tools}}, \code{\link{fia_workflow}}, \code{\link{fia_inspect}}}
