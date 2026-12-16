% Auto-generated from tools/include/fia/tools/morphology.hpp by tools/autogen_rfia.py
\encoding{UTF-8}
\name{fia_label_connected_components}
\alias{fia_label_connected_components}
\title{C++ fia::tools::labelConnectedComponents wrapper}
\description{
Auto-wrapped C++17 primitive fia::tools::labelConnectedComponents() from tools/include/fia/tools/morphology.hpp.
}
\usage{
fia_label_connected_components(mask, eight_connected = TRUE, min_area = 1)
}
\arguments{
  \item{mask}{A binary \code{fia_mask} object.}
  \item{eight_connected}{Logical scalar. Default: TRUE.}
  \item{min_area}{Integer scalar. Default: 1.}
}
\value{
An integer \code{fia_labels} label image (0 = background, 1..N = ROI IDs, stored on the C++ heap).
}
\details{
Wraps C++17 \code{fia::tools::labelConnectedComponents()} defined in \code{tools/include/fia/tools/morphology.hpp}.
All spatial coordinates use (0, 0) at the upper-left corner with +x right and +y down.
}
\seealso{\code{\link{fia_list_tools}}, \code{\link{fia_workflow}}, \code{\link{fia_inspect}}}
