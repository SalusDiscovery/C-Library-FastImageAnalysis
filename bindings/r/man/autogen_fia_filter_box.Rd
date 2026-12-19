% Auto-generated from tools/include/fia/tools/filter.hpp by tools/autogen_rfia.py
\encoding{UTF-8}
\name{fia_filter_box}
\alias{fia_filter_box}
\title{O(1)/pixel box blur using IntegralImage}
\description{
O(1)/pixel box blur using IntegralImage.
}
\usage{
fia_filter_box(img, kernel_w, kernel_h)
}
\arguments{
  \item{img}{A 1-channel \code{fia_image} (e.g., \code{img$g}).}
  \item{kernel_w}{Box filter width in pixels (rounded up to odd) (Integer scalar.) Range: \code{>= 1; slider ..101}.}
  \item{kernel_h}{Box filter height in pixels (rounded up to odd) (Integer scalar.) Range: \code{>= 1; slider ..101}.}
}
\value{
A 1-channel \code{fia_image} (float32 stored on the C++ heap).
}
\details{
Wraps C++17 \code{fia::tools::boxFilter()} defined in \code{tools/include/fia/tools/filter.hpp}.
All spatial coordinates use (0, 0) at the upper-left corner with +x right and +y down.
}
\seealso{\code{\link{fia_list_tools}}, \code{\link{fia_workflow}}, \code{\link{fia_inspect}}}
