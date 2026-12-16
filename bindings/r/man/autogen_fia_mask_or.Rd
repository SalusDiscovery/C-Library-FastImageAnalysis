% Auto-generated from tools/include/fia/tools/morphology.hpp by tools/autogen_rfia.py
\encoding{UTF-8}
\name{fia_mask_or}
\alias{fia_mask_or}
\title{C++ fia::tools::maskOr wrapper}
\description{
Auto-wrapped C++17 primitive fia::tools::maskOr() from tools/include/fia/tools/morphology.hpp.
}
\usage{
fia_mask_or(a, b)
}
\arguments{
  \item{a}{A binary \code{fia_mask} object.}
  \item{b}{A binary \code{fia_mask} object.}
}
\value{
A binary \code{fia_mask} (0/1 uint8 stored on the C++ heap).
}
\details{
Wraps C++17 \code{fia::tools::maskOr()} defined in \code{tools/include/fia/tools/morphology.hpp}.
All spatial coordinates use (0, 0) at the upper-left corner with +x right and +y down.
}
\seealso{\code{\link{fia_list_tools}}, \code{\link{fia_workflow}}, \code{\link{fia_inspect}}}
