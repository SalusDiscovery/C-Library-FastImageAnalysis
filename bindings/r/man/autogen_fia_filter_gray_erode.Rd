% Auto-generated from tools/include/fia/tools/morphology.hpp by tools/autogen_rfia.py
\encoding{UTF-8}
\name{fia_filter_gray_erode}
\alias{fia_filter_gray_erode}
\title{Grayscale morphological erosion (local minimum over structuring element; edge-clamped)}
\description{
Grayscale morphological erosion (local minimum over structuring element; edge-clamped).
}
\usage{
fia_filter_gray_erode(img, radius = 1, shape = "disk")
}
\arguments{
  \item{img}{A 1-channel \code{fia_image} (e.g., \code{img$g}).}
  \item{radius}{Structuring element radius in pixels for local minimum filtering (0 returns unchanged copy) (Integer scalar. Default: 1.) Range: \code{>= 0; slider ..50}.}
  \item{shape}{Structuring element geometry: disk (circular), box (square), or cross (4-connected) (Character string (StructElemShape). One of: \code{"disk", "box", "cross"}. Default: \code{"disk"}.)}
}
\value{
A 1-channel \code{fia_image} (float32 stored on the C++ heap).
}
\details{
Wraps C++17 \code{fia::tools::grayErode()} defined in \code{tools/include/fia/tools/morphology.hpp}.
All spatial coordinates use (0, 0) at the upper-left corner with +x right and +y down.
}
\seealso{\code{\link{fia_list_tools}}, \code{\link{fia_workflow}}, \code{\link{fia_inspect}}}
