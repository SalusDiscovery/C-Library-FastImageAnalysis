% Auto-generated from tools/include/fia/tools/roi.hpp by tools/autogen_rfia.py
\encoding{UTF-8}
\name{fia_extract_mask_pixels}
\alias{fia_extract_mask_pixels}
\title{Extract raw float32 pixel values where mask == 1}
\description{
Extract raw float32 pixel values where mask == 1.
}
\usage{
fia_extract_mask_pixels(img, mask)
}
\arguments{
  \item{img}{A 1-channel \code{fia_image} (e.g., \code{img$g}).}
  \item{mask}{A binary \code{fia_mask} object.}
}
\value{
Numeric vector.
}
\details{
Wraps C++17 \code{fia::tools::extractMaskPixels()} defined in \code{tools/include/fia/tools/roi.hpp}.
All spatial coordinates use (0, 0) at the upper-left corner with +x right and +y down.
}
\seealso{\code{\link{fia_list_tools}}, \code{\link{fia_workflow}}, \code{\link{fia_inspect}}}
