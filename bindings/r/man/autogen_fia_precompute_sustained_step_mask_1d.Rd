% Auto-generated from tools/include/fia/tools/snap_engine.hpp by tools/autogen_rfia.py
\encoding{UTF-8}
\name{fia_precompute_sustained_step_mask_1d}
\alias{fia_precompute_sustained_step_mask_1d}
\title{Precompute O(n) sustained contrast step mask along a smoothed 1D profile whose index increas...}
\description{
Precompute O(n) sustained contrast step mask along a smoothed 1D profile whose index increases in the OUTWARD direction (inner = smaller index, outer = larger index). `outward == true`: checks start=inner -> target=outer; `outward == false`: checks start=outer -> target=inner.
}
\usage{
fia_precompute_sustained_step_mask_1d(smooth_prof, step_v, params, model, outward = TRUE)
}
\arguments{
  \item{smooth_prof}{Numeric 1D vector.}
  \item{step_v}{Numeric scalar.}
  \item{params}{Named R \code{list} (or JSON string) overriding default \code{SnapEngineParams} fields; see Details.}
  \item{model}{Named R \code{list} (or JSON string) overriding default \code{SnapRegionModel} fields; see Details.}
  \item{outward}{Logical scalar. Default: TRUE.}
}
\value{
Converted R representation of C++ \code{std::vector<uint8_t>}.
}
\details{
Wraps C++17 \code{fia::tools::precomputeSustainedStepMask1D()} defined in \code{tools/include/fia/tools/snap_engine.hpp}.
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
\subsection{Options for \code{SnapRegionModel}}{
Adaptive interior (outward) or exterior (inward) baseline intensity & gradient noise model.
\itemize{
  \item \code{median_val}: default=0.0
  \item \code{sigma_val}: default=1.0
  \item \code{grad_noise}: default=0.0
  \item \code{eff_edge_thresh}: default=2.0
  \item \code{eff_step_thresh}: default=8.0
  \item \code{region_tol}: default=20.0
}
}
}
\seealso{\code{\link{fia_list_tools}}, \code{\link{fia_workflow}}, \code{\link{fia_inspect}}}
