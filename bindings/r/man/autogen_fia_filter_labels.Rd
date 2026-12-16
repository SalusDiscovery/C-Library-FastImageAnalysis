% Auto-generated from tools/include/fia/tools/morphology.hpp by tools/autogen_rfia.py
\encoding{UTF-8}
\name{fia_filter_labels}
\alias{fia_filter_labels}
\title{C++ fia::tools::filterLabels wrapper}
\description{
Auto-wrapped C++17 primitive fia::tools::filterLabels() from tools/include/fia/tools/morphology.hpp.
}
\usage{
fia_filter_labels(labels, keep_ids, relabel = FALSE)
}
\arguments{
  \item{labels}{An integer \code{fia_labels} label image.}
  \item{keep_ids}{Integer vector.}
  \item{relabel}{Logical scalar. Default: FALSE.}
}
\value{
An integer \code{fia_labels} label image (0 = background, 1..N = ROI IDs, stored on the C++ heap).
}
\details{
Wraps C++17 \code{fia::tools::filterLabels()} defined in \code{tools/include/fia/tools/morphology.hpp}.
All spatial coordinates use (0, 0) at the upper-left corner with +x right and +y down.
}
\seealso{\code{\link{fia_list_tools}}, \code{\link{fia_workflow}}, \code{\link{fia_inspect}}}
