% Auto-generated from tools/include/fia/tools/roi.hpp by tools/autogen_rfia.py
\encoding{UTF-8}
\name{fia_rois_to_labels}
\alias{fia_rois_to_labels}
\title{Rasterize a list of vector ROIs onto a LabelImageI32 (later ROIs overwrite earlier on overlap)}
\description{
Rasterize a list of vector ROIs onto a LabelImageI32 (later ROIs overwrite earlier on overlap). Uses roi.id if > 0, else 1-based index in `rois`.
}
\usage{
fia_rois_to_labels(rois, width, height)
}
\arguments{
  \item{rois}{A \code{fia_roi_set} (or single \code{fia_roi}).}
  \item{width}{Integer scalar.}
  \item{height}{Integer scalar.}
}
\value{
An integer \code{fia_labels} label image (0 = background, 1..N = ROI IDs, stored on the C++ heap).
}
\details{
Wraps C++17 \code{fia::tools::roisToLabels()} defined in \code{tools/include/fia/tools/roi.hpp}.
All spatial coordinates use (0, 0) at the upper-left corner with +x right and +y down.
}
\seealso{\code{\link{fia_list_tools}}, \code{\link{fia_workflow}}, \code{\link{fia_inspect}}}
