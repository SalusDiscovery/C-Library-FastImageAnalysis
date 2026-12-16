% Auto-generated from tools/include/fia/tools/morphology.hpp by tools/autogen_rfia.py
\encoding{UTF-8}
\name{fia_remove_small_holes_mask}
\alias{fia_remove_small_holes_mask}
\title{C++ fia::tools::removeSmallHolesMask wrapper}
\description{
Auto-wrapped C++17 primitive fia::tools::removeSmallHolesMask() from tools/include/fia/tools/morphology.hpp.
}
\usage{
fia_remove_small_holes_mask(mask, max_hole_area = 20)
}
\arguments{
  \item{mask}{A binary \code{fia_mask} object.}
  \item{max_hole_area}{Integer scalar. Default: 20.}
}
\value{
A binary \code{fia_mask} (0/1 uint8 stored on the C++ heap).
}
\details{
Wraps C++17 \code{fia::tools::removeSmallHolesMask()} defined in \code{tools/include/fia/tools/morphology.hpp}.
All spatial coordinates use (0, 0) at the upper-left corner with +x right and +y down.
}
\seealso{\code{\link{fia_list_tools}}, \code{\link{fia_workflow}}, \code{\link{fia_inspect}}}
