% Auto-generated from tools/include/fia/tools/background.hpp by tools/autogen_rfia.py
\encoding{UTF-8}
\name{fia_estimate_background_noise}
\alias{fia_estimate_background_noise}
\title{Estimate robust background noise from `values` inside `noise_mask`, or automatically locate ...}
\description{
Estimate robust background noise from `values` inside `noise_mask`, or automatically locate background pixels via the lowest `bg_pct`\% of a sliding-paraboloid rolling-ball subtraction on `ref_img` (defaults to `values` when NULL), then run estimateRobustSdStats().
}
\usage{
fia_estimate_background_noise(values, noise_mask = NULL, ref_img = NULL, bg_radius = 25.0, bg_pct = 5.0, noise_k = 1.5)
}
\arguments{
  \item{values}{Single-channel image or derived map (e.g., gradient magnitude, local SD) whose background noise stats are measured (A 1-channel \code{fia_image} (e.g., \code{img$g}).)}
  \item{noise_mask}{Optional binary mask marking background reference pixels (NULL = auto sliding-paraboloid lowest bg_pct\%) (A binary \code{fia_mask} object (optional; default NULL).)}
  \item{ref_img}{Optional reference image used to locate flat/dark background when noise_mask is NULL (NULL = uses `values`) (A 1-channel \code{fia_image} (e.g., \code{img$g}) (optional; default NULL).)}
  \item{bg_radius}{Sliding-paraboloid radius in pixels (larger than target features) used to identify background when noise_mask is NULL; increase for larger objects (Numeric scalar. Default: 25.0.) Range: \code{>= 3; slider ..150}.}
  \item{bg_pct}{Lowest percentage of paraboloid rolling-ball residual pixels sampled as background when noise_mask is NULL (Numeric scalar. Default: 5.0.) Range: \code{[1, 50]}.}
  \item{noise_k}{Multiplier setting floor = mode + noise_k * scale (higher raises the noise floor conservatively) (Numeric scalar. Default: 1.5.) Range: \code{>= 0; slider ..6}.}
}
\value{
Named \code{list} (class \code{fia_background_noise_result}) with fields: \code{mode, scale, floor, count, source, bg_mask}.
}
\details{
Wraps C++17 \code{fia::tools::estimateBackgroundNoise()} defined in \code{tools/include/fia/tools/background.hpp}.
All spatial coordinates use (0, 0) at the upper-left corner with +x right and +y down.
}
\seealso{\code{\link{fia_list_tools}}, \code{\link{fia_workflow}}, \code{\link{fia_inspect}}}
