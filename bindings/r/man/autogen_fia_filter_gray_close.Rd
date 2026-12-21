% Auto-generated from tools/include/fia/tools/morphology.hpp by tools/autogen_rfia.py
\encoding{UTF-8}
\name{fia_filter_gray_close}
\alias{fia_filter_gray_close}
\title{Grayscale morphological closing (dilate then erode; fills dark thin cracks/pits up to ~2*rad...}
\description{
Grayscale morphological closing (dilate then erode; fills dark thin cracks/pits up to ~2*radius wide while preserving bright-to-dark edges).
}
\usage{
fia_filter_gray_close(img, radius = 1, shape = "disk")
}
\arguments{
  \item{img}{A 1-channel \code{fia_image} (e.g., \code{img$g}).}
  \item{radius}{Closing radius in pixels (fills thin dark cracks/pits up to 2*radius wide without expanding dark borders; 0 = disabled) (Integer scalar. Default: 1.) Range: \code{>= 0; slider ..50}.}
  \item{shape}{Structuring element geometry: disk (circular), box (square), or cross (4-connected) (Character string (StructElemShape). One of: \code{"disk", "box", "cross"}. Default: \code{"disk"}.)}
}
\value{
A 1-channel \code{fia_image} (float32 stored on the C++ heap).
}
\details{
Wraps C++17 \code{fia::tools::grayClose()} defined in \code{tools/include/fia/tools/morphology.hpp}.
All spatial coordinates use (0, 0) at the upper-left corner with +x right and +y down.
}
\seealso{\code{\link{fia_list_tools}}, \code{\link{fia_workflow}}, \code{\link{fia_inspect}}}
