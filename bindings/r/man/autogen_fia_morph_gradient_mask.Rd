% Auto-generated from tools/include/fia/tools/morphology.hpp by tools/autogen_rfia.py
\encoding{UTF-8}
\name{fia_morph_gradient_mask}
\alias{fia_morph_gradient_mask}
\title{C++ fia::tools::morphGradientMask wrapper}
\description{
Auto-wrapped C++17 primitive fia::tools::morphGradientMask() from tools/include/fia/tools/morphology.hpp.
}
\usage{
fia_morph_gradient_mask(mask, radius = 1, shape = "disk")
}
\arguments{
  \item{mask}{A binary \code{fia_mask} object.}
  \item{radius}{Integer scalar. Default: 1.}
  \item{shape}{Character string (StructElemShape). One of: \code{"disk", "box", "cross"}. Default: \code{"disk"}.}
}
\value{
A binary \code{fia_mask} (0/1 uint8 stored on the C++ heap).
}
\details{
Wraps C++17 \code{fia::tools::morphGradientMask()} defined in \code{tools/include/fia/tools/morphology.hpp}.
All spatial coordinates use (0, 0) at the upper-left corner with +x right and +y down.
}
\seealso{\code{\link{fia_list_tools}}, \code{\link{fia_workflow}}, \code{\link{fia_inspect}}}
