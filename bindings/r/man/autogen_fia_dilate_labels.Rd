% Auto-generated from tools/include/fia/tools/morphology.hpp by tools/autogen_rfia.py
\encoding{UTF-8}
\name{fia_dilate_labels}
\alias{fia_dilate_labels}
\title{Voronoi-style non-overlapping dilation of label IDs up to Euclidean `radius` pixels}
\description{
Voronoi-style non-overlapping dilation of label IDs up to Euclidean `radius` pixels.
}
\usage{
fia_dilate_labels(labels, radius = 1, restrict_mask = NULL)
}
\arguments{
  \item{labels}{An integer \code{fia_labels} label image.}
  \item{radius}{Integer scalar. Default: 1.}
  \item{restrict_mask}{A binary \code{fia_mask} object (optional; default NULL).}
}
\value{
An integer \code{fia_labels} label image (0 = background, 1..N = ROI IDs, stored on the C++ heap).
}
\details{
Wraps C++17 \code{fia::tools::dilateLabels()} defined in \code{tools/include/fia/tools/morphology.hpp}.
All spatial coordinates use (0, 0) at the upper-left corner with +x right and +y down.
}
\seealso{\code{\link{fia_list_tools}}, \code{\link{fia_workflow}}, \code{\link{fia_inspect}}}
