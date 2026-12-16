% Auto-generated from tools/include/fia/tools/morphology.hpp by tools/autogen_rfia.py
\encoding{UTF-8}
\name{fia_remove_small_objects_mask}
\alias{fia_remove_small_objects_mask}
\title{C++ fia::tools::removeSmallObjectsMask wrapper}
\description{
Auto-wrapped C++17 primitive fia::tools::removeSmallObjectsMask() from tools/include/fia/tools/morphology.hpp.
}
\usage{
fia_remove_small_objects_mask(mask, min_area = 20, eight_connected = TRUE)
}
\arguments{
  \item{mask}{A binary \code{fia_mask} object.}
  \item{min_area}{Integer scalar. Default: 20.}
  \item{eight_connected}{Logical scalar. Default: TRUE.}
}
\value{
A binary \code{fia_mask} (0/1 uint8 stored on the C++ heap).
}
\details{
Wraps C++17 \code{fia::tools::removeSmallObjectsMask()} defined in \code{tools/include/fia/tools/morphology.hpp}.
All spatial coordinates use (0, 0) at the upper-left corner with +x right and +y down.
}
\seealso{\code{\link{fia_list_tools}}, \code{\link{fia_workflow}}, \code{\link{fia_inspect}}}
