% Auto-generated from tools/include/fia/tools/background.hpp by tools/autogen_rfia.py
\encoding{UTF-8}
\name{fia_estimate_robust_sd_stats}
\alias{fia_estimate_robust_sd_stats}
\title{Robust Cauchy/Lorentzian-weighted center and scale on finite non-zero values (e.g}
\description{
Robust Cauchy/Lorentzian-weighted center and scale on finite non-zero values (e.g. local SD or gradient magnitude). Optionally restricts sampling to `mask > 0`. Returns count == 0 when fewer than 16 valid samples exist.
}
\usage{
fia_estimate_robust_sd_stats(local_sd, mask = NULL, k = 2.0, min_rel_scale = 0.20)
}
\arguments{
  \item{local_sd}{A 1-channel \code{fia_image} (e.g., \code{img$g}).}
  \item{mask}{A binary \code{fia_mask} object (optional; default NULL).}
  \item{k}{Cauchy weighting width multiplier around the initial median (Numeric scalar. Default: 2.0.) Range: \code{> 0; slider ..10}.}
  \item{min_rel_scale}{Minimum relative scale floor (scale >= min_rel_scale * mode) preventing quantized 8-bit collapse (Numeric scalar. Default: 0.20.) Range: \code{> 0; slider ..1}.}
}
\value{
Named \code{list} (class \code{fia_robust_sd_stats}) with fields: \code{mode, scale, count, source}.
}
\details{
Wraps C++17 \code{fia::tools::estimateRobustSdStats()} defined in \code{tools/include/fia/tools/background.hpp}.
All spatial coordinates use (0, 0) at the upper-left corner with +x right and +y down.
}
\seealso{\code{\link{fia_list_tools}}, \code{\link{fia_workflow}}, \code{\link{fia_inspect}}}
