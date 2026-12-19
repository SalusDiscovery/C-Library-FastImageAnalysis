% Auto-generated from tools/include/fia/tools/morphology.hpp by tools/autogen_rfia.py
\encoding{UTF-8}
\name{fia_thresh_band}
\alias{fia_thresh_band}
\title{C++ fia::tools::thresholdBandMask wrapper}
\description{
Auto-wrapped C++17 primitive fia::tools::thresholdBandMask() from tools/include/fia/tools/morphology.hpp.
}
\usage{
fia_thresh_band(img, lo, hi, invert = FALSE)
}
\arguments{
  \item{img}{A 1-channel \code{fia_image} (e.g., \code{img$g}).}
  \item{lo}{Lower intensity bound of the pass-band (inclusive) (Numeric scalar.)}
  \item{hi}{Upper intensity bound of the pass-band (inclusive) (Numeric scalar.)}
  \item{invert}{TRUE selects pixels outside [lo, hi]; FALSE selects pixels inside [lo, hi] (Logical scalar. Default: FALSE.)}
}
\value{
A binary \code{fia_mask} (0/1 uint8 stored on the C++ heap).
}
\details{
Wraps C++17 \code{fia::tools::thresholdBandMask()} defined in \code{tools/include/fia/tools/morphology.hpp}.
All spatial coordinates use (0, 0) at the upper-left corner with +x right and +y down.
}
\seealso{\code{\link{fia_list_tools}}, \code{\link{fia_workflow}}, \code{\link{fia_inspect}}}
