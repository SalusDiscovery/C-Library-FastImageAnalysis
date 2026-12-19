% Auto-generated from tools/include/fia/tools/geometry.hpp by tools/autogen_rfia.py
\encoding{UTF-8}
\name{fia_warp_labels_homography}
\alias{fia_warp_labels_homography}
\title{Nearest-neighbor warp of an integer LabelImageI32 using an output-to-source Homography3x3}
\description{
Nearest-neighbor warp of an integer LabelImageI32 using an output-to-source Homography3x3.
}
\usage{
fia_warp_labels_homography(src, dst_to_src, out_w, out_h)
}
\arguments{
  \item{src}{An integer \code{fia_labels} label image.}
  \item{dst_to_src}{A \code{fia_homography} 3x3 projective transform handle.}
  \item{out_w}{Output warped label-image width in pixels (Integer scalar.) Range: \code{>= 1; slider ..4096}.}
  \item{out_h}{Output warped label-image height in pixels (Integer scalar.) Range: \code{>= 1; slider ..4096}.}
}
\value{
An integer \code{fia_labels} label image (0 = background, 1..N = ROI IDs, stored on the C++ heap).
}
\details{
Wraps C++17 \code{fia::tools::warpLabelsHomography()} defined in \code{tools/include/fia/tools/geometry.hpp}.
All spatial coordinates use (0, 0) at the upper-left corner with +x right and +y down.
}
\seealso{\code{\link{fia_list_tools}}, \code{\link{fia_workflow}}, \code{\link{fia_inspect}}}
