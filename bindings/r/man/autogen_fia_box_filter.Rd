% Auto-generated from tools/include/fia/tools/filter.hpp by tools/autogen_rfia.py
\encoding{UTF-8}
\name{fia_box_filter}
\alias{fia_box_filter}
\title{O(1)/pixel box blur using IntegralImage}
\description{
O(1)/pixel box blur using IntegralImage.
}
\usage{
fia_box_filter(img, kernel_w, kernel_h)
}
\arguments{
  \item{img}{A 1-channel \code{fia_image} (e.g., \code{img$g}).}
  \item{kernel_w}{Integer scalar.}
  \item{kernel_h}{Integer scalar.}
}
\value{
A 1-channel \code{fia_image} (float32 stored on the C++ heap).
}
\details{
Wraps C++17 \code{fia::tools::boxFilter()} defined in \code{tools/include/fia/tools/filter.hpp}.
All spatial coordinates use (0, 0) at the upper-left corner with +x right and +y down.
}
\seealso{\code{\link{fia_list_tools}}, \code{\link{fia_workflow}}, \code{\link{fia_inspect}}}
