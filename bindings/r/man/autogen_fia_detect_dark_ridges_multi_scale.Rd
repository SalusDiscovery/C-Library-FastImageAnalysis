% Auto-generated from tools/include/fia/tools/filter.hpp by tools/autogen_rfia.py
\encoding{UTF-8}
\name{fia_detect_dark_ridges_multi_scale}
\alias{fia_detect_dark_ridges_multi_scale}
\title{Multi-scale rotation-invariant 2D Hessian dark-ridge detector}
\description{
Multi-scale rotation-invariant 2D Hessian dark-ridge detector. Finds dark linear structures (e.g., LFA control/test lines, fiducial bars) at any orientation across multiple spatial scales `sigmas`. If `flank_brightness_img` is provided, candidates whose flanking pixels (at +/- 2.2*sigma along the normal) fall below `min_flank_brightness` are skipped.
}
\usage{
fia_detect_dark_ridges_multi_scale(img, sigmas, min_response = 6.0, max_candidates = 64, flank_brightness_img = NULL, min_flank_brightness = 0.0)
}
\arguments{
  \item{img}{A 1-channel \code{fia_image} (e.g., \code{img$g}).}
  \item{sigmas}{Numeric 1D vector.}
  \item{min_response}{Numeric scalar. Default: 6.0.}
  \item{max_candidates}{Integer scalar. Default: 64.}
  \item{flank_brightness_img}{A 1-channel \code{fia_image} (e.g., \code{img$g}) (optional; default NULL).}
  \item{min_flank_brightness}{Numeric scalar. Default: 0.0.}
}
\value{
A \code{data.table} with columns derived from \code{RidgeCandidate} (\code{x, y, sigma, angle_deg, response, anisotropy}).
}
\details{
Wraps C++17 \code{fia::tools::detectDarkRidgesMultiScale()} defined in \code{tools/include/fia/tools/filter.hpp}.
All spatial coordinates use (0, 0) at the upper-left corner with +x right and +y down.
}
\seealso{\code{\link{fia_list_tools}}, \code{\link{fia_workflow}}, \code{\link{fia_inspect}}}
