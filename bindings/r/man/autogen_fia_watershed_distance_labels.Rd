% Auto-generated from tools/include/fia/tools/morphology.hpp by tools/autogen_rfia.py
\encoding{UTF-8}
\name{fia_watershed_distance_labels}
\alias{fia_watershed_distance_labels}
\title{Distance-transform seeded Meyer watershed to split touching foreground objects}
\description{
Distance-transform seeded Meyer watershed to split touching foreground objects.
}
\usage{
fia_watershed_distance_labels(mask, min_peak_distance = 5, min_peak_height = 2.0, eight_connected = TRUE)
}
\arguments{
  \item{mask}{A binary \code{fia_mask} object.}
  \item{min_peak_distance}{Integer scalar. Default: 5.}
  \item{min_peak_height}{Numeric scalar. Default: 2.0.}
  \item{eight_connected}{Logical scalar. Default: TRUE.}
}
\value{
An integer \code{fia_labels} label image (0 = background, 1..N = ROI IDs, stored on the C++ heap).
}
\details{
Wraps C++17 \code{fia::tools::watershedDistanceLabels()} defined in \code{tools/include/fia/tools/morphology.hpp}.
All spatial coordinates use (0, 0) at the upper-left corner with +x right and +y down.
}
\seealso{\code{\link{fia_list_tools}}, \code{\link{fia_workflow}}, \code{\link{fia_inspect}}}
