% Auto-generated from tools/include/fia/tools/color.hpp by tools/autogen_rfia.py
\encoding{UTF-8}
\name{fia_sample_oriented_patch}
\alias{fia_sample_oriented_patch}
\title{Sample an oriented rectangular patch centered at `center` with primary axis along `angle_deg...}
\description{
Sample an oriented rectangular patch centered at `center` with primary axis along `angle_deg` (0 deg = +x horizontal right; positive = clockwise in standard image coordinates with +y down). Each patch pixel advances by `src_step_x` / `src_step_y` source pixels (1.0 = native 1:1 resolution).
}
\usage{
fia_sample_oriented_patch(src, center, angle_deg, out_w, out_h, src_step_x = 1.0, src_step_y = 1.0, clamp_border = TRUE, border_val = 0.0)
}
\arguments{
  \item{src}{A 1-channel \code{fia_image} (e.g., \code{img$g}).}
  \item{center}{Point coordinates \code{c(x, y)} or \code{list(x = ..., y = ...)} in (0, 0) upper-left pixel space.}
  \item{angle_deg}{Patch orientation in degrees (0 = +x right, positive clockwise) (Numeric scalar.) Range: \code{slider -180..180}.}
  \item{out_w}{Output patch width in pixels (Integer scalar.) Range: \code{>= 1; slider ..4096}.}
  \item{out_h}{Output patch height in pixels (Integer scalar.) Range: \code{>= 1; slider ..4096}.}
  \item{src_step_x}{Source pixels advanced per output column (1.0 = native 1:1) (Numeric scalar. Default: 1.0.) Range: \code{> 0; slider ..10}.}
  \item{src_step_y}{Source pixels advanced per output row (1.0 = native 1:1) (Numeric scalar. Default: 1.0.) Range: \code{> 0; slider ..10}.}
  \item{clamp_border}{TRUE clamps out-of-bounds samples to image edge; FALSE fills with border_val (Logical scalar. Default: TRUE.)}
  \item{border_val}{Fill value outside source image bounds when clamp_border is FALSE (Numeric scalar. Default: 0.0.)}
}
\value{
A 1-channel \code{fia_image} (float32 stored on the C++ heap).
}
\details{
Wraps C++17 \code{fia::tools::sampleOrientedPatch()} defined in \code{tools/include/fia/tools/color.hpp}.
All spatial coordinates use (0, 0) at the upper-left corner with +x right and +y down.
}
\seealso{\code{\link{fia_list_tools}}, \code{\link{fia_workflow}}, \code{\link{fia_inspect}}}
