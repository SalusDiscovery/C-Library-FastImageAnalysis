% Auto-generated from tools/include/fia/tools/morphology.hpp by tools/autogen_rfia.py
\encoding{UTF-8}
\name{fia_thresh_adaptive}
\alias{fia_thresh_adaptive}
\title{C++ fia::tools::adaptiveThresholdMask wrapper}
\description{
Auto-wrapped C++17 primitive fia::tools::adaptiveThresholdMask() from tools/include/fia/tools/morphology.hpp.
}
\usage{
fia_thresh_adaptive(img, window_radius = 15, offset = 0.0, gaussian = FALSE, invert = FALSE)
}
\arguments{
  \item{img}{A 1-channel \code{fia_image} (e.g., \code{img$g}).}
  \item{window_radius}{Integer scalar. Default: 15. Range: \code{>= 1; slider ..100}.}
  \item{offset}{Numeric scalar. Default: 0.0. Range: \code{slider -50..50}.}
  \item{gaussian}{Logical scalar. Default: FALSE.}
  \item{invert}{Logical scalar. Default: FALSE.}
}
\value{
A binary \code{fia_mask} (0/1 uint8 stored on the C++ heap).
}
\details{
Wraps C++17 \code{fia::tools::adaptiveThresholdMask()} defined in \code{tools/include/fia/tools/morphology.hpp}.
All spatial coordinates use (0, 0) at the upper-left corner with +x right and +y down.
}
\seealso{\code{\link{fia_list_tools}}, \code{\link{fia_workflow}}, \code{\link{fia_inspect}}}
