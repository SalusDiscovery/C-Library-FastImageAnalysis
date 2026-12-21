% Auto-generated from tools/include/fia/tools/morphology.hpp by tools/autogen_rfia.py
\encoding{UTF-8}
\name{fia_filter_gray_tophat}
\alias{fia_filter_gray_tophat}
\title{Grayscale white top-hat (img - grayOpen(img); isolates bright thin lines, fibers, and specks...}
\description{
Grayscale white top-hat (img - grayOpen(img); isolates bright thin lines, fibers, and specks smaller than 2*radius).
}
\usage{
fia_filter_gray_tophat(img, radius = 3, shape = "disk")
}
\arguments{
  \item{img}{A 1-channel \code{fia_image} (e.g., \code{img$g}).}
  \item{radius}{Opening radius in pixels defining the maximum feature half-width isolated in the white top-hat residual (Integer scalar. Default: 3.) Range: \code{>= 0; slider ..50}.}
  \item{shape}{Structuring element geometry: disk (circular), box (square), or cross (4-connected) (Character string (StructElemShape). One of: \code{"disk", "box", "cross"}. Default: \code{"disk"}.)}
}
\value{
A 1-channel \code{fia_image} (float32 stored on the C++ heap).
}
\details{
Wraps C++17 \code{fia::tools::grayTopHat()} defined in \code{tools/include/fia/tools/morphology.hpp}.
All spatial coordinates use (0, 0) at the upper-left corner with +x right and +y down.
}
\seealso{\code{\link{fia_list_tools}}, \code{\link{fia_workflow}}, \code{\link{fia_inspect}}}
