% Auto-generated from tools/include/fia/tools/morphology.hpp by tools/autogen_rfia.py
\encoding{UTF-8}
\name{fia_relabel_sequential}
\alias{fia_relabel_sequential}
\title{C++ fia::tools::relabelSequential wrapper}
\description{
Auto-wrapped C++17 primitive fia::tools::relabelSequential() from tools/include/fia/tools/morphology.hpp.
}
\usage{
fia_relabel_sequential(labels)
}
\arguments{
  \item{labels}{An integer \code{fia_labels} label image.}
}
\value{
An integer \code{fia_labels} label image (0 = background, 1..N = ROI IDs, stored on the C++ heap).
}
\details{
Wraps C++17 \code{fia::tools::relabelSequential()} defined in \code{tools/include/fia/tools/morphology.hpp}.
All spatial coordinates use (0, 0) at the upper-left corner with +x right and +y down.
}
\seealso{\code{\link{fia_list_tools}}, \code{\link{fia_workflow}}, \code{\link{fia_inspect}}}
