% Auto-generated from tools/include/fia/tools/color.hpp by tools/autogen_rfia.py
\encoding{UTF-8}
\name{fia_sample_bilinear}
\alias{fia_sample_bilinear}
\title{Bilinear sample at floating-point (x, y) in image coordinates}
\description{
Bilinear sample at floating-point (x, y) in image coordinates. Clamps coordinates to image edges when clamp_border is true; otherwise returns border_val outside bounds.
}
\usage{
fia_sample_bilinear(img, x, y, clamp_border = TRUE, border_val = 0.0)
}
\arguments{
  \item{img}{A 1-channel \code{fia_image} (e.g., \code{img$g}).}
  \item{x}{Subpixel x-coordinate (0 = left edge, +x right) (Numeric scalar.)}
  \item{y}{Subpixel y-coordinate (0 = top edge, +y down) (Numeric scalar.)}
  \item{clamp_border}{TRUE clamps out-of-bounds coordinates to border pixels; FALSE returns border_val (Logical scalar. Default: TRUE.)}
  \item{border_val}{Constant value returned outside image bounds when clamp_border is FALSE (Numeric scalar. Default: 0.0.)}
}
\value{
Numeric scalar.
}
\details{
Wraps C++17 \code{fia::tools::sampleBilinear()} defined in \code{tools/include/fia/tools/color.hpp}.
All spatial coordinates use (0, 0) at the upper-left corner with +x right and +y down.
}
\seealso{\code{\link{fia_list_tools}}, \code{\link{fia_workflow}}, \code{\link{fia_inspect}}}
