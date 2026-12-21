% Auto-generated from tools/include/fia/tools/morphology.hpp by tools/autogen_rfia.py
\encoding{UTF-8}
\name{fia_filter_gray_open}
\alias{fia_filter_gray_open}
\title{Grayscale morphological opening (erode then dilate; removes bright thin lines/specks up to ~...}
\description{
Grayscale morphological opening (erode then dilate; removes bright thin lines/specks up to ~2*radius wide while preserving dark-to-bright edges and convex dark corners).
}
\usage{
fia_filter_gray_open(img, radius = 1, shape = "disk")
}
\arguments{
  \item{img}{A 1-channel \code{fia_image} (e.g., \code{img$g}).}
  \item{radius}{Opening radius in pixels (removes bright thin dust/fiber lines up to 2*radius wide while keeping dark bead boundaries sharp; 0 = disabled) (Integer scalar. Default: 1.) Range: \code{>= 0; slider ..50}.}
  \item{shape}{Structuring element geometry: disk (circular), box (square), or cross (4-connected) (Character string (StructElemShape). One of: \code{"disk", "box", "cross"}. Default: \code{"disk"}.)}
}
\value{
A 1-channel \code{fia_image} (float32 stored on the C++ heap).
}
\details{
Wraps C++17 \code{fia::tools::grayOpen()} defined in \code{tools/include/fia/tools/morphology.hpp}.
All spatial coordinates use (0, 0) at the upper-left corner with +x right and +y down.
}
\seealso{\code{\link{fia_list_tools}}, \code{\link{fia_workflow}}, \code{\link{fia_inspect}}}
