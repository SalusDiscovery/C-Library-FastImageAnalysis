% Auto-generated from tools/include/fia/tools/geometry.hpp by tools/autogen_rfia.py
\encoding{UTF-8}
\name{fia_warp_image_homography}
\alias{fia_warp_image_homography}
\title{Bilinearly warp a single-channel float image using an output-to-source Homography3x3 (for ea...}
\description{
Bilinearly warp a single-channel float image using an output-to-source Homography3x3 (for each output pixel (x, y) in [0..out_w-1] x [0..out_h-1], samples src at dst_to_src.map(x, y)).
}
\usage{
fia_warp_image_homography(src, dst_to_src, out_w, out_h, fill_value = 0.0)
}
\arguments{
  \item{src}{A 1-channel \code{fia_image} (e.g., \code{img$g}).}
  \item{dst_to_src}{A \code{fia_homography} 3x3 projective transform handle.}
  \item{out_w}{Output warped image width in pixels (Integer scalar.) Range: \code{>= 1; slider ..4096}.}
  \item{out_h}{Output warped image height in pixels (Integer scalar.) Range: \code{>= 1; slider ..4096}.}
  \item{fill_value}{Constant fill intensity for warped pixels landing outside source bounds (Numeric scalar. Default: 0.0.)}
}
\value{
A 1-channel \code{fia_image} (float32 stored on the C++ heap).
}
\details{
Wraps C++17 \code{fia::tools::warpImageHomography()} defined in \code{tools/include/fia/tools/geometry.hpp}.
All spatial coordinates use (0, 0) at the upper-left corner with +x right and +y down.
}
\seealso{\code{\link{fia_list_tools}}, \code{\link{fia_workflow}}, \code{\link{fia_inspect}}}
