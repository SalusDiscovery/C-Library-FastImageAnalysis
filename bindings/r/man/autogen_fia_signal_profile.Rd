% Auto-generated from tools/include/fia/tools/signal.hpp by tools/autogen_rfia.py
\encoding{UTF-8}
\name{fia_signal_profile}
\alias{fia_signal_profile}
\title{Extract a 1D intensity profile from p1 to p2 aggregating across perpendicular `band_width`}
\description{
Extract a 1D intensity profile from p1 to p2 aggregating across perpendicular `band_width`. Uses a fast column-wise path for horizontal scans and exact bilinear perpendicular sampling for arbitrary angles (fixing the angled-profile bug in ROIs.py:77).
}
\usage{
fia_signal_profile(img, p1, p2, band_width = 1.0, agg = "mean", quantile = 0.5, num_samples = 0)
}
\arguments{
  \item{img}{A 1-channel \code{fia_image} (e.g., \code{img$g}).}
  \item{p1}{Point coordinates \code{c(x, y)} or \code{list(x = ..., y = ...)} in (0, 0) upper-left pixel space.}
  \item{p2}{Point coordinates \code{c(x, y)} or \code{list(x = ..., y = ...)} in (0, 0) upper-left pixel space.}
  \item{band_width}{Perpendicular averaging band width in pixels across the line segment (Numeric scalar. Default: 1.0.) Range: \code{> 0; slider ..100}.}
  \item{agg}{Perpendicular aggregation mode: mean or quantile (Character string (ProfileAgg). One of: \code{"mean", "quantile"}. Default: \code{"mean"}.)}
  \item{quantile}{Quantile in [0, 1] used across the perpendicular band when agg = "quantile" (Numeric scalar. Default: 0.5.) Range: \code{[0, 1]}.}
  \item{num_samples}{Number of sample points along the line (0 auto-uses pixel length + 1) (Integer scalar. Default: 0.) Range: \code{>= 0; slider ..2000}.}
}
\value{
A \code{data.table} with columns \code{x, y, signal}. Metadata via \code{fia_meta()}: \code{band_samples}.
}
\details{
Wraps C++17 \code{fia::tools::extractLineProfile()} defined in \code{tools/include/fia/tools/signal.hpp}.
All spatial coordinates use (0, 0) at the upper-left corner with +x right and +y down.
}
\seealso{\code{\link{fia_list_tools}}, \code{\link{fia_workflow}}, \code{\link{fia_inspect}}}
