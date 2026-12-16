% Auto-generated from tools/include/fia/tools/color_calib.hpp by tools/autogen_rfia.py
\encoding{UTF-8}
\name{fia_detect_smart_fiducial_upstream}
\alias{fia_detect_smart_fiducial_upstream}
\title{Standalone UPSTREAM 4-corner Smart Fiducial detector (zero strip dependency!): Uses Integral...}
\description{
Standalone UPSTREAM 4-corner Smart Fiducial detector (zero strip dependency!): Uses Integral-Image multi-scale 2x2 area-box X-junction + crimson-red triad detection across the full frame (0..360 deg, 5..28 px/mm, +/-35 deg out-of-plane perspective tilt, 3-corner parallelogram rescue), refines sub-pixel corners via local homography Jacobians, resolves orientation via 3-Red + 1-Gray BR anchor, fits Homography3x3 + PCHIP CRF + Root-Poly CCM + MTF sigma_PSF, and populates `inferred_strip_pose`!
}
\usage{
fia_detect_smart_fiducial_upstream(frame, cfg = NULL, guide_corners_hint = NULL, guide_square_px_hint = 0.0)
}
\arguments{
  \item{frame}{A \code{fia_image} (1-channel mono or 3/4-channel RGB/RGBA).}
  \item{cfg}{Named R \code{list} (or JSON string) overriding default \code{SmartFiducialConfig} fields; see Details.}
  \item{guide_corners_hint}{Four corners in [TL, TR, BL, BR] order as a 4-row data.frame/matrix with columns (x, y) (optional; default NULL).}
  \item{guide_square_px_hint}{Numeric scalar. Default: 0.0.}
}
\value{
A \code{fia_fiducial_model} C++ handle (access \code{$valid}, \code{$corners_img}, \code{$homography}, \code{$inferred_strip_pose}, etc.).
}
\details{
Wraps C++17 \code{fia::tools::detectSmartFiducialUpstream()} defined in \code{tools/include/fia/tools/color_calib.hpp}.
All spatial coordinates use (0, 0) at the upper-left corner with +x right and +y down.
\subsection{Options for \code{SmartFiducialConfig}}{
Physical geometry & lot metrology metadata for the 2-Ink 4-Corner Smart Fiducial label (matches research/lfa_colorimetry/printable/lfa_smart_fiducial_sheet_1to1.svg). Geometry is referenced directly to the LFA strip axes: - rect_l_mm   : center-to-center distance along strip LENGTH (flow axis, Left <-> Right) - rect_w_mm   : center-to-center distance across strip WIDTH  (transverse, Top <-> Bottom) - square_mm   : outer side length of ONE 2x2 fiducial square (contains 4 sub-squares of square_mm / 2) - offset_l_mm : optional shift of fiducial rectangle center along strip LENGTH (+ = toward Control) - offset_w_mm : optional shift of fiducial rectangle center across strip WIDTH
\itemize{
  \item \code{rect_l_mm}: default=45.0; Center-to-center spacing along strip LENGTH (Left <-> Right X-junctions)
  \item \code{rect_w_mm}: default=13.0; Center-to-center spacing across strip WIDTH (Top <-> Bottom X-junctions)
  \item \code{square_mm}: default=7.0; Outer side length of one 2x2 fiducial square (4 sub-squares of square_mm/2)
  \item \code{offset_l_mm}: default=0.0; Longitudinal shift of 4-corner grid center relative to strip center (+ = toward C)
  \item \code{offset_w_mm}: default=0.0; Transverse shift of 4-corner grid center relative to strip centerline
  \item \code{search_radius_mm}: default=0.0; Hand-placement search tolerance (0 = auto max(3.0, 0.5*square_mm), capped < 0.42*min(L,W))
  \item \code{min_kw_contrast}: default=45.0; Minimum (W - K) contrast in 0..255 DN to accept a corner
  \item \code{ridge_lambda}: default=3e-4
  \item \code{neutral_reflectances}: Spectrophotometer lot ground-truth neutral reflectances [W90, G72, G52, G34, G18, K05]
  \item \code{red_d65_srgb}: std::array<std::array<float,3>,3>
  \item \code{warn_clip_dn}: default=247.0; Highlight approaching-clip warning ceiling (max(R,G,B) >= 247)
  \item \code{hard_clip_dn}: default=252.0; Hard highlight clip reject threshold (max(R,G,B) >= 252)
  \item \code{max_w90_twist_frac}: default=0.12; 4-corner W90 planar twist |(TL+BR)-(TR+BL)| / (2*mean_W) > 12\%
  \item \code{max_k05_spread_frac}: default=0.14; 4-corner K05 spread (max(K)-min(K)) / mean_W > 14\%
  \item \code{max_w90_spread_frac}: default=0.35; Overall 4-corner W90 spread (max(W)-min(W)) / mean_W > 35\%
  \item \code{min_neutral_step_dn}: default=3.0; Advisory monotonic ordering step across the 6 neutral grays (DN)
  \item \code{max_crf_loo_frac}: default=0.08; Advisory leave-one-out smooth PCHIP residual on interior grays
  \item \code{max_neutral_chroma_dev}: default=0.12; Advisory max relative (R/G or B/G) deviation across neutral grays
  \item \code{max_ccm_fit_rmse}: default=0.06; Advisory Root-Poly CCM fit RMSE across 9 swatches
  \item \code{min_dynamic_range_dn}: default=45.0; Minimum W90 - K05 dynamic range (DN; catches severe washout)
  \item \code{min_w90_luma_dn}: default=85.0; Minimum W90 luma (DN; catches severe underexposure)
  \item \code{strip_glare_excess_dn}: default=22.0; Strip 98th-pct max(R,G,B) > W90_max_rgb + 22 DN -> strip glare warning
  \item \code{strip_glare_rbg_max}: default=1.12; Calibrated blank membrane R_bg > 1.12 (for W90=0.90) -> strip glare warning
}
}
}
\seealso{\code{\link{fia_list_tools}}, \code{\link{fia_workflow}}, \code{\link{fia_inspect}}}
