% Auto-generated from tools/include/fia/tools/edge_snap.hpp by tools/autogen_rfia.py
\encoding{UTF-8}
\name{fia_snap_single_edge_in_patch}
\alias{fia_snap_single_edge_in_patch}
\title{Pre-sampled patch overloads: `patch` has width = longitudinal stations (spanning [-0.5*u_spa...}
\description{
Pre-sampled patch overloads: `patch` has width = longitudinal stations (spanning [-0.5*u_span, +0.5*u_span]) and height = transverse scan rows (row y corresponds to v = v_min + y * step_v).
}
\usage{
fia_snap_single_edge_in_patch(patch, u_span, v_min, step_v, seed_v, search_dir, cfg = NULL)
}
\arguments{
  \item{patch}{A 1-channel \code{fia_image} (e.g., \code{img$g}).}
  \item{u_span}{Numeric scalar.}
  \item{v_min}{Numeric scalar.}
  \item{step_v}{Numeric scalar.}
  \item{seed_v}{Numeric scalar.}
  \item{search_dir}{Integer scalar.}
  \item{cfg}{Named R \code{list} (or JSON string) overriding default \code{EdgeSnapConfig} fields; see Details.}
}
\value{
Named \code{list} (class \code{fia_single_edge_result}) with fields: \code{valid, offset, slope, angle_deg, edge_strength, step_contrast, uniformity, estimated_noise, inliers, residual_mad, is_dark_out, p0_rect, p1_rect, p0_img, p1_img}.
}
\details{
Wraps C++17 \code{fia::tools::snapSingleEdgeInPatch()} defined in \code{tools/include/fia/tools/edge_snap.hpp}.
All spatial coordinates use (0, 0) at the upper-left corner with +x right and +y down.
\subsection{Options for \code{EdgeSnapConfig}}{
\itemize{
  \item \code{method}: one of: "outward_points", "continuous_radon_newton", "balloon_snake"; default="continuous_radon_newton"; Edge solver: outward_points, continuous_radon_newton, or balloon_snake
  \item \code{input_mode}: one of: "raw_intensity", "pre_filtered_edge"; default="raw_intensity"; Input representation: raw_intensity or pre_filtered_edge
  \item \code{polarity}: one of: "start_any", "start_light", "start_dark"; default="start_any"; Edge transition polarity: start_any, start_light (light->dark), or start_dark (dark->light)
  \item \code{nearest_edge}: default=TRUE; true = stop at FIRST outward consensus edge; false = global strongest
  \item \code{parallel}: default=FALSE; For snapCorridorEdges(): true = co-optimize shared slope m with free offsets (aL, aR)
  \item \code{max_angle_deg}: default=10.0; +/- slope search fan relative to guess segment; range: [0, 90]
  \item \code{angle_steps}: default=9; Coarse Radon slope grid samples (odd, >= 3); range: >= 3; slider ..99
  \item \code{longitudinal_samples}: default=13; Number of longitudinal stations u_k along guess segment; range: >= 3; slider ..101
  \item \code{longitudinal_avg_taps}: default=3; 1 or 3 sub-taps averaged along u at each station; range: >= 1; slider ..9
  \item \code{min_offset}: default=0.7; Inner deadzone outward from guess line; range: >= 0; slider ..50
  \item \code{max_offset}: default=4.5; Maximum outward search distance in search_dir; range: > 0; slider ..200
  \item \code{step_v}: default=0.12; Transverse sampling resolution; range: > 0; slider ..5
  \item \code{smooth_sigma_steps}: default=1.4; Transverse Gaussian smoothing sigma (0 disables); range: >= 0; slider ..10
  \item \code{adaptive_noise}: default=TRUE; Estimate interior noise (median across u of local |grad|) to floor thresholds
  \item \code{noise_mult}: default=3.5; Adaptive threshold multiplier on interior noise; range: >= 0; slider ..20
  \item \code{intensity_edge_frac}: default=0.014; RawIntensity floor: fraction of interior intensity; range: [0, 1]
  \item \code{min_edge_strength}: default=1.8; Absolute minimum gradient / edge peak strength; range: >= 0; slider ..100
  \item \code{min_step_contrast}: default=8.5; Minimum sustained intensity step across edge; range: >= 0; slider ..255
  \item \code{intensity_step_frac}: default=0.060; RawIntensity floor: fraction for step contrast; range: [0, 1]
  \item \code{outer_step_lo}: default=0.15; Sustained outer-region check start past edge; range: >= 0; slider ..20
  \item \code{outer_step_hi}: default=0.55; Sustained outer-region check end past edge; range: > 0; slider ..30
  \item \code{edge_saturation}: default=22.0; Soft M-estimator saturation E_sat; range: > 0; slider ..100
  \item \code{min_uniformity}: default=0.40; Minimum fraction [0..1] of stations supporting edge; range: [0, 1]
  \item \code{migration_slope_stiffness}: default=0.25; Slope stiffness k during migration; range: >= 0; slider ..5
  \item \code{balloon_force_mult}: default=0.24; BalloonSnake uniform outward pressure; range: > 0; slider ..2
  \item \code{bounded_pivot_torque}: default=TRUE; Bound lever arm during BalloonSnake migration
  \item \code{max_migration_steps}: default=90; Max overdamped migration steps; range: >= 1; slider ..500
  \item \code{spatial_window}: one of: "uniform", "tukey_taper", "gaussian", "custom"; default="tukey_taper"; Flexible two-layer weighting (spatial prior + residual M-estimator + self-consistency)
  \item \code{tukey_taper_frac}: default=0.25; Outer taper fraction for TukeyTaper (0..1); range: [0, 1]
  \item \code{endpoint_floor}: default=0.20; Minimum spatial weight at segment endpoints [0..1]; range: [0, 1]
  \item \code{custom_u_weights}: Optional custom weights (when spatial_window == Custom)
  \item \code{robust_mode}: one of: "huber", "cauchy", "generalized_power", "tukey_biweight"; default="cauchy"
  \item \code{robust_delta}: default=0.25; Scale parameter delta for residual M-estimator; range: > 0; slider ..10
  \item \code{robust_power_p}: default=2.0; Exponent p for GeneralizedPower; range: > 0; slider ..10
  \item \code{consistency_weighting}: default=TRUE; De-weight stations whose edge strength deviates from line median
  \item \code{msac_inlier_tol}: default=0.35; Physical inlier tolerance for OutwardPoints MSAC; range: > 0; slider ..20
  \item \code{min_corridor_width}: default=0.0; Minimum corridor width (0 disables); range: >= 0; slider ..500
  \item \code{max_corridor_width}: default=0.0; Maximum corridor width (0 disables); range: >= 0; slider ..1000
  \item \code{max_non_parallel_slope}: default=0.10; Max |mR - mL| when parallel == false; range: >= 0; slider ..2
}
}
}
\seealso{\code{\link{fia_list_tools}}, \code{\link{fia_workflow}}, \code{\link{fia_inspect}}}
