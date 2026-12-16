% Auto-generated from tools/include/fia/tools/roi.hpp by tools/autogen_rfia.py
\encoding{UTF-8}
\name{fia_labels_to_rois}
\alias{fia_labels_to_rois}
\title{Trace outer boundary contours of each label ID in `labels` as Polygon ROIs}
\description{
Trace outer boundary contours of each label ID in `labels` as Polygon ROIs.
}
\usage{
fia_labels_to_rois(labels, simplify = TRUE)
}
\arguments{
  \item{labels}{An integer \code{fia_labels} label image.}
  \item{simplify}{Logical scalar. Default: TRUE.}
}
\value{
A \code{fia_roi_set} of vector ROIs.
}
\details{
Wraps C++17 \code{fia::tools::labelsToRois()} defined in \code{tools/include/fia/tools/roi.hpp}.
All spatial coordinates use (0, 0) at the upper-left corner with +x right and +y down.
}
\seealso{\code{\link{fia_list_tools}}, \code{\link{fia_workflow}}, \code{\link{fia_inspect}}}
