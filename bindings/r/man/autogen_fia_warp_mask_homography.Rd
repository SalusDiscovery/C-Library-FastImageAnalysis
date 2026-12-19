% Auto-generated from tools/include/fia/tools/geometry.hpp by tools/autogen_rfia.py
\encoding{UTF-8}
\name{fia_warp_mask_homography}
\alias{fia_warp_mask_homography}
\title{Nearest-neighbor warp of a binary MaskU8 using an output-to-source Homography3x3}
\description{
Nearest-neighbor warp of a binary MaskU8 using an output-to-source Homography3x3.
}
\usage{
fia_warp_mask_homography(src, dst_to_src, out_w, out_h)
}
\arguments{
  \item{src}{A binary \code{fia_mask} object.}
  \item{dst_to_src}{A \code{fia_homography} 3x3 projective transform handle.}
  \item{out_w}{Output warped mask width in pixels (Integer scalar.) Range: \code{>= 1; slider ..4096}.}
  \item{out_h}{Output warped mask height in pixels (Integer scalar.) Range: \code{>= 1; slider ..4096}.}
}
\value{
A binary \code{fia_mask} (0/1 uint8 stored on the C++ heap).
}
\details{
Wraps C++17 \code{fia::tools::warpMaskHomography()} defined in \code{tools/include/fia/tools/geometry.hpp}.
All spatial coordinates use (0, 0) at the upper-left corner with +x right and +y down.
}
\seealso{\code{\link{fia_list_tools}}, \code{\link{fia_workflow}}, \code{\link{fia_inspect}}}
