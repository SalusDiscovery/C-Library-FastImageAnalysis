% Auto-generated from tools/include/fia/tools/morphology.hpp by tools/autogen_rfia.py
\encoding{UTF-8}
\name{fia_watershed_seeded_labels}
\alias{fia_watershed_seeded_labels}
\title{General marker-seeded watershed within `mask` using optional `elevation` (higher = flooded e...}
\description{
General marker-seeded watershed within `mask` using optional `elevation` (higher = flooded earlier when invert_elevation=true, e.g. distance transform; lower = flooded earlier when false).
}
\usage{
fia_watershed_seeded_labels(mask, seeds, elevation = NULL, invert_elevation = TRUE, eight_connected = TRUE)
}
\arguments{
  \item{mask}{A binary \code{fia_mask} object.}
  \item{seeds}{An integer \code{fia_labels} label image.}
  \item{elevation}{A 1-channel \code{fia_image} (e.g., \code{img$g}) (optional; default NULL).}
  \item{invert_elevation}{Logical scalar. Default: TRUE.}
  \item{eight_connected}{Logical scalar. Default: TRUE.}
}
\value{
An integer \code{fia_labels} label image (0 = background, 1..N = ROI IDs, stored on the C++ heap).
}
\details{
Wraps C++17 \code{fia::tools::watershedSeededLabels()} defined in \code{tools/include/fia/tools/morphology.hpp}.
All spatial coordinates use (0, 0) at the upper-left corner with +x right and +y down.
}
\seealso{\code{\link{fia_list_tools}}, \code{\link{fia_workflow}}, \code{\link{fia_inspect}}}
