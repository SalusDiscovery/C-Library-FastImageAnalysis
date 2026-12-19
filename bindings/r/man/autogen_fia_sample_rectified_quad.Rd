% Auto-generated from tools/include/fia/tools/geometry.hpp by tools/autogen_rfia.py
\encoding{UTF-8}
\name{fia_sample_rectified_quad}
\alias{fia_sample_rectified_quad}
\title{Bilinearly warp a 4-corner perspective quad [TL, TR, BL, BR] from `src` into an orthographic...}
\description{
Bilinearly warp a 4-corner perspective quad [TL, TR, BL, BR] from `src` into an orthographic rectified crop of dimensions (out_w x out_h).
}
\usage{
fia_sample_rectified_quad(src, quad_tl_tr_bl_br, out_w, out_h)
}
\arguments{
  \item{src}{A 1-channel \code{fia_image} (e.g., \code{img$g}).}
  \item{quad_tl_tr_bl_br}{Four corners in [TL, TR, BL, BR] order as a 4-row data.frame/matrix with columns (x, y).}
  \item{out_w}{Output rectified crop width in pixels (Integer scalar.) Range: \code{>= 1; slider ..4096}.}
  \item{out_h}{Output rectified crop height in pixels (Integer scalar.) Range: \code{>= 1; slider ..4096}.}
}
\value{
A 1-channel \code{fia_image} (float32 stored on the C++ heap).
}
\details{
Wraps C++17 \code{fia::tools::sampleRectifiedQuad()} defined in \code{tools/include/fia/tools/geometry.hpp}.
All spatial coordinates use (0, 0) at the upper-left corner with +x right and +y down.
}
\seealso{\code{\link{fia_list_tools}}, \code{\link{fia_workflow}}, \code{\link{fia_inspect}}}
