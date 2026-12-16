% Auto-generated from tools/include/fia/tools/roi.hpp by tools/autogen_rfia.py
\encoding{UTF-8}
\name{fia_extract_masked_pixels}
\alias{fia_extract_masked_pixels}
\title{Extract raw float32 pixel values inside `label_id` (or all foreground labels > 0 when label_...}
\description{
Extract raw float32 pixel values inside `label_id` (or all foreground labels > 0 when label_id <= 0).
}
\usage{
fia_extract_masked_pixels(img, labels, label_id = 0)
}
\arguments{
  \item{img}{A 1-channel \code{fia_image} (e.g., \code{img$g}).}
  \item{labels}{An integer \code{fia_labels} label image.}
  \item{label_id}{Integer scalar. Default: 0.}
}
\value{
Numeric vector.
}
\details{
Wraps C++17 \code{fia::tools::extractMaskedPixels()} defined in \code{tools/include/fia/tools/roi.hpp}.
All spatial coordinates use (0, 0) at the upper-left corner with +x right and +y down.
}
\seealso{\code{\link{fia_list_tools}}, \code{\link{fia_workflow}}, \code{\link{fia_inspect}}}
