% Auto-generated from tools/include/fia/tools/snap_engine.hpp by tools/autogen_rfia.py
\encoding{UTF-8}
\name{fia_estimate_ring_region_model}
\alias{fia_estimate_ring_region_model}
\title{C++ fia::tools::estimateRingRegionModel wrapper}
\description{
Auto-wrapped C++17 primitive fia::tools::estimateRingRegionModel() from tools/include/fia/tools/snap_engine.hpp.
}
\usage{
fia_estimate_ring_region_model(field, center_rect, outer_radius, ring_width, params, H = NULL)
}
\arguments{
  \item{field}{A precomputed \code{fia_grad_field} handle from \code{fia_compute_gradient_field_2d()}.}
  \item{center_rect}{Point coordinates \code{c(x, y)} or \code{list(x = ..., y = ...)} in (0, 0) upper-left pixel space.}
  \item{outer_radius}{Numeric scalar.}
  \item{ring_width}{Numeric scalar.}
  \item{params}{Named R \code{list} (or JSON string) overriding default \code{SnapEngineParams} fields; see Details.}
  \item{H}{A \code{fia_homography} 3x3 projective transform handle (optional; default NULL).}
}
\value{
Named \code{list} (class \code{fia_snap_region_model}) with fields: \code{median_val, sigma_val, grad_noise, eff_edge_thresh, eff_step_thresh, region_tol}.
}
\details{
Wraps C++17 \code{fia::tools::estimateRingRegionModel()} defined in \code{tools/include/fia/tools/snap_engine.hpp}.
All spatial coordinates use (0, 0) at the upper-left corner with +x right and +y down.
\subsection{Options for \code{SnapEngineParams}}{
Common edge, noise-floor, and robust-weighting configuration shared across snapping tools.
\itemize{
  \item \code{input_mode}: one of: "raw_intensity", "pre_filtered_edge"; default="raw_intensity"
  \item \code{polarity}: one of: "start_any", "start_light", "start_dark"; default="start_any"
  \item \code{adaptive_noise}: default=TRUE
  \item \code{noise_mult}: default=3.5
  \item \code{intensity_edge_frac}: default=0.015
  \item \code{min_edge_strength}: default=2.0
  \item \code{min_step_contrast}: default=8.0
  \item \code{intensity_step_frac}: default=0.06
  \item \code{outer_step_lo}: default=1.0
  \item \code{outer_step_hi}: default=3.5
  \item \code{edge_saturation}: default=22.0
  \item \code{min_uniformity}: default=0.45
  \item \code{region_sigma_mult}: default=4.5
  \item \code{robust_mode}: one of: "huber", "cauchy", "generalized_power", "tukey_biweight"; default="cauchy"
  \item \code{robust_delta}: default=0.45
  \item \code{robust_power_p}: default=2.0
  \item \code{consistency_weighting}: default=TRUE
}
}
}
\seealso{\code{\link{fia_list_tools}}, \code{\link{fia_workflow}}, \code{\link{fia_inspect}}}
