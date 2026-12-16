% Auto-generated from tools/include/fia/tools/blob_snap.hpp by tools/autogen_rfia.py
\encoding{UTF-8}
\name{fia_snap_blob_from_circle}
\alias{fia_snap_blob_from_circle}
\title{Snap a closed B-spline (or circle when cfg.shape == Circular) starting from a circle ROI (ce...}
\description{
Snap a closed B-spline (or circle when cfg.shape == Circular) starting from a circle ROI (center, radius). - cfg.outward == false (inward cinch): cinches inward from the enclosing circle onto the outermost boundary. - cfg.outward == true  (outward expand): expands outward from the interior circle onto the innermost boundary.
}
\usage{
fia_snap_blob_from_circle(img, center, radius, cfg = NULL, H = NULL, precomputed_grad = NULL)
}
\arguments{
  \item{img}{A 1-channel \code{fia_image} (e.g., \code{img$g}).}
  \item{center}{Point coordinates \code{c(x, y)} or \code{list(x = ..., y = ...)} in (0, 0) upper-left pixel space.}
  \item{radius}{Numeric scalar.}
  \item{cfg}{Named R \code{list} (or JSON string) overriding default \code{BlobSnapConfig} fields; see Details.}
  \item{H}{A \code{fia_homography} 3x3 projective transform handle (optional; default NULL).}
  \item{precomputed_grad}{A precomputed \code{fia_grad_field} handle from \code{fia_compute_gradient_field_2d()} (optional; default NULL).}
}
\value{
Named \code{list} (class \code{fia_blob_snap_result}) with fields: \code{valid, shape, outward, control_points_rect, control_points_img, contour_rect, contour_img, init_contour_rect, curvature, handle_confidence, centroid_rect, centroid_img, area, perimeter, circularity, circle_center_rect, circle_center_img, circle_radius, circle_rmse, inlier_fraction, recentered, mean_edge_strength, mean_uniformity, estimated_noise, init_control_points, outer_iters_used, converged, hit_max_radius}.
}
\details{
Wraps C++17 \code{fia::tools::snapBlobFromCircle()} defined in \code{tools/include/fia/tools/blob_snap.hpp}.
All spatial coordinates use (0, 0) at the upper-left corner with +x right and +y down.
\subsection{Options for \code{BlobSnapConfig}}{
\itemize{
  \item \code{outward}: default=TRUE; true = expand outward from interior seed/circle/contour; false = cinch inward from enclosing circle/contour
  \item \code{shape}: one of: "free_spline", "circular"; default="free_spline"
  \item \code{max_spacing}: default=12.0; Max arc-length spacing h_max between handles (search-space units: px or rectified mm)
  \item \code{min_control_points}: default=8; Minimum K for closed periodic cubic B-spline
  \item \code{max_control_points}: default=128; Safety cap on K
  \item \code{redistribute_mode}: one of: "uniform_phase_locked", "curvature_weighted", "max_curvature_anchored"; default="uniform_phase_locked"
  \item \code{curvature_weight}: default=0.75; > 0 clusters handles near bends (used by CurvatureWeighted / MaxCurvatureAnchored)
  \item \code{samples_per_span}: default=4; Curvilinear ribbon stations per B-spline span
  \item \code{init_mode}: one of: "polar_radon", "seed_circle"; default="polar_radon"; Initialization & search bounds
  \item \code{min_radius}: default=2.5; Inner deadzone around seed (outward) or minimum target circle radius (inward)
  \item \code{max_radius}: default=150.0; Max search radius from seed (Stage 1 & outer safety bound)
  \item \code{polar_rays}: default=72; Angular rays for Stage 1 Polar Local Radon & Circular Newton
  \item \code{seed_sample_radius}: default=4.0; Disk radius around seed (outward) or perimeter ring width (inward)
  \item \code{allow_offcenter_rescue}: default=TRUE; When outward == false: auto re-center if initial enclosing circle center lies outside object
  \item \code{grad_sigma}: default=1.1; 2D isotropic Gaussian sigma for GradientField2D (used if precomputed_grad == nullptr)
  \item \code{input_mode}: one of: "raw_intensity", "pre_filtered_edge"; default="raw_intensity"
  \item \code{polarity}: one of: "start_any", "start_light", "start_dark"; default="start_any"; Seed/start intensity: StartLight (light->dark), StartDark (dark->light), StartAny (either)
  \item \code{adaptive_noise}: default=TRUE; Floor thresholds using median interior/exterior gradient magnitude
  \item \code{noise_mult}: default=3.5; Multiplier on estimated baseline gradient noise
  \item \code{intensity_edge_frac}: default=0.015; RawIntensity gradient floor as fraction of intensity scale
  \item \code{min_edge_strength}: default=2.0; Absolute minimum gradient / edge strength
  \item \code{min_step_contrast}: default=8.0; Minimum sustained intensity step across boundary (RawIntensity)
  \item \code{intensity_step_frac}: default=0.06; RawIntensity step floor as fraction of intensity scale
  \item \code{outer_step_lo}: default=1.0; Sustained outer-region check start past edge (search-space units)
  \item \code{outer_step_hi}: default=3.5; Sustained outer-region check end past edge (search-space units)
  \item \code{edge_saturation}: default=22.0; Soft M-estimator saturation E_sat
  \item \code{min_uniformity}: default=0.45; Minimum fraction [0..1] of local arc stations supporting edge
  \item \code{smooth_sigma_steps}: default=1.4; Kept for compatibility (ridge scale proxy when grad_sigma <= 0)
  \item \code{step_v}: default=0.35; Transverse ribbon / radial sampling resolution (search-space units)
  \item \code{use_interior_guard}: default=TRUE; Prevent portals (outward) or concavity bridges (inward) from leaking across faint edges
  \item \code{interior_sigma_mult}: default=4.5; Max deviation from reference region model before stopping expansion/cinching
  \item \code{max_outer_iters}: default=24; Max Stage 2 ribbon-Radon migration/redistribution rounds
  \item \code{polish_iters}: default=5; Stage 3 sub-pixel Continuous Newton iterations (fixed K for spline; 3-DOF for circle)
  \item \code{migration_bend_stiffness}: default=0.35; Annealed bending stiffness during Stage 2 migration
  \item \code{final_bend_stiffness}: default=0.015; Residual bending stiffness during Stage 3 polish
  \item \code{msac_inlier_tol}: default=1.5; Radial inlier tolerance for Circular Stage 2 MSAC+Taubin fit
  \item \code{robust_mode}: one of: "huber", "cauchy", "generalized_power", "tukey_biweight"; default="cauchy"
  \item \code{robust_delta}: default=0.45; M-estimator residual scale delta (search-space units)
  \item \code{robust_power_p}: default=2.0; Exponent p for GeneralizedPower
  \item \code{consistency_weighting}: default=TRUE; Down-weight stations whose edge strength deviates from contour median
}
}
}
\seealso{\code{\link{fia_list_tools}}, \code{\link{fia_workflow}}, \code{\link{fia_inspect}}}
