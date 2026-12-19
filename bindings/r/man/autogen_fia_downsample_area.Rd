% Auto-generated from tools/include/fia/tools/color.hpp by tools/autogen_rfia.py
\encoding{UTF-8}
\name{fia_downsample_area}
\alias{fia_downsample_area}
\title{Anti-aliased area/box-averaged downsampling by an integer factor (>= 1)}
\description{
Anti-aliased area/box-averaged downsampling by an integer factor (>= 1). Never skips pixels, preventing high-frequency aliasing and boosting coarse SNR.
}
\usage{
fia_downsample_area(src, factor)
}
\arguments{
  \item{src}{A 1-channel \code{fia_image} (e.g., \code{img$g}).}
  \item{factor}{Integer downsampling factor (averages factor x factor blocks) (Integer scalar.) Range: \code{>= 1; slider ..16}.}
}
\value{
A 1-channel \code{fia_image} (float32 stored on the C++ heap).
}
\details{
Wraps C++17 \code{fia::tools::downsampleArea()} defined in \code{tools/include/fia/tools/color.hpp}.
All spatial coordinates use (0, 0) at the upper-left corner with +x right and +y down.
}
\seealso{\code{\link{fia_list_tools}}, \code{\link{fia_workflow}}, \code{\link{fia_inspect}}}
