% Auto-generated from tools/include/fia/tools/edge_snap.hpp by tools/autogen_rfia.py
\encoding{UTF-8}
\name{fia_snap_four_side_edges_in_quad}
\alias{fia_snap_four_side_edges_in_quad}
\title{Convenience 4-corner polygon-rectified wrapper (e.g., pass 4 fiducial centers [TL, TR, BL, BR])}
\description{
Convenience 4-corner polygon-rectified wrapper (e.g., pass 4 fiducial centers [TL, TR, BL, BR]).
}
\usage{
fia_snap_four_side_edges_in_quad(img, quad_tl_tr_bl_br, guess_rect, constraint, cfg_axis1 = NULL, cfg_axis2 = NULL, rect_w = 0.0, rect_h = 0.0)
}
\arguments{
  \item{img}{A 1-channel \code{fia_image} (e.g., \code{img$g}).}
  \item{quad_tl_tr_bl_br}{Four corners in [TL, TR, BL, BR] order as a 4-row data.frame/matrix with columns (x, y).}
  \item{guess_rect}{Named R \code{list} (or JSON string) overriding default \code{BoxGuess} fields; see Details.}
  \item{constraint}{Character string (FourSideConstraint). One of: \code{"free_quad", "parallelogram", "rectangle"}.}
  \item{cfg_axis1}{Named R \code{list} (or JSON string) overriding default \code{EdgeSnapConfig} fields; see Details.}
  \item{cfg_axis2}{Named R \code{list} (or JSON string) overriding default \code{EdgeSnapConfig} fields; see Details.}
  \item{rect_w}{Numeric scalar. Default: 0.0.}
  \item{rect_h}{Numeric scalar. Default: 0.0.}
}
\value{
Named \code{list} (class \code{fia_four_side_edge_result}) with fields: \code{valid, constraint, top, bottom, left, right, corners_rect, corners_img, center_rect, center_img, length_axis1, width_axis2, angle_axis1_deg, angle_axis2_deg}.
}
\details{
Wraps C++17 \code{fia::tools::snapFourSideEdgesInQuad()} defined in \code{tools/include/fia/tools/edge_snap.hpp}.
All spatial coordinates use (0, 0) at the upper-left corner with +x right and +y down.
\subsection{Options for \code{BoxGuess}}{
Interior seed point + two crossing guessed centerlines defining a 4-sided search region. - `center`    : seed & pivot point inside the interior of the 4-sided shape (need not be exact center!) - `angle_deg` : initial orientation of Axis 1 (length axis, Left -> Right) in search space - `span_1`    : longitudinal sampling extent along Axis 1 (searches perpendicular +/- for Top & Bottom walls) - `span_2`    : longitudinal sampling extent along Axis 2 (searches perpendicular +/- for Left & Right walls) - `skew_deg`  : optional non-90 deg shear of Axis 2 relative to Axis 1 + 90 deg (for parallelogram guesses)
\itemize{
  \item \code{center}: Point2f
  \item \code{angle_deg}: default=0.0
  \item \code{span_1}: default=0.0
  \item \code{span_2}: default=0.0
  \item \code{skew_deg}: default=0.0
}
}
\subsection{Options for \code{EdgeSnapConfig}}{
\itemize{
  \item \code{method}: one of: "outward_points", "continuous_radon_newton", "balloon_snake"; default="continuous_radon_newton"; Core algorithm & search behavior
  \item \code{input_mode}: one of: "raw_intensity", "pre_filtered_edge"; default="raw_intensity"
  \item \code{polarity}: one of: "start_any", "start_light", "start_dark"; default="start_any"
  \item \code{nearest_edge}: default=TRUE; true = stop at FIRST outward consensus edge; false = global strongest
  \item \code{parallel}: default=FALSE; For snapCorridorEdges(): true = co-optimize shared slope m with free offsets (aL, aR)
  \item \code{max_angle_deg}: default=10.0; +/- slope search fan relative to guess segment
  \item \code{angle_steps}: default=9; Coarse Radon slope grid samples (odd, >= 3)
  \item \code{longitudinal_samples}: default=13; Number of longitudinal stations u_k along guess segment
  \item \code{longitudinal_avg_taps}: default=3; 1 or 3 sub-taps averaged along u at each station to suppress sensor noise
  \item \code{min_offset}: default=0.7; Inner deadzone outward from guess line
  \item \code{max_offset}: default=4.5; Maximum outward search distance in search_dir
  \item \code{step_v}: default=0.12; Transverse sampling resolution
  \item \code{smooth_sigma_steps}: default=1.4; Transverse Gaussian smoothing sigma (in step_v units; 0 disables)
  \item \code{adaptive_noise}: default=TRUE; Estimate interior noise (median across u of local |grad|) to floor thresholds
  \item \code{noise_mult}: default=3.5; Adaptive threshold multiplier on estimated interior noise
  \item \code{intensity_edge_frac}: default=0.014; RawIntensity floor: fraction of interior core intensity for gradient peak
  \item \code{min_edge_strength}: default=1.8; Absolute minimum gradient / edge peak strength
  \item \code{min_step_contrast}: default=8.5; Minimum sustained intensity step across edge (RawIntensity only)
  \item \code{intensity_step_frac}: default=0.060; RawIntensity floor: fraction of interior core intensity for step contrast
  \item \code{outer_step_lo}: default=0.15; Sustained outer-region check start past edge (search-space units)
  \item \code{outer_step_hi}: default=0.55; Sustained outer-region check end past edge (search-space units)
  \item \code{edge_saturation}: default=22.0; Soft M-estimator saturation E_sat (prevents localized artifacts dominating)
  \item \code{min_uniformity}: default=0.40; Minimum fraction [0..1] of longitudinal stations supporting the edge
  \item \code{migration_slope_stiffness}: default=0.25; Dimensionless slope stiffness k during migration (annealed to 0 on polish!)
  \item \code{balloon_force_mult}: default=0.24; BalloonSnake uniform outward pressure as fraction of saturated ridge wall
  \item \code{bounded_pivot_torque}: default=TRUE; Bound lever arm during BalloonSnake migration to prevent endpoint pivoting
  \item \code{max_migration_steps}: default=90; Max overdamped migration steps for BalloonSnake
  \item \code{spatial_window}: one of: "uniform", "tukey_taper", "gaussian", "custom"; default="tukey_taper"; Flexible two-layer weighting (spatial prior + residual M-estimator + self-consistency)
  \item \code{tukey_taper_frac}: default=0.25; Outer taper fraction for TukeyTaper (0..1)
  \item \code{endpoint_floor}: default=0.20; Minimum spatial weight at segment endpoints [0..1]
  \item \code{custom_u_weights}: Optional custom weights (when spatial_window == Custom)
  \item \code{robust_mode}: one of: "huber", "cauchy", "generalized_power", "tukey_biweight"; default="cauchy"
  \item \code{robust_delta}: default=0.25; Scale parameter delta for residual M-estimator (search-space units)
  \item \code{robust_power_p}: default=2.0; Exponent p for GeneralizedPower: 1 / (1 + (|r| / delta)^p)
  \item \code{consistency_weighting}: default=TRUE; De-weight stations whose edge strength deviates from line median
  \item \code{msac_inlier_tol}: default=0.35; Physical inlier tolerance for OutwardPoints MSAC (search-space units)
  \item \code{min_corridor_width}: default=0.0; Corridor sanity bounds (for snapCorridorEdges; <= 0 disables)
  \item \code{max_corridor_width}: default=0.0
  \item \code{max_non_parallel_slope}: default=0.10; Max |mR - mL| when parallel == false before single-wall fallback
}
}
}
\seealso{\code{\link{fia_list_tools}}, \code{\link{fia_workflow}}, \code{\link{fia_inspect}}}
