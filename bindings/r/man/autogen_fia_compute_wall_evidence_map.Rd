% Auto-generated from tools/include/fia/tools/tube_analysis.hpp by tools/autogen_rfia.py
\encoding{UTF-8}
\name{fia_compute_wall_evidence_map}
\alias{fia_compute_wall_evidence_map}
\title{Compute exposure-invariant tube wall evidence map (smoothness weights * above-background gat...}
\description{
Compute exposure-invariant tube wall evidence map (smoothness weights * above-background gate) completely in C++17 (zero-copy for rfia and directly reusable from WASM).
}
\usage{
fia_compute_wall_evidence_map(img, cx, cy, radius, cfg = NULL)
}
\arguments{
  \item{img}{A 1-channel \code{fia_image} (e.g., \code{img$g}).}
  \item{cx}{Numeric scalar.}
  \item{cy}{Numeric scalar.}
  \item{radius}{Numeric scalar.}
  \item{cfg}{Named R \code{list} (or JSON string) overriding default \code{WallEvidenceConfig} fields; see Details.}
}
\value{
Named \code{list} (class \code{fia_wall_evidence_result}) with fields: \code{wall_map, var_weights, above_bg, ext_mask, ext_median, ext_mad, sd_mode, sd_scale, sd_source, r_in_px, r_out_px}.
}
\details{
Wraps C++17 \code{fia::tools::computeWallEvidenceMap()} defined in \code{tools/include/fia/tools/tube_analysis.hpp}.
All spatial coordinates use (0, 0) at the upper-left corner with +x right and +y down.
\subsection{Options for \code{WallEvidenceConfig}}{
Configuration for computeWallEvidenceMap() (strictly positive-affine exposure-invariant).
\itemize{
  \item \code{var_radius}: default=2.0; Local SD disk radius (px); range: >= 1; slider ..25
  \item \code{var_scale}: default=2.0; Lorentzian sharpness exponent p; range: > 0; slider ..10
  \item \code{r_in_frac}: default=0.56; Inner annulus fraction of tube radius R; range: slider 0..1
  \item \code{r_out_frac}: default=0.94; Outer annulus fraction of tube radius R; range: slider 0.2..1.2
  \item \code{r_in_px}: default=-1.0; Optional explicit inner radius in px (>= 0 overrides r_in_frac)
  \item \code{r_out_px}: default=-1.0; Optional explicit outer radius in px (>= 0 overrides r_out_frac)
  \item \code{floor_mad_mult}: default=2.5; Background floor multiplier in exterior MAD units; range: slider 0..10
  \item \code{floor_soft_mad}: default=-1.0; Sigmoid softness in MAD units (< 0 auto-uses max(0.6 * floor_mad_mult, 0.75))
  \item \code{ext_gap_frac}: default=0.05; Exterior ring inner gap as fraction of R
  \item \code{ext_width_frac}: default=0.10; Exterior ring radial width as fraction of R
  \item \code{sd_outlier_k}: default=2.0; Lorentzian outlier rejection scale multiplier k
  \item \code{sd_min_rel_scale}: default=0.20; Minimum relative SD scale floor (quantization guard for 8-bit images)
}
}
}
\seealso{\code{\link{fia_list_tools}}, \code{\link{fia_workflow}}, \code{\link{fia_inspect}}}
