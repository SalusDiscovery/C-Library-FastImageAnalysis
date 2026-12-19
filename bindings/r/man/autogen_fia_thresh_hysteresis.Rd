% Auto-generated from tools/include/fia/tools/morphology.hpp by tools/autogen_rfia.py
\encoding{UTF-8}
\name{fia_thresh_hysteresis}
\alias{fia_thresh_hysteresis}
\title{C++ fia::tools::hysteresisThresholdMask wrapper}
\description{
Auto-wrapped C++17 primitive fia::tools::hysteresisThresholdMask() from tools/include/fia/tools/morphology.hpp.
}
\usage{
fia_thresh_hysteresis(img, low_thresh, high_thresh, eight_connected = TRUE)
}
\arguments{
  \item{img}{A 1-channel \code{fia_image} (e.g., \code{img$g}).}
  \item{low_thresh}{Weak threshold: connected pixels >= low_thresh are kept if linked to a strong pixel (Numeric scalar.)}
  \item{high_thresh}{Strong seed threshold: pixels >= high_thresh always seed foreground components (Numeric scalar.)}
  \item{eight_connected}{TRUE links weak-to-strong pixels via 8-neighbor connectivity; FALSE uses 4-neighbor (Logical scalar. Default: TRUE.)}
}
\value{
A binary \code{fia_mask} (0/1 uint8 stored on the C++ heap).
}
\details{
Wraps C++17 \code{fia::tools::hysteresisThresholdMask()} defined in \code{tools/include/fia/tools/morphology.hpp}.
All spatial coordinates use (0, 0) at the upper-left corner with +x right and +y down.
}
\seealso{\code{\link{fia_list_tools}}, \code{\link{fia_workflow}}, \code{\link{fia_inspect}}}
