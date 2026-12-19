% Auto-generated from tools/include/fia/tools/background.hpp by tools/autogen_rfia.py
\encoding{UTF-8}
\name{fia_filter_variance_weights}
\alias{fia_filter_variance_weights}
\title{Compute inverse-variance background weights from circular local SD via lower-half histogram ...}
\description{
Compute inverse-variance background weights from circular local SD via lower-half histogram first-mode quadratic regression (exact port of JEX ImageUtility.getImageVarianceWeights).
}
\usage{
fia_filter_variance_weights(img, var_radius = 2.0, scale = 2.0, filter_sd_zeros = TRUE)
}
\arguments{
  \item{img}{A 1-channel \code{fia_image} (e.g., \code{img$g}).}
  \item{var_radius}{Circular local standard-deviation disk radius in pixels (Numeric scalar. Default: 2.0.) Range: \code{>= 1; slider ..25}.}
  \item{scale}{Inverse-variance sharpness exponent p in 1 / (1 + z^p) (Numeric scalar. Default: 2.0.) Range: \code{> 0; slider ..10}.}
  \item{filter_sd_zeros}{Exclude local_sd <= 0 pixels (e.g., dead/masked borders) when estimating SD mode & MAD (Logical scalar. Default: TRUE.)}
}
\value{
Named \code{list} (class \code{fia_variance_weights_result}) with fields: \code{weights, local_sd, mode, mad}.
}
\details{
Wraps C++17 \code{fia::tools::computeVarianceWeights()} defined in \code{tools/include/fia/tools/background.hpp}.
All spatial coordinates use (0, 0) at the upper-left corner with +x right and +y down.
}
\seealso{\code{\link{fia_list_tools}}, \code{\link{fia_workflow}}, \code{\link{fia_inspect}}}
