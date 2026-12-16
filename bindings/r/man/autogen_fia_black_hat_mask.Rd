% Auto-generated from tools/include/fia/tools/morphology.hpp by tools/autogen_rfia.py
\encoding{UTF-8}
\name{fia_black_hat_mask}
\alias{fia_black_hat_mask}
\title{C++ fia::tools::blackHatMask wrapper}
\description{
Auto-wrapped C++17 primitive fia::tools::blackHatMask() from tools/include/fia/tools/morphology.hpp.
}
\usage{
fia_black_hat_mask(mask, radius = 3, shape = "disk")
}
\arguments{
  \item{mask}{A binary \code{fia_mask} object.}
  \item{radius}{Integer scalar. Default: 3.}
  \item{shape}{Character string (StructElemShape). One of: \code{"disk", "box", "cross"}. Default: \code{"disk"}.}
}
\value{
A binary \code{fia_mask} (0/1 uint8 stored on the C++ heap).
}
\details{
Wraps C++17 \code{fia::tools::blackHatMask()} defined in \code{tools/include/fia/tools/morphology.hpp}.
All spatial coordinates use (0, 0) at the upper-left corner with +x right and +y down.
}
\seealso{\code{\link{fia_list_tools}}, \code{\link{fia_workflow}}, \code{\link{fia_inspect}}}
