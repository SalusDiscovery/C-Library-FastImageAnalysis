% Auto-generated from tools/include/fia/tools/morphology.hpp by tools/autogen_rfia.py
\encoding{UTF-8}
\name{fia_thresh_otsu}
\alias{fia_thresh_otsu}
\title{C++ fia::tools::thresholdOtsuMask wrapper}
\description{
Auto-wrapped C++17 primitive fia::tools::thresholdOtsuMask() from tools/include/fia/tools/morphology.hpp.
}
\usage{
fia_thresh_otsu(img, invert = FALSE, min_val = 0.0, max_val = 255.0, bins = 256)
}
\arguments{
  \item{img}{A 1-channel \code{fia_image} (e.g., \code{img$g}).}
  \item{invert}{TRUE selects dark pixels (<= Otsu threshold); FALSE selects bright pixels (>= Otsu threshold) (Logical scalar. Default: FALSE.)}
  \item{min_val}{Lower intensity bound of the Otsu histogram (Numeric scalar. Default: 0.0.)}
  \item{max_val}{Upper intensity bound of the Otsu histogram (Numeric scalar. Default: 255.0.)}
  \item{bins}{Number of histogram bins used for Otsu threshold estimation (Integer scalar. Default: 256.) Range: \code{>= 2; slider ..4096}.}
}
\value{
A binary \code{fia_mask} (0/1 uint8 stored on the C++ heap).
}
\details{
Wraps C++17 \code{fia::tools::thresholdOtsuMask()} defined in \code{tools/include/fia/tools/morphology.hpp}.
All spatial coordinates use (0, 0) at the upper-left corner with +x right and +y down.
}
\seealso{\code{\link{fia_list_tools}}, \code{\link{fia_workflow}}, \code{\link{fia_inspect}}}
