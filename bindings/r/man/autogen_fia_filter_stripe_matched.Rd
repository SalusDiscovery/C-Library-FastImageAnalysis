% Auto-generated from tools/include/fia/tools/filter.hpp by tools/autogen_rfia.py
\encoding{UTF-8}
\name{fia_filter_stripe_matched}
\alias{fia_filter_stripe_matched}
\title{Exact O(1)/pixel 3-band vertical stripe matched filter (matches FlowAnalysisScripts::getStri...}
\description{
Exact O(1)/pixel 3-band vertical stripe matched filter (matches FlowAnalysisScripts::getStripeKernel). When dark_stripe=true, dark vertical stripes on a bright background yield positive peaks: response(x, y) = 0.5 * (mean_left_wing + mean_right_wing) - mean_center Both stripe_width and stripe_height are rounded up to odd integers if even.
}
\usage{
fia_filter_stripe_matched(img, stripe_width, stripe_height, dark_stripe = TRUE)
}
\arguments{
  \item{img}{A 1-channel \code{fia_image} (e.g., \code{img$g}).}
  \item{stripe_width}{Expected center stripe width in pixels (and each flanking wing width) (Integer scalar.) Range: \code{>= 1; slider ..201}.}
  \item{stripe_height}{Vertical averaging height in pixels along the stripe (Integer scalar.) Range: \code{>= 1; slider ..201}.}
  \item{dark_stripe}{TRUE detects dark stripes on bright background (positive peaks); FALSE detects bright stripes on dark background (Logical scalar. Default: TRUE.)}
}
\value{
A 1-channel \code{fia_image} (float32 stored on the C++ heap).
}
\details{
Wraps C++17 \code{fia::tools::stripeMatchedFilter()} defined in \code{tools/include/fia/tools/filter.hpp}.
All spatial coordinates use (0, 0) at the upper-left corner with +x right and +y down.
}
\seealso{\code{\link{fia_list_tools}}, \code{\link{fia_workflow}}, \code{\link{fia_inspect}}}
