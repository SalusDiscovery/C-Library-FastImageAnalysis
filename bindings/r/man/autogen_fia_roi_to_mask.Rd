% Auto-generated from tools/include/fia/tools/roi.hpp by tools/autogen_rfia.py
\encoding{UTF-8}
\name{fia_roi_to_mask}
\alias{fia_roi_to_mask}
\title{Rasterize a single vector ROI onto a binary MaskU8 of size (width x height)}
\description{
Rasterize a single vector ROI onto a binary MaskU8 of size (width x height).
}
\usage{
fia_roi_to_mask(roi, width, height)
}
\arguments{
  \item{roi}{A \code{fia_roi} vector ROI created with \code{fia_roi_*()}.}
  \item{width}{Integer scalar.}
  \item{height}{Integer scalar.}
}
\value{
A binary \code{fia_mask} (0/1 uint8 stored on the C++ heap).
}
\details{
Wraps C++17 \code{fia::tools::roiToMask()} defined in \code{tools/include/fia/tools/roi.hpp}.
All spatial coordinates use (0, 0) at the upper-left corner with +x right and +y down.
}
\seealso{\code{\link{fia_list_tools}}, \code{\link{fia_workflow}}, \code{\link{fia_inspect}}}
